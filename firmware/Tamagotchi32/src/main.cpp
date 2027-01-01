/*
 * ArduinoGotchi - A real Tamagotchi emulator for Arduino ESP32, running the 1997 Digimon V-Pet Ver. 3
 *
 * Copyright (C) 2022 Gary Kwok - Arduino Uno Implementation
 * Copyright (C) 2022 Marcel Ochsendorf - ESP32 Plattform Support
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <U8g2lib.h>
#include <Wire.h>

#if defined(ESP32)
#include <driver/gpio.h>
#endif

#include "tamalib.h"
#include "hw.h"
#include "icons.h"
#ifdef ENGLISH_LABELS
#include "english.h"
#endif
#if !__has_include("rom.h")
#error "src/rom.h is missing, generate it from your own ROM dump with tools/bin2rom.py (see README.md)"
#endif
#include "rom.h"
#if defined(ENABLE_AUTO_SAVE_STATUS) || defined(ENABLE_LOAD_STATE_FROM_EEPROM)
#include "savestate.h"
#endif

#define TIMESTAMP_FREQ 1000000UL

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

#ifndef RESET_HOLD_MS
#define RESET_HOLD_MS (AUTO_SAVE_MINUTES * 1000)
#endif

/***** Set display orientation, U8G2_MIRROR_VERTICAL is not supported *****/
#define U8G2_LAYOUT_NORMAL
// #define U8G2_LAYOUT_ROTATE_180
// #define U8G2_LAYOUT_MIRROR
/**************************************************************************/

#if defined(BOARD_ESP32C3_OLED_042)
/* On-board 0.42" 72x40 panel. Build with -D OLED_ROTATE_180 to turn it upside down. */
#define PIN_OLED_SDA 5
#define PIN_OLED_SCL 6
#ifdef OLED_ROTATE_180
#define OLED_ROTATION U8G2_R2
#else
#define OLED_ROTATION U8G2_R0
#endif
U8G2_SSD1306_72X40_ER_F_HW_I2C display(OLED_ROTATION, U8X8_PIN_NONE, PIN_OLED_SCL, PIN_OLED_SDA);
#else

#ifdef U8G2_LAYOUT_NORMAL
U8G2_SSD1306_128X64_NONAME_2_HW_I2C display(U8G2_R0);
#endif

#ifdef U8G2_LAYOUT_ROTATE_180
U8G2_SSD1306_128X64_NONAME_2_HW_I2C display(U8G2_R2);
#endif

#ifdef U8G2_LAYOUT_MIRROR
U8G2_SSD1306_128X64_NONAME_2_HW_I2C display(U8G2_MIRROR);
#endif

#endif // BOARD_ESP32C3_OLED_042

#if defined(BOARD_ESP32C3_OLED_042)
/* Buttons connect the pin to GND, the internal pull-ups are used.
 * GPIO 2, 8 and 9 select the boot mode: the button on GPIO 2 must not be
 * held while the board is powered on or reset. */
#define PIN_BTN_L 0
#define PIN_BTN_M 2
#define PIN_BTN_R 1
#define PIN_BUZZER 10
#define PIN_LINK 4 // to the signal prong of another pet, through a 1K resistor
#define BUTTON_PIN_MODE INPUT_PULLUP
#define BUZZER_CHANNEL 0
#elif defined(ESP32)
#define PIN_BTN_L 18
#define PIN_BTN_M 19
#define PIN_BTN_R 23
#define PIN_BUZZER 15
#define BUZZER_CHANNEL 0
#elif defined(ESP8266)
#define PIN_BTN_L 12
#define PIN_BTN_M 13
#define PIN_BTN_R 15
#define PIN_BUZZER 2
#else
#define PIN_BTN_L 2
#define PIN_BTN_M 3
#define PIN_BTN_R 4
#define PIN_BUZZER 9
#endif

#ifndef BUTTON_PIN_MODE
#define BUTTON_PIN_MODE INPUT
#endif

#if defined(ESP32)
void esp32_noTone(uint8_t pin, uint8_t channel)
{
  ledcDetachPin(pin);
  ledcWrite(channel, 0);
}

void esp32_tone(uint8_t pin, unsigned int frequency, unsigned long duration, uint8_t channel)
{
  if (!ledcRead(channel))
  {
    ledcAttachPin(pin, channel);
  }

  ledcWriteTone(channel, frequency);
}
#endif

