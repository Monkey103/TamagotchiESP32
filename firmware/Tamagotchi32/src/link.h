#pragma once
#include <driver/adc.h>
#include <esp_adc_cal.h>
#include <esp_timer.h>
/*
 * Link prong of the V-Pet on a GPIO, to battle a real device. Included by main.cpp.
 * The ROM does the whole protocol, this only connects its pin to the outside: driven low or
 * high while sending, released with a pull-up while listening.
 *
 * Packets last about 150 ms, with bits of 4 ms. While they are exchanged, the CPU must follow
 * the clock exactly and nothing slow can run: link_active() tells when. It ends shortly after
 * the last level change, so that a line stuck low or a noisy one cannot freeze the display.
 *
 * The CPU still runs late at times, by 4 ms at worst so far, and other devices refuse a packet with
 * pulses changed by that. So what the ROM sends goes out later, at exact times given by a timer, and
 * what it receives is recorded with the time and read back as it was at the time of the CPU.
 * An answer must not come later than the one of a real V-Pet for that. It always begins with a long low, so
 * this is started on time without waiting for the ROM, and the CPU runs as fast as it can until it is ahead.
 */

#define LINK_DELAY_US 14000    // from the ROM to the pin: 6 ms for the CPU, and what the packets sent are shorter
#define LINK_ROM_ANSWER_US 19000 // from the end of a packet to the answer of the ROM
#define LINK_ANSWER_WAIT_US 50000 // for the ROM to send the answer that was started
#define LINK_QUEUE_SIZE 32     // a power of 2

/* The other device runs on about 3 V or less, its prong must not get the 3.3 V of this chip. So for a high level
 * the line is only pushed up for some microseconds and then let go: it stays there, as the other device has a
 * weak pull-up and some capacitance. How long that takes is measured at the start of each packet. */
#define LINK_HIGH_MV 2400      // the ADC reads up to about 2500
#define LINK_PUSH_FIRST_US 3
#define LINK_PUSH_MAX_US 300

#define LINK_QUIET_MS 250    // longer than the wait for a reply and than any pulse
#define LINK_SESSION_MS 2000 // a battle takes 4 packets, about 600 ms
#define LINK_PAUSE_MS 200    // for the display, after a session that did not end by itself

static bool link_busy = false; // as of the last call to link_active()
static uint32_t link_late_us = 0; // how far the CPU was behind the clock, at worst
static uint16_t link_late_pc = 0; // what it ran then
static uint8_t link_slips = 0;    // changes sent too late
static bool link_running_ahead = false;
static volatile uint32_t link_received_us = 0; // end of the last packet received
static volatile bool link_packet_end = false; // received one, at link_received_us
static bool link_answer_started = false;      // and sending the long low of the answer
static uint32_t link_started_at = 0;
static uint32_t link_changed_at = 0;
static uint32_t link_ended_at = 0;
static uint8_t link_output = LINK_RELEASED;          // as set by the ROM
static volatile uint8_t link_driven = LINK_RELEASED; // on the pin

static struct
{
  uint32_t us;
  uint8_t state;
} link_queue[LINK_QUEUE_SIZE];
static volatile uint8_t link_queue_in = 0;
static volatile uint8_t link_queue_out = 0;
static volatile bool link_timer_armed = false;
static esp_timer_handle_t link_timer = NULL;

/* Changes of the level while the line is released */
static struct
{
  uint32_t us;
  uint8_t level;
} link_record[LINK_QUEUE_SIZE];
static volatile uint8_t link_record_in = 0;
static volatile uint8_t link_record_out = 0;
static volatile bool link_record_full = false;
static portMUX_TYPE link_record_mux = portMUX_INITIALIZER_UNLOCKED;
static bool_t link_input = 1;

static bool link_active()
{
  if (!link_busy)
    return false;

  const uint32_t now = millis();
  if (now - link_changed_at > LINK_QUIET_MS || now - link_started_at > LINK_SESSION_MS)
  {
    link_busy = false;
    link_ended_at = now;
  }
  return link_busy;
}

