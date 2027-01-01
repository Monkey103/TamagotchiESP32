#include <Arduino.h>
#include <EEPROM.h>
#if defined(ESP32)
#include <Preferences.h>
#endif
#include "cpu.h"
#include "savestate.h"

/* Identifies a Digimon Ver. 3 state. Must be changed along with the ROM or saved_state_t.
 * States of the former Tamagotchi firmware start with 0x12 and are ignored. */
#define SAVE_MAGIC 0x33474944UL // "DIG3"
#define SAVE_VERSION 1

typedef struct
{
  uint32_t magic;
  uint16_t version;
  uint16_t size;

  uint32_t tick_counter;
  uint32_t clk_timer_2hz_timestamp;
  uint32_t clk_timer_4hz_timestamp;
  uint32_t clk_timer_8hz_timestamp;
  uint32_t clk_timer_16hz_timestamp;
  uint32_t clk_timer_32hz_timestamp;
  uint32_t clk_timer_64hz_timestamp;
  uint32_t clk_timer_128hz_timestamp;
  uint32_t clk_timer_256hz_timestamp;
  uint32_t prog_timer_timestamp;
  uint32_t call_depth;
  uint16_t pc;
  uint16_t x;
  uint16_t y;
  uint8_t a;
  uint8_t b;
  uint8_t np;
  uint8_t sp;
  uint8_t flags;
  uint8_t prog_timer_enabled;
  uint8_t prog_timer_data;
  uint8_t prog_timer_rld;
  uint8_t cpu_halted;

  struct
  {
    uint8_t factor_flag_reg;
    uint8_t mask_reg;
    uint8_t triggered;
  } interrupts[INT_SLOT_NUM];

  uint8_t memory[MEM_BUFFER_SIZE];
} saved_state_t;

/* Applies F to every plain field of the CPU state */
#define FOR_EACH_FIELD(F) \
  F(tick_counter) \
  F(clk_timer_2hz_timestamp) \
  F(clk_timer_4hz_timestamp) \
  F(clk_timer_8hz_timestamp) \
  F(clk_timer_16hz_timestamp) \
  F(clk_timer_32hz_timestamp) \
  F(clk_timer_64hz_timestamp) \
  F(clk_timer_128hz_timestamp) \
  F(clk_timer_256hz_timestamp) \
  F(prog_timer_timestamp) \
  F(call_depth) \
  F(pc) \
  F(x) \
  F(y) \
  F(a) \
  F(b) \
  F(np) \
  F(sp) \
  F(flags) \
  F(prog_timer_enabled) \
  F(prog_timer_data) \
  F(prog_timer_rld) \
  F(cpu_halted)

static saved_state_t saved;

void initEEPROM()
{
#if defined(ESP8266) || defined(ESP32)
  EEPROM.begin(sizeof(saved_state_t));
#endif
}

static bool valid_state()
{
  return saved.magic == SAVE_MAGIC && saved.version == SAVE_VERSION && saved.size == sizeof(saved_state_t);
}

bool validEEPROM()
{
  EEPROM.get(0, saved);
  return valid_state();
}

/* From saved to the CPU */
static void apply_state()
{
  state_t *cpu = cpu_get_state();

#define LOAD_FIELD(name) *cpu->name = saved.name;
  FOR_EACH_FIELD(LOAD_FIELD)
#undef LOAD_FIELD

  for (uint8_t i = 0; i < INT_SLOT_NUM; i++)
  {
    cpu->interrupts[i].factor_flag_reg = saved.interrupts[i].factor_flag_reg;
    cpu->interrupts[i].mask_reg = saved.interrupts[i].mask_reg;
    cpu->interrupts[i].triggered = saved.interrupts[i].triggered;
  }
  memcpy(cpu->memory, saved.memory, sizeof(saved.memory));

  /* Restore the LCD, the buzzer and the CPU clock from the registers */
  cpu_refresh_hw();
  cpu_sync_ref_timestamp();
}

void loadStateFromEEPROM()
{
  EEPROM.get(0, saved);
  apply_state();
}

void eraseStateFromEEPROM()
{
  for (uint32_t i = 0; i < sizeof(saved_state_t); i++)
    EEPROM.write(i, 0);
#if defined(ESP8266) || defined(ESP32)
  EEPROM.commit();
#endif
}

/* From the CPU to saved */
static void collect_state()
{
  state_t *cpu = cpu_get_state();

  memset(&saved, 0, sizeof(saved));
  saved.magic = SAVE_MAGIC;
  saved.version = SAVE_VERSION;
  saved.size = sizeof(saved_state_t);

#define SAVE_FIELD(name) saved.name = *cpu->name;
  FOR_EACH_FIELD(SAVE_FIELD)
#undef SAVE_FIELD

  for (uint8_t i = 0; i < INT_SLOT_NUM; i++)
  {
    saved.interrupts[i].factor_flag_reg = cpu->interrupts[i].factor_flag_reg;
    saved.interrupts[i].mask_reg = cpu->interrupts[i].mask_reg;
    saved.interrupts[i].triggered = cpu->interrupts[i].triggered;
  }
  memcpy(saved.memory, cpu->memory, sizeof(saved.memory));
}

void saveStateToEEPROM()
{
  collect_state();
  EEPROM.put(0, saved);
#if defined(ESP8266) || defined(ESP32)
  EEPROM.commit();
#endif
}

#if defined(ESP32)
#define BACKUP_NAMESPACE "digibackup"
#define BACKUP_KEY "state"

/* From the backup to saved */
static bool read_backup()
{
  Preferences store;
  if (!store.begin(BACKUP_NAMESPACE, true))
    return false;
  const size_t size = store.getBytes(BACKUP_KEY, &saved, sizeof(saved));
  store.end();
  return size == sizeof(saved) && valid_state();
}

bool backupState()
{
  Preferences store;
  collect_state();
  if (!store.begin(BACKUP_NAMESPACE, false))
    return false;
  const size_t size = store.putBytes(BACKUP_KEY, &saved, sizeof(saved));
  store.end();
  if (size != sizeof(saved) || !read_backup())
    return false;

  /* What was read back must be the current state */
  return memcmp(saved.memory, cpu_get_state()->memory, sizeof(saved.memory)) == 0;
}

bool restoreStateFromBackup()
{
  if (!read_backup())
    return false;
  apply_state();
  return true;
}
#endif