void displayTama();
void enter_deepsleep(uint32_t _ms);
static timestamp_t hal_get_timestamp(void);

/**** TamaLib Specific Variables ****/
static uint16_t current_freq = 4096; // in Hz, the CPU default
static bool_t is_playing = 0;
static bool_t matrix_buffer[LCD_HEIGHT][LCD_WIDTH / 8] = {{0}};
// static byte runOnceBool = 0;
static bool_t icon_buffer[ICON_NUM] = {0};
static unsigned long lastSaveTimestamp = 0;
static timestamp_t last_timestamp = 0; // last reading of the clock
static timestamp_t instruction_timestamp = 0; // when the current instruction should run
/************************************/

#include "speed.h"
#ifdef PIN_LINK
#include "link.h"
#else
static const bool link_busy = false;
static uint32_t link_late_us = 0;
static uint16_t link_late_pc = 0;
static volatile bool link_packet_end = false;
static bool link_answer_started = false;
static void check_answer();
static bool link_running_ahead = false;
static bool link_active() { return false; }
static void hal_set_link(link_state_t state) {}
static bool_t hal_get_link(void) { return 1; }
#endif

#ifdef PIN_LINK
static bool link_test = false;
static volatile uint16_t link_trace_count = 0;
static void IRAM_ATTR link_isr()
{
  const uint32_t us = (uint32_t)esp_timer_get_time();
  const uint8_t level = gpio_get_level((gpio_num_t)PIN_LINK);
  if (link_driven != LINK_RELEASED)
    return;
  portENTER_CRITICAL_ISR(&link_record_mux);
  record_link(us, level);
  portEXIT_CRITICAL_ISR(&link_record_mux);
  trace_link(us, level, false);
}
#endif

#ifdef PIN_LINK
/* Selecting the range of the ADC resets the pin, without pull-up nor input: done in advance,
 * then the pin is set up again. Reading the ADC afterwards leaves it alone. */
static void prepare_link_pin()
{
  const adc1_channel_t channel = (adc1_channel_t)digitalPinToAnalogChannel(PIN_LINK);
  detachInterrupt(PIN_LINK);
  esp_adc_cal_characterize(ADC_UNIT_1, ADC_ATTEN_DB_12, ADC_WIDTH_BIT_12, 0, &link_calibration);
  adc1_config_channel_atten(channel, ADC_ATTEN_DB_12); // up to about 2.5 V
  adc1_get_raw(channel); // the first one takes longer
  pinMode(PIN_LINK, INPUT_PULLUP);
  attachInterrupt(PIN_LINK, link_isr, CHANGE);
  delay(2);
  link_trace_count = 0;    // what this caused is no exchange
  link_record_full = true; // start again from the actual level
}
#endif

static void hal_halt(void)
{
  // Serial.println("Halt!");
}

static bool_t hal_is_log_enabled(log_level_t level)
{
  return level == LOG_ERROR;
}

static void hal_log(log_level_t level, const char *buff, ...)
{
  char line[96];
  va_list args;

  va_start(args, buff);
  vsnprintf(line, sizeof(line), buff, args);
  va_end(args);
  Serial.print(line);
}

/* Called for each instruction, and the ROM runs some of its code at 1 MHz: this must be fast */
static void IRAM_ATTR hal_sleep_until(timestamp_t ts)
{
  instruction_timestamp = ts;

  /* Already late according to the last reading of the clock, no need for a new one */
  if ((int32_t)(ts - last_timestamp) <= 0)
    return;

  int32_t remaining = (int32_t)(ts - hal_get_timestamp());
  if (link_busy)
  {
    if (link_packet_end || link_answer_started)
      check_answer();
    /* The pulses on the link are as short as 1 ms: follow the clock exactly */
    if (remaining >= 0)
      link_running_ahead = false;
    else if (!link_running_ahead && (uint32_t)-remaining > link_late_us)
    {
      link_late_us = -remaining;
      link_late_pc = *cpu_get_state()->pc;
    }
    while (remaining > 0)
      remaining = (int32_t)(ts - hal_get_timestamp());
    return;
  }
  if (remaining < -(int32_t)(TIMESTAMP_FREQ / 10))
    speed_behind = true;
  if (remaining > 0)
  {
    /* Let the CPU run up to 2 ms ahead, then sleep, instead of busy waiting */
    uint32_t ms = (uint32_t)remaining / (TIMESTAMP_FREQ / 1000);
    if (ms >= 2)
      delay(ms);
  }
}