static void link_changed()
{
  const uint32_t now = millis();
  set_speed(1); // the other device runs at the real speed
  link_changed_at = now;
  if (!link_busy && now - link_ended_at > LINK_PAUSE_MS)
  {
    link_busy = true;
    link_started_at = now;
    link_late_us = 0;
    link_slips = 0;
    link_packet_end = false;
    cpu_sync_ref_timestamp(); // catching up on a delay would shorten the pulses
    instruction_timestamp = last_timestamp;
  }
}

static void IRAM_ATTR record_link(uint32_t us, uint8_t level)
{
  static uint32_t change_us = 0;
  static uint8_t changes = 0; // of a packet, since the end of its long low
  static uint8_t last = 1;
  static uint16_t word = 0;
  if (level != last)
  {
    const uint32_t length = us - change_us;
    if (length > 30000)
      changes = level;
    else if (changes > 0)
    {
      changes++;
      if (!level && changes >= 4)
        word = (word >> 1) | (length > 1700 ? 0x8000 : 0);
      if (changes == 35) // start pulse and 16 bits
      {
        changes = 0;
        link_received_us = us;
        link_packet_end = (uint8_t)(word ^ (word >> 8)) == 0xFF; // the ROM does not answer others
      }
    }
    change_us = us;
    last = level;
  }

  if ((uint8_t)(link_record_in - link_record_out) >= LINK_QUEUE_SIZE)
  {
    link_record_full = true;
    return;
  }
  link_record[link_record_in % LINK_QUEUE_SIZE].us = us;
  link_record[link_record_in % LINK_QUEUE_SIZE].level = level;
  link_record_in = link_record_in + 1;
}

static esp_adc_cal_characteristics_t link_calibration;
static void trace_link(uint32_t us, uint8_t level, bool sent);
static uint32_t link_high_mv = 0; // reached by the last packet sent
static uint32_t link_push_us = LINK_PUSH_FIRST_US; // it took that long

static uint32_t read_link_mv()
{
  return esp_adc_cal_raw_to_voltage(adc1_get_raw((adc1_channel_t)digitalPinToAnalogChannel(PIN_LINK)), &link_calibration);
}

static void push_link(uint32_t us)
{
  portENTER_CRITICAL(&link_record_mux); // an interrupt would make it longer
  gpio_set_level((gpio_num_t)PIN_LINK, 1);
  gpio_set_direction((gpio_num_t)PIN_LINK, GPIO_MODE_INPUT_OUTPUT);
  delayMicroseconds(us);
  gpio_set_direction((gpio_num_t)PIN_LINK, GPIO_MODE_INPUT);
  portEXIT_CRITICAL(&link_record_mux);
}

/* At the start of a packet, what the last one took at once, then longer and longer: each reading takes time,
 * and the start pulse lasts 2 ms */
static void raise_link(bool measure)
{
  if (!measure)
  {
    push_link(link_push_us);
    return;
  }
  uint32_t us = link_push_us;
  push_link(us);
  while ((link_high_mv = read_link_mv()) < LINK_HIGH_MV && us < LINK_PUSH_MAX_US)
  {
    const uint32_t more = min(us / 2 + 1, (uint32_t)LINK_PUSH_MAX_US - us);
    push_link(more);
    us += more;
  }
  link_push_us = link_high_mv > LINK_HIGH_MV + 200 && us > LINK_PUSH_FIRST_US ? us * 9 / 10 : us;
}

