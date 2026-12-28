/*
 * ArduinoGotchi - A real Tamagotchi emulator for Arduino ESP32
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

#include "tamalib.h"
#include "hw.h"
#include "bitmaps.h"
#if defined(ENABLE_AUTO_SAVE_STATUS) || defined(ENABLE_LOAD_STATE_FROM_EEPROM)
#include "savestate.h"
#endif

#if defined(CPU_SPEED_RATIO) && CPU_SPEED_RATIO > 0
#define REALTIME_EMULATION
/* 2^20 Hz is an exact multiple of the 32768 Hz CPU clock, so pacing never drifts */
#define TIMESTAMP_FREQ 1048576UL
#else
#define TIMESTAMP_FREQ 1000000UL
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
 * GPIO 2, 8 and 9 are avoided as they select the boot mode. */
#define PIN_BTN_L 0
#define PIN_BTN_M 1
#define PIN_BTN_R 3
#define PIN_BUZZER 10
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
static uint16_t current_freq = 0;
static bool_t matrix_buffer[LCD_HEIGHT][LCD_WIDTH / 8] = {{0}};
// static byte runOnceBool = 0;
static bool_t icon_buffer[ICON_NUM] = {0};
static cpu_state_t cpuState;
static unsigned long lastSaveTimestamp = 0;
static long last_interaction = 0;
/************************************/

static void hal_halt(void)
{
  // Serial.println("Halt!");
}

static void hal_log(log_level_t level, char *buff, ...)
{
  Serial.println(buff);
}

static void hal_sleep_until(timestamp_t ts)
{
  int32_t remaining = (int32_t)(ts - hal_get_timestamp());
  if (remaining > 0)
  {
#if defined(REALTIME_EMULATION)
    /* Let the CPU run up to 2 ms ahead, then sleep, instead of busy waiting */
    uint32_t ms = (uint32_t)remaining / (TIMESTAMP_FREQ / 1000);
    if (ms >= 2)
      delay(ms);
#elif defined(ENABLE_DEEPSLEEP)
    enter_deepsleep(remaining);
#endif
  }
}

static timestamp_t hal_get_timestamp(void)
{
#if defined(REALTIME_EMULATION)
  /* us * 2^20 / 10^6, reduced to avoid overflows */
  return (timestamp_t)((uint64_t)esp_timer_get_time() * 16384 / 15625);
#else
  return millis() * (1000 / SPEED_DIVIDER);
#endif
}

static void hal_update_screen(void)
{
  displayTama();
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

static void hal_set_frequency(u32_t freq)
{
  current_freq = freq;
}

static void hal_play_frequency(bool_t en)
{
#ifdef ENABLE_TAMA_SOUND
  if (en)
  {

#if defined(ESP32)
    esp32_tone(PIN_BUZZER, current_freq, 500, BUZZER_CHANNEL);
#else
    tone(PIN_BUZZER, current_freq);
#endif
  }
  else
  {
#if defined(ESP32)
    esp32_noTone(PIN_BUZZER, BUZZER_CHANNEL);
#else
    noTone(PIN_BUZZER);
#ifdef ENABLE_TAMA_SOUND_ACTIVE_LOW
    digitalWrite(PIN_BUZZER, HIGH);
#endif
#endif
  }
#endif
}

/* Buttons held through the serial debug input */
static bool_t serial_pressed[3] = {0};

static void update_button(button_t btn, uint8_t pin)
{
  bool pressed = serial_pressed[btn] || digitalRead(pin) == BUTTON_VOLTAGE_LEVEL_PRESSED;
  hw_set_button(btn, pressed ? BTN_STATE_PRESSED : BTN_STATE_RELEASED);
}

static int hal_handler(void)
{
#ifdef ENABLE_SERIAL_DEBUG_INPUT
  /* '1'/'2' press/release left, '3'/'4' middle, '5'/'6' right */
  if (Serial.available() > 0)
  {
    int incomingByte = Serial.read();
    if (incomingByte >= '1' && incomingByte <= '6')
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
    .log = &hal_log,
    .sleep_until = &hal_sleep_until,
    .get_timestamp = &hal_get_timestamp,
    .update_screen = &hal_update_screen,
    .set_lcd_matrix = &hal_set_lcd_matrix,
    .set_lcd_icon = &hal_set_lcd_icon,
    .set_frequency = &hal_set_frequency,
    .play_frequency = &hal_play_frequency,
    .handler = &hal_handler,
};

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
    uint8_t mask = 0b10000000;
    mask = mask >> (i % 8);
    if ((matrix_buffer[tamaLCD_y][i / 8] & mask) != 0)
    {
      display.drawBox(i + i + i + 16, ActualLCD_y, 2, thick);
    }
  }
}