static timestamp_t IRAM_ATTR hal_get_timestamp(void)
{
#if defined(ESP32)
  last_timestamp = (timestamp_t)esp_timer_get_time();
#else
  last_timestamp = micros();
#endif
  return last_timestamp;
}

static void hal_update_screen(void)
{
  if (!link_active()) // sending a frame to the display takes longer than a pulse
  {
    cpu_refresh_lcd();
    displayTama();
  }
}

static void hal_set_lcd_matrix(u8_t x, u8_t y, bool_t val)
{
  uint8_t mask;
  if (val)
  {
    mask = 0b10000000 >> (x % 8);
    matrix_buffer[y][x / 8] = matrix_buffer[y][x / 8] | mask;
  }
  else
  {
    mask = 0b01111111;
    for (byte i = 0; i < (x % 8); i++)
    {
      mask = (mask >> 1) | 0b10000000;
    }
    matrix_buffer[y][x / 8] = matrix_buffer[y][x / 8] & mask;
  }
}

static void hal_set_lcd_icon(u8_t icon, bool_t val)
{
  icon_buffer[icon] = val;
}

static void start_buzzer()
{
#ifdef ENABLE_TAMA_SOUND
#if defined(ESP32)
  esp32_tone(PIN_BUZZER, current_freq, 500, BUZZER_CHANNEL);
#else
  tone(PIN_BUZZER, current_freq);
#endif
#endif
}

static void stop_buzzer()
{
#ifdef ENABLE_TAMA_SOUND
#if defined(ESP32)
  esp32_noTone(PIN_BUZZER, BUZZER_CHANNEL);
#else
  noTone(PIN_BUZZER);
#ifdef ENABLE_TAMA_SOUND_ACTIVE_LOW
  digitalWrite(PIN_BUZZER, HIGH);
#endif
#endif
#endif
}

static void hal_set_frequency(u32_t freq)
{
  const uint16_t new_freq = (freq + 5) / 10; // TamaLIB uses dHz

  if (new_freq == current_freq)
    return;
  current_freq = new_freq;
  if (is_playing)
    start_buzzer();
}

static void hal_play_frequency(bool_t en)
{
  en = !!en;
  if (en == is_playing)
    return;
  is_playing = en;
  if (en)
    start_buzzer();
  else
    stop_buzzer();
}

/* Buttons held through the serial debug input */
static bool_t serial_pressed[3] = {0};

static void update_button(button_t btn, uint8_t pin)
{
  bool pressed = serial_pressed[btn] || digitalRead(pin) == BUTTON_VOLTAGE_LEVEL_PRESSED;
  hw_set_button(btn, pressed ? BTN_STATE_PRESSED : BTN_STATE_RELEASED);
}

#if defined(ENABLE_SERIAL_DEBUG_INPUT) && defined(PIN_LINK)
#define SERIAL_LINK_TEST
#include "link_test.h"
#elif defined(PIN_LINK)
static void IRAM_ATTR trace_link(uint32_t us, uint8_t level, bool sent) {}
#endif

#if defined(ENABLE_SERIAL_DEBUG_INPUT) && defined(ENABLE_AUTO_SAVE_STATUS) && defined(ESP32)
#define SERIAL_BACKUP
static char backup_command = 0;

/* 'B' saves the pet and makes a backup of it, 'R' goes back to the backup.
 * In upper case, as both replace something for good. */
static void run_backup_command()
{
  if (backup_command == 0 || link_active()) // writing takes too long for the link
    return;

  if (backup_command == 'B')
  {
    const bool done = backupState();
    saveStateToEEPROM();
    Serial.println(done ? "Backup saved" : "Backup FAILED");
  }
  else if (restoreStateFromBackup())
  {
    set_speed(1);
    saveStateToEEPROM();
    Serial.println("Backup restored");
  }
  else
  {
    Serial.println("No backup to restore");
  }
  backup_command = 0;
  save_requested = false;
  lastSaveTimestamp = millis();
}
#endif