static void drive_link(uint8_t state)
{
  static uint32_t low_us = 0; // since when
  const uint8_t previous = link_driven;
  link_driven = state;
  trace_link((uint32_t)esp_timer_get_time(), state != LINK_LOW, true);
  if (state == LINK_RELEASED)
  {
    gpio_set_direction((gpio_num_t)PIN_LINK, GPIO_MODE_INPUT);
    gpio_set_pull_mode((gpio_num_t)PIN_LINK, GPIO_PULLUP_ONLY);
    portENTER_CRITICAL(&link_record_mux);
    record_link((uint32_t)esp_timer_get_time(), previous == LINK_HIGH || gpio_get_level((gpio_num_t)PIN_LINK));
    portEXIT_CRITICAL(&link_record_mux);
  }
  else
  {
    gpio_set_pull_mode((gpio_num_t)PIN_LINK, GPIO_FLOATING); // to 3.3 V as well
    if (state == LINK_LOW)
    {
      gpio_set_level((gpio_num_t)PIN_LINK, 0);
      gpio_set_direction((gpio_num_t)PIN_LINK, GPIO_MODE_INPUT_OUTPUT);
      low_us = (uint32_t)esp_timer_get_time();
    }
    else if (previous == LINK_LOW) // a released line is high already
    {
      raise_link((uint32_t)esp_timer_get_time() - low_us > 30000);
    }
  }
}

/* Runs in a task of higher priority than the emulation, never the other way around */
static void link_timer_callback(void *)
{
  while (link_queue_out != link_queue_in)
  {
    const uint8_t i = link_queue_out % LINK_QUEUE_SIZE;
    const int32_t wait = (int32_t)(link_queue[i].us - (uint32_t)esp_timer_get_time());
    if (wait > 0)
    {
      esp_timer_start_once(link_timer, wait);
      return;
    }
    drive_link(link_queue[i].state);
    link_queue_out = link_queue_out + 1;
  }
  link_timer_armed = false;
}

/* Lengths in us of the parts of a packet, from DMComm. Those of the ROM are a little different, mostly a high
 * part of 1000 us for a 0, and a Digital Monster Ver. 20th refuses them when sent by this chip. */
#define LINK_LEAD_US 3000 // high before the packet
#define LINK_LONG_LOW_US 59000
#define LINK_START_HIGH_US 2083
#define LINK_START_LOW_US 917
#define LINK_0_HIGH_US 850
#define LINK_0_LOW_US 3167
#define LINK_1_HIGH_US 2667
#define LINK_1_LOW_US 1667
#define LINK_END_US 400       // high after the last bit
#define LINK_ANSWER_US 13000  // from the end of a packet received to the long low

static uint32_t link_packet_at = 0; // in ms
static uint8_t link_packet = 0;     // sent in this exchange
static bool link_listening = false; // the ROM looks at the line

/* Before each packet sent */
static void check_new_exchange()
{
  if (millis() - link_packet_at > 1000)
    link_packet = 0;
  link_packet_at = millis();
}

static void queue_link(uint32_t us, uint8_t state)
{
  if (link_timer == NULL)
  {
    esp_timer_create_args_t args = {};
    args.callback = link_timer_callback;
    args.name = "link";
    esp_timer_create(&args, &link_timer);
  }

  if ((int32_t)((uint32_t)esp_timer_get_time() - us) > 50)
    link_slips++;
  while ((uint8_t)(link_queue_in - link_queue_out) >= LINK_QUEUE_SIZE)
    delay(1); // never with the pulses of the ROM
  link_queue[link_queue_in % LINK_QUEUE_SIZE].us = us;
  link_queue[link_queue_in % LINK_QUEUE_SIZE].state = state;
  link_queue_in = link_queue_in + 1;
  if (!link_timer_armed)
  {
    link_timer_armed = true;
    const int32_t wait = (int32_t)(us - (uint32_t)esp_timer_get_time());
    esp_timer_start_once(link_timer, wait > 0 ? wait : 0);
  }
}

static uint32_t sent_us = 0; // last change on the pin, or planned

