#pragma once
/*
 * Speed of the emulation, set over the serial port. Included by main.cpp.
 * The time inside the pet runs faster with it: its age, its clock and its needs.
 */

#define SPEED_MAX 0 // as fast as the chip can
#define SPEED_FASTEST_STEP 128

static uint8_t speed = 1;
static bool speed_behind = false; // the chip does not reach the selected speed
static bool save_requested = false;

/* Start of the measurement of the speed really reached */
static uint32_t speed_ticks = 0;
static uint32_t speed_since = 0;

static void restart_speed_measurement()
{
  speed_ticks = *cpu_get_state()->tick_counter;
  speed_since = millis();
}

static void set_speed(uint8_t new_speed)
{
  if (new_speed == speed)
    return;
  speed = new_speed;
  speed_behind = false;
  tamalib_set_speed(speed);
  cpu_sync_ref_timestamp(); // do not catch up on time missed at the old speed
  restart_speed_measurement();
}

/* Called regularly, before the CPU runs */
static void check_speed()
{
  if (speed == 1)
    return;
  if (speed_behind)
  {
    speed_behind = false;
    cpu_sync_ref_timestamp();
  }
  if (millis() - speed_since > 60000)
    restart_speed_measurement(); // long before the ticks overflow
}

#ifdef ENABLE_SERIAL_DEBUG_INPUT
static void print_speed()
{
  char line[64];
  if (speed == SPEED_MAX)
    snprintf(line, sizeof(line), "Speed: maximum");
  else
    snprintf(line, sizeof(line), "Speed: %ux", speed);
  Serial.print(line);

  const uint32_t elapsed = millis() - speed_since;
  if (speed != 1 && elapsed >= 1000)
  {
    const uint32_t ticks = *cpu_get_state()->tick_counter - speed_ticks;
    snprintf(line, sizeof(line), ", reaching %ux", (unsigned)((uint64_t)ticks * 1000 / 32768 / elapsed));
    Serial.print(line);
  }
  Serial.println("");
}

/* 'n' normal, '+'/'-' double/halve, 'm' maximum, '?' show */
static bool handle_speed_command(int command)
{
  const uint8_t old_speed = speed;

  switch (command)
  {
  case 'n':
    set_speed(1);
    break;
  case '+':
    if (speed != SPEED_MAX && speed < SPEED_FASTEST_STEP)
      set_speed(speed * 2);
    break;
  case '-':
    if (speed == SPEED_MAX)
      set_speed(SPEED_FASTEST_STEP);
    else if (speed > 1)
      set_speed(speed / 2);
    break;
  case 'm':
    set_speed(SPEED_MAX);
    break;
  case '?':
    break;
  default:
    return false;
  }

  /* Hours can have passed since the last save */
  if (speed == 1 && old_speed != 1)
    save_requested = true;
  print_speed();
  return true;
}
#endif