static int hal_handler(void)
{
  check_speed();
#ifdef ENABLE_SERIAL_DEBUG_INPUT
  /* '1'/'2' press/release left, '3'/'4' middle, '5'/'6' right */
  if (Serial.available() > 0)
  {
    int incomingByte = Serial.read();
#ifdef SERIAL_LINK_TEST
    if (incomingByte == 'L')
      toggle_link_test();
#endif
#ifdef SERIAL_BACKUP
    if (incomingByte == 'B' || incomingByte == 'R')
      backup_command = incomingByte;
#endif
    if (!handle_speed_command(incomingByte) && incomingByte >= '1' && incomingByte <= '6')
    {
      Serial.println(incomingByte, DEC);
      serial_pressed[(incomingByte - '1') / 2] = ((incomingByte - '1') % 2) == 0;
    }
  }
#endif

  update_button(BTN_LEFT, PIN_BTN_L);
  update_button(BTN_MIDDLE, PIN_BTN_M);
  update_button(BTN_RIGHT, PIN_BTN_R);
  return 0;
}

static hal_t hal = {
    .halt = &hal_halt,
    .is_log_enabled = &hal_is_log_enabled,
    .log = &hal_log,
    .sleep_until = &hal_sleep_until,
    .get_timestamp = &hal_get_timestamp,
    .update_screen = &hal_update_screen,
    .set_lcd_matrix = &hal_set_lcd_matrix,
    .set_lcd_icon = &hal_set_lcd_icon,
    .set_frequency = &hal_set_frequency,
    .play_frequency = &hal_play_frequency,
    .set_link = &hal_set_link,
    .get_link = &hal_get_link,
    .handler = &hal_handler,
};

/* What the LCD shows, the CPU can turn everything on or off regardless of the display memory */
static bool lcd_forced(bool val)
{
  if (hw_get_lcd_ctrl() & LCD_CTRL_ALL_OFF)
    return false;
  return val || (hw_get_lcd_ctrl() & LCD_CTRL_ALL_ON);
}

/* The pixels being drawn, one row each with the leftmost pixel in the highest bit */
static uint32_t lcd_frame[LCD_HEIGHT];

static void prepare_frame()
{
  for (uint8_t y = 0; y < LCD_HEIGHT; y++)
  {
    lcd_frame[y] = 0;
    for (uint8_t i = 0; i < LCD_WIDTH / 8; i++)
      lcd_frame[y] = (lcd_frame[y] << 8) | matrix_buffer[y][i];
  }
#ifdef ENGLISH_LABELS
  translate_frame(lcd_frame);
#endif
}

static bool lcd_pixel(uint8_t x, uint8_t y)
{
  return lcd_forced(lcd_frame[y] & (0x80000000UL >> x));
}

static bool lcd_icon(uint8_t icon)
{
  return lcd_forced(icon_buffer[icon]);
}

#if defined(BOARD_ESP32C3_OLED_042)
#include "display_72x40.h"
#else
void drawTriangle(uint8_t x, uint8_t y)
{
  // display.drawLine(x,y,x+6,y);
  display.drawLine(x + 1, y + 1, x + 5, y + 1);
  display.drawLine(x + 2, y + 2, x + 4, y + 2);
  display.drawLine(x + 3, y + 3, x + 3, y + 3);
}

void drawTamaRow(uint8_t tamaLCD_y, uint8_t ActualLCD_y, uint8_t thick)
{
  uint8_t i;
  for (i = 0; i < LCD_WIDTH; i++)
  {
    if (lcd_pixel(i, tamaLCD_y))
    {
      display.drawBox(i + i + i + 16, ActualLCD_y, 2, thick);
    }
  }
}

void drawTamaSelection(uint8_t y)
{
  uint8_t i;
  for (i = 0; i < ICON_NUM; i++)
  {
    if (lcd_icon(i))
      drawTriangle(i * 16 + 5, y);
    else if (i == ICON_CALL)
      continue; // only shown while the pet is calling
    display.drawXBMP(i * 16 + 5, y + 7, SMALL_ICON_SIZE, SMALL_ICON_SIZE, small_icons[i]);
  }
}

