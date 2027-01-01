#pragma once
/*
 * Link test, switched on and off with 'L' over the serial port. Included by main.cpp.
 * - outside of the battle screen, shows what is connected to the link prong
 * - after each exchange, shows the packets seen on the line and their timing
 * - measures the high level of both sides
 */

#define LINK_TEST_INTERVAL_MS 500
#define LINK_TRACE_QUIET_US 400000
#define LINK_TRACE_SIZE 320 // 4 packets are about 150 level changes

typedef struct
{
  uint32_t us;
  uint8_t level;
  uint8_t sent; // driven by us
} link_edge_t;

static link_edge_t link_trace[LINK_TRACE_SIZE];

/* What we send is traced as it is sent: the voltage after a push may be too low to be read as high */
static void IRAM_ATTR trace_link(uint32_t us, uint8_t level, bool sent)
{
  const uint16_t i = link_trace_count;
  if (!link_test || i >= LINK_TRACE_SIZE || (i == 0 ? level : link_trace[i - 1].level == level))
    return;
  link_trace[i].us = us;
  link_trace[i].level = level;
  link_trace[i].sent = sent;
  link_trace_count = i + 1;
}

/* The USB buffer is small and never waited for: give it time */
static void link_test_print(const char *format, ...)
{
  char line[100];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  Serial.println(line);
  delay(5);
}

/* Voltage on the released pin, after having been pulled up or down */
static uint32_t link_voltage(uint8_t pull)
{
  pinMode(PIN_LINK, pull);
  delay(2);
  pinMode(PIN_LINK, INPUT);
  delay(5);
  return analogReadMilliVolts(PIN_LINK);
}

#define LINK_MV_UNKNOWN 0
static uint32_t link_other_mv = LINK_MV_UNKNOWN; // high level of the other device

/* In the middle of the high part of the start pulse of the other device, after its long low */
static void measure_link_voltage()
{
  const uint16_t count = link_trace_count;
  if (link_other_mv != LINK_MV_UNKNOWN || link_driven != LINK_RELEASED || count < 2 || count > LINK_TRACE_SIZE)
    return;
  const link_edge_t &edge = link_trace[count - 1];
  if (!edge.level || link_trace[count - 2].sent || edge.us - link_trace[count - 2].us < 30000)
    return;
  const uint32_t age = (uint32_t)esp_timer_get_time() - edge.us;
  if (age > 300 && age < 1500)
    link_other_mv = read_link_mv();
}

static void show_link_voltages()
{
  if (link_other_mv != LINK_MV_UNKNOWN)
    link_test_print("  Other: high at %u.%02u V", (unsigned)(link_other_mv / 1000), (unsigned)(link_other_mv % 1000 / 10));
  if (link_high_mv != LINK_MV_UNKNOWN)
    link_test_print("  DigiPet: high at %u.%02u V, pushed for %u us", (unsigned)(link_high_mv / 1000),
                    (unsigned)(link_high_mv % 1000 / 10), (unsigned)link_push_us);
  link_other_mv = LINK_MV_UNKNOWN;
  link_high_mv = LINK_MV_UNKNOWN;
}

static void show_link_connection()
{
  detachInterrupt(PIN_LINK);
  const uint32_t from_low = link_voltage(INPUT_PULLDOWN);
  const uint32_t from_high = link_voltage(INPUT_PULLUP);
  prepare_link_pin();

  /* An open pin stays where it was pulled, a connected one goes to the level of the other side */
  const char *state;
  if (from_high < 400)
    state = "GROUND";
  else if (from_low > 1000)
    state = "DEVICE";
  else
    state = "OPEN";

  static const char *last_state = "";
  static uint8_t repeats = 0;
  if (state == last_state && ++repeats < 10)
    return;
  last_state = state;
  repeats = 0;
  link_test_print("Link: %s (%u.%02u V / %u.%02u V)", state, (unsigned)(from_low / 1000), (unsigned)(from_low % 1000 / 10),
                  (unsigned)(from_high / 1000), (unsigned)(from_high % 1000 / 10));
}