/* While following the clock: starts the answer to a packet, and ends it if the ROM does not send one */
static void check_answer()
{
  if (link_answer_started)
  {
    if ((uint32_t)esp_timer_get_time() - link_received_us > LINK_ANSWER_WAIT_US)
    {
      link_answer_started = false;
      queue_link((uint32_t)esp_timer_get_time(), LINK_RELEASED);
    }
    return;
  }
  if ((int32_t)(instruction_timestamp - link_received_us) < 0)
    return; // the ROM is still reading it
  link_packet_end = false;

  check_new_exchange();
  if (link_output != LINK_RELEASED || link_timer_armed || link_packet >= 2 || !link_listening)
    return;
  sent_us = link_received_us + LINK_ANSWER_US;
  const uint32_t soonest = (uint32_t)esp_timer_get_time() + LINK_LEAD_US + 100;
  if ((int32_t)(soonest - sent_us) > 0)
    sent_us = soonest;
  queue_link(sent_us - LINK_LEAD_US, LINK_HIGH);
  queue_link(sent_us, LINK_LOW);
  link_input = 1;
  link_record_out = link_record_in;
  link_answer_started = true;
  link_running_ahead = true;
  cpu_run_ahead(LINK_ROM_ANSWER_US + LINK_DELAY_US - LINK_ANSWER_US);
}

static void hal_set_link(link_state_t state)
{
  static uint32_t rom_us = 0;      // last change by the ROM
  static uint8_t part = 0;         // of the packet
  static bool bit = false;

  if (state == link_output)
    return;
  const bool starting = link_output == LINK_RELEASED;
  link_output = state;
  link_changed();

  /* When the CPU should have done this, unless it does not follow the clock yet */
  const uint32_t now = (uint32_t)esp_timer_get_time();
  const int32_t late = (int32_t)(now - instruction_timestamp);
  const uint32_t us = late > -5000 && late < 60000 ? instruction_timestamp : now;
  const uint32_t length = us - rom_us;
  rom_us = us;

  if (starting)
  {
    check_new_exchange();
    link_packet++;
    part = 0;
    link_packet_end = false;
    if (link_answer_started)
    {
      link_answer_started = false;
      return; // already done
    }
    sent_us = us + LINK_DELAY_US;
    if (state == LINK_LOW)
      queue_link(sent_us - LINK_LEAD_US, LINK_HIGH);
    queue_link(sent_us, state);
    return;
  }

  /* This ends a part of the packet: long low, start high and low, 16 times high and low, end */
  uint32_t send;
  part++;
  if (part == 1)
    send = LINK_LONG_LOW_US;
  else if (part == 2)
    send = LINK_START_HIGH_US;
  else if (part == 3)
    send = LINK_START_LOW_US;
  else if (part > 35)
    send = LINK_END_US;
  else if (part % 2 == 0)
  {
    bit = length > 1700;
    send = bit ? LINK_1_HIGH_US : LINK_0_HIGH_US;
  }
  else
    send = bit ? LINK_1_LOW_US : LINK_0_LOW_US;

  sent_us += send;
  queue_link(sent_us, state);
}

static bool_t hal_get_link(void)
{
  link_listening = true;
  /* The end of what the ROM sent is still on its way */
  if (link_timer_armed || link_driven != LINK_RELEASED)
    return 1;

  const uint32_t us = link_busy ? instruction_timestamp : (uint32_t)esp_timer_get_time();
  bool_t level = link_input;
  while (link_record_out != link_record_in && (int32_t)(link_record[link_record_out % LINK_QUEUE_SIZE].us - us) <= 0)
  {
    const bool_t next = link_record[link_record_out % LINK_QUEUE_SIZE].level;
    link_record_out = link_record_out + 1;
    if (next != level)
    {
      level = next;
      break; // one change at a time, so that the ROM sees each of them
    }
  }
  if (link_record_full) // nobody was reading, or the line is noisy
  {
    link_record_out = link_record_in;
    link_record_full = false;
    level = gpio_get_level((gpio_num_t)PIN_LINK);
  }
  if (level != link_input)
  {
    link_input = level;
    link_changed();
  }
  return level;
}