void displayTama()
{
  uint8_t j;
  prepare_frame();
  display.firstPage();
#ifdef U8G2_LAYOUT_ROTATE_180
  drawTamaSelection(49);
  display.nextPage();

  for (j = 11; j < LCD_HEIGHT; j++)
  {
    drawTamaRow(j, j + j + j, 2);
  }
  display.nextPage();

  for (j = 5; j <= 10; j++)
  {
    if (j == 5)
    {
      drawTamaRow(j, j + j + j + 1, 1);
    }
    else
    {
      drawTamaRow(j, j + j + j, 2);
    }
  }
  display.nextPage();

  for (j = 0; j <= 5; j++)
  {
    if (j == 5)
    {
      drawTamaRow(j, j + j + j, 1);
    }
    else
    {
      drawTamaRow(j, j + j + j, 2);
    }
  }
  display.nextPage();
#else
  for (j = 0; j < LCD_HEIGHT; j++)
  {
    if (j != 5)
      drawTamaRow(j, j + j + j, 2);
    if (j == 5)
    {
      drawTamaRow(j, j + j + j, 1);
      display.nextPage();
      drawTamaRow(j, j + j + j + 1, 1);
    }
    if (j == 10)
      display.nextPage();
  }
  display.nextPage();
  drawTamaSelection(49);
  display.nextPage();
#endif
}

#endif // BOARD_ESP32C3_OLED_042

void setup()
{
  Serial.begin(SERIAL_BAUD);
#if defined(BOARD_ESP32C3_OLED_042)
  Serial.setTxTimeoutMs(0); // USB serial: never stall when no PC is listening
#endif

  pinMode(PIN_BTN_L, BUTTON_PIN_MODE);
  pinMode(PIN_BTN_M, BUTTON_PIN_MODE);
  pinMode(PIN_BTN_R, BUTTON_PIN_MODE);
#ifdef PIN_LINK
  prepare_link_pin();
#endif

#if defined(ESP32)
  ledcSetup(BUZZER_CHANNEL, 262, 8);
#endif

#if defined(BOARD_ESP32C3_OLED_042)
  display.setBusClock(400000);
#endif
  display.begin();

  tamalib_register_hal(&hal);
  tamalib_set_framerate(TAMA_DISPLAY_FRAMERATE);
  tamalib_init(g_program, TIMESTAMP_FREQ);

#if defined(ENABLE_AUTO_SAVE_STATUS) || defined(ENABLE_LOAD_STATE_FROM_EEPROM)
  initEEPROM();
#endif

#ifdef ENABLE_LOAD_STATE_FROM_EEPROM
  if (validEEPROM())
  {
    loadStateFromEEPROM();
  }
  else
  {
    Serial.println(F("No magic number in state, skipping state restore"));
  }
#endif
}

void enter_deepsleep(uint32_t _ms)
{
#ifdef ENABLE_DEEPSLEEP
  // save CURRENT STATE
  saveStateToEEPROM();

  //DISABLE DISPLAY
  display.clear();

  // ENTER DEEPSLEEP
#if defined(ESP32)
  esp_sleep_enable_timer_wakeup((uint64_t)_ms * 1000);
  esp_deep_sleep_start();
#elif defined(ESP8266)
  ESP.deepSleep((uint64_t)_ms * 1000);
  yield();
#endif
#endif
}

/* True once the button has been held down continuously for hold_ms */
static bool held_for(uint8_t pin, uint32_t &released_at, uint32_t hold_ms)
{
  if (digitalRead(pin) != BUTTON_VOLTAGE_LEVEL_PRESSED)
  {
    released_at = millis();
    return false;
  }
  return millis() - released_at > hold_ms;
}

void loop()
{
  tamalib_mainloop_step_by_step();
#ifdef SERIAL_BACKUP
  run_backup_command();
#endif
#ifdef SERIAL_LINK_TEST
  run_link_test();
#endif
#ifdef ENABLE_AUTO_SAVE_STATUS
  if (!link_active() && (save_requested || (millis() - lastSaveTimestamp) > (AUTO_SAVE_MINUTES * 60UL * 1000UL)))
  {
    save_requested = false;
    lastSaveTimestamp = millis();
    saveStateToEEPROM();
  }

  // Long press on the middle button: start over with a new egg
  static uint32_t middle_released_at = 0;
  if (held_for(PIN_BTN_M, middle_released_at, RESET_HOLD_MS))
  {
    eraseStateFromEEPROM();
#if defined(ESP8266) || defined(ESP32)
    ESP.restart();
#endif
  }

#ifdef ENABLE_DEEPSLEEP
  static uint32_t left_released_at = 0;
  if (held_for(PIN_BTN_L, left_released_at, AUTO_SAVE_MINUTES * 1000))
  {
    enter_deepsleep(DEEPSLEEP_INTERVAL * 1000UL);
  }
#endif
#endif
}