static void show_link_trace()
{
  const uint16_t count = link_trace_count;
  int8_t bits = -2; // -2: waiting for the long low, -1: start pulse, then the number of bits
  uint16_t word = 0;
  uint8_t packets = 0;
  uint8_t bit = 0;
  uint32_t start_high = 0, start_low = 0;
  uint32_t shortest[2][2], longest[2][2]; // of the bits 0 and 1, low and high part

  link_test_print("Exchange: %u level changes%s", count, count >= LINK_TRACE_SIZE ? " (too many, cut off)" : "");
  for (uint16_t i = 1; i < count; i++)
  {
    const uint32_t length = link_trace[i].us - link_trace[i - 1].us;
    const bool was_high = !link_trace[i].level;
    if (!was_high && length > 30000)
    {
      if (bits >= 0)
        link_test_print("  incomplete, %d bits", bits);
      bits = -1;
      link_test_print("  %s: low %u ms, after %u ms", link_trace[i - 1].sent ? "DigiPet" : "Other", (unsigned)(length / 1000),
                      i >= 2 ? (unsigned)((link_trace[i - 1].us - link_trace[i - 2].us) / 1000) : 0);
      continue;
    }
    if (bits == -2)
      continue;
    if (bits == -1)
    {
      bits = 0;
      word = 0;
      start_high = length;
      start_low = 0;
      memset(shortest, 0xFF, sizeof(shortest));
      memset(longest, 0, sizeof(longest));
      continue;
    }
    if (was_high)
    {
      bit = length > 1700;
      word = (word >> 1) | (bit ? 0x8000 : 0);
      bits++;
    }
    else if (bits == 0)
    {
      start_low = length;
      continue;
    }
    if (length < shortest[bit][was_high])
      shortest[bit][was_high] = length;
    if (length > longest[bit][was_high])
      longest[bit][was_high] = length;
    if (bits == 16 && !was_high)
    {
      link_test_print("  %s: packet %04X, start %u+%u us", link_trace[i - 1].sent ? "DigiPet" : "Other", word, (unsigned)start_high,
                      (unsigned)start_low);
      for (uint8_t b = 0; b < 2; b++)
        link_test_print("    %u: high %u-%u us, low %u-%u us", b, (unsigned)shortest[b][1], (unsigned)longest[b][1],
                        (unsigned)shortest[b][0], (unsigned)longest[b][0]);
      packets++;
      bits = -2;
    }
  }
  if (bits >= 0)
    link_test_print("  incomplete, %d bits", bits);

  /* Something else than the known protocol: show the pulses themselves */
  if (packets == 0 || bits != -2)
  {
    for (uint16_t i = 1; i < count && i <= 60; i++)
      link_test_print("  %s %s %u us", link_trace[i - 1].sent ? "DigiPet" : "Other", link_trace[i - 1].level ? "high" : "low",
                      (unsigned)(link_trace[i].us - link_trace[i - 1].us));
  }
  if (link_slips)
    link_test_print("  %u changes were sent TOO LATE", link_slips);
  show_link_voltages();
  link_test_print("  end, %u packets, at most %u us late at %04X", packets, (unsigned)link_late_us, link_late_pc);
}

static void toggle_link_test()
{
  if (link_active() || link_output != LINK_RELEASED)
    return; // not in the middle of an exchange
  link_test = !link_test;
  link_trace_count = 0;
  if (link_test)
    prepare_link_pin();
  Serial.println(link_test ? "Link test on" : "Link test off");
}

/* Called regularly, does nothing while the devices talk */
static void run_link_test()
{
  static uint32_t checked_at = 0;
  if (!link_test)
    return;
  if (link_active() || link_output != LINK_RELEASED)
  {
    measure_link_voltage();
    return;
  }

  const uint16_t count = link_trace_count;
  if (count > 0)
  {
    if ((uint32_t)esp_timer_get_time() - link_trace[count - 1].us < LINK_TRACE_QUIET_US && count < LINK_TRACE_SIZE)
      return;
    show_link_trace();
    link_trace_count = 0;
    return;
  }

  /* Mode 5 is the battle screen, where the line must be left alone */
  if (millis() - checked_at < LINK_TEST_INTERVAL_MS || GET_RAM_MEMORY(cpu_get_state()->memory, 0x9) == 5)
    return;
  checked_at = millis();
  show_link_connection();
}