void drawTamaSelection(uint8_t y)
{
  uint8_t i;
  for (i = 0; i < 7; i++)
  {
    if (icon_buffer[i])
      drawTriangle(i * 16 + 5, y);
    display.drawXBMP(i * 16 + 4, y + 6, 16, 9, bitmaps + i * 18);
  }
  if (icon_buffer[7])
  {
    drawTriangle(7 * 16 + 5, y);
    display.drawXBMP(7 * 16 + 4, y + 6, 16, 9, bitmaps + 7 * 18);
  }
}

void displayTama()
{
  uint8_t j;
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

#ifdef ENABLE_DUMP_STATE_TO_SERIAL_WHEN_START
void dumpStateToSerial()
{
  uint16_t i, count = 0;
  char tmp[10];
  cpu_get_state(&cpuState);
  u4_t *memTemp = cpuState.memory;
  uint8_t *cpuS = (uint8_t *)&cpuState;

  Serial.println("");
  Serial.println("static const uint8_t hardcodedState[] PROGMEM = {");
  for (i = 0; i < sizeof(cpu_state_t); i++, count++)
  {
    sprintf(tmp, "0x%02X,", cpuS[i]);
    Serial.print(tmp);
    if ((count % 16) == 15)
      Serial.println("");
  }
  for (i = 0; i < MEMORY_SIZE; i++, count++)
  {
    sprintf(tmp, "0x%02X,", memTemp[i]);
    Serial.print(tmp);
    if ((count % 16) == 15)
      Serial.println("");
  }
  Serial.println("};");
  /*
    Serial.println("");
    Serial.println("static const uint8_t bitmaps[] PROGMEM = {");
    for(i=0;i<144;i++) {
      sprintf(tmp, "0x%02X,", bitmaps_raw[i]);
      Serial.print(tmp);
      if ((i % 18)==17) Serial.println("");
    }
    Serial.println("};");  */
}
#endif

uint8_t reverseBits(uint8_t num)
{
  uint8_t reverse_num = 0;
  uint8_t i;
  for (i = 0; i < 8; i++)
  {
    if ((num & (1 << i)))
      reverse_num |= 1 << ((8 - 1) - i);
  }
  return reverse_num;
}

void setup()
{
  Serial.begin(SERIAL_BAUD);
#if defined(BOARD_ESP32C3_OLED_042)
  Serial.setTxTimeoutMs(0); // USB serial: never stall when no PC is listening
#endif

  pinMode(PIN_BTN_L, BUTTON_PIN_MODE);
  pinMode(PIN_BTN_M, BUTTON_PIN_MODE);
  pinMode(PIN_BTN_R, BUTTON_PIN_MODE);

#if defined(ESP32)
  ledcSetup(BUZZER_CHANNEL, 262, 8);
#endif

#if defined(BOARD_ESP32C3_OLED_042)
  display.setBusClock(400000);
#endif
  display.begin();

  tamalib_register_hal(&hal);
  tamalib_set_framerate(TAMA_DISPLAY_FRAMERATE);
  tamalib_init(TIMESTAMP_FREQ);

#if defined(ENABLE_AUTO_SAVE_STATUS) || defined(ENABLE_LOAD_STATE_FROM_EEPROM)
  initEEPROM();
#endif

#ifdef ENABLE_LOAD_STATE_FROM_EEPROM
  if (validEEPROM())
  {
    loadStateFromEEPROM(&cpuState);
  }
  else
  {
    Serial.println(F("No magic number in state, skipping state restore"));
  }
#elif ENABLE_LOAD_HARCODED_STATE_WHEN_START
  loadHardcodedState();
#endif

#ifdef ENABLE_DUMP_STATE_TO_SERIAL_WHEN_START
  dumpStateToSerial();
#endif
}

void enter_deepsleep(uint32_t _ms)
{
#ifdef ENABLE_DEEPSLEEP
  // save CURRENT STATE
  saveStateToEEPROM(&cpuState);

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
#ifdef ENABLE_AUTO_SAVE_STATUS
  if ((millis() - lastSaveTimestamp) > (AUTO_SAVE_MINUTES * 60UL * 1000UL))
  {
    lastSaveTimestamp = millis();
    saveStateToEEPROM(&cpuState);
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
