#pragma once
/*
 * Shows the Japanese labels of the Digimon V-Pet in English.
 * The labels are recognized in a copy of the LCD content and drawn over, the emulated
 * device is not aware of it. A frame that does not match exactly is left as it is.
 * A frame is made of LCD_HEIGHT rows of 32 pixels, the leftmost one is the highest bit.
 */
#include "hw.h"

#define LABEL_ROWS 7
#define GLYPH_ROWS 5

typedef struct
{
  char letter;
  uint8_t width;
  uint8_t rows[GLYPH_ROWS];
} glyph_t;

static const glyph_t glyphs[] = {
  {'D', 3, {0b110, 0b101, 0b101, 0b101, 0b110}},
  {'E', 3, {0b111, 0b100, 0b110, 0b100, 0b111}},
  {'F', 3, {0b111, 0b100, 0b110, 0b100, 0b100}},
  {'G', 3, {0b011, 0b100, 0b101, 0b101, 0b011}},
  {'H', 3, {0b101, 0b101, 0b111, 0b101, 0b101}},
  {'I', 1, {0b1, 0b1, 0b1, 0b1, 0b1}},
  {'N', 4, {0b1001, 0b1101, 0b1011, 0b1001, 0b1001}},
  {'n', 3, {0b110, 0b101, 0b101, 0b101, 0b101}}, // narrow N
  {'O', 3, {0b111, 0b101, 0b101, 0b101, 0b111}},
  {'P', 3, {0b111, 0b101, 0b111, 0b100, 0b100}},
  {'R', 3, {0b110, 0b101, 0b110, 0b101, 0b101}},
  {'S', 3, {0b011, 0b100, 0b010, 0b001, 0b110}},
  {'T', 3, {0b111, 0b010, 0b010, 0b010, 0b010}},
  {'U', 3, {0b101, 0b101, 0b101, 0b101, 0b111}},
  {'Y', 3, {0b101, 0b101, 0b010, 0b010, 0b010}},
  {'W', 5, {0b10001, 0b10001, 0b10101, 0b10101, 0b01010}},
};

/* Titles of the status pages, at the top of the screen */
typedef struct
{
  const char *english;
  uint32_t rows[LABEL_ROWS];
} title_t;

static const title_t titles[] = {
  {"HUNGER", {0x00000000, 0x12204800, 0x3D744400, 0x1022F400, 0x3C445000, 0x520E5000, 0x52149000}},
  /* Same title with one more pixel, not seen with Ver. 3 */
  {"HUNGER", {0x00000000, 0x12204800, 0x7D744400, 0x1022F400, 0x3C445000, 0x520E5000, 0x52149000}},
  {"STRENGTH", {0x00000000, 0x10811002, 0x3C811104, 0x088111C8, 0x3E809110, 0x04A01388, 0x4CD42544}},
  {"DP", {0x00000000, 0x20044008, 0x79244410, 0x21144720, 0x5D124440, 0x41004E20, 0x41009510}},
  {"WIN", {0x40039100, 0x4040111C, 0x40739162, 0x40444902, 0x40E04102, 0x45508204, 0x38D30418}},
};

/* Shown after a battle that failed because of the connection, near the middle of the screen */
static const uint32_t message_retry[LABEL_ROWS] = {0x00000000, 0x00A8E100, 0x00A80100, 0x00A8E200, 0x00AC2E00, 0x002A2200, 0x00484200};

/* The two entries of the feeding and light menus, next to the arrow */
#define MENU_MASK 0x00FFFFFFUL
static const uint32_t menu_food[LABEL_ROWS] = {0x000000, 0x009000, 0xF9F800, 0x209000, 0x201000, 0x201000, 0xF8E000};
static const uint32_t menu_protein[LABEL_ROWS] = {0x080000, 0x141C21, 0xEBC041, 0x225CCD, 0x224941, 0x224841, 0x424842};
static const uint32_t menu_on[LABEL_ROWS] = {0x000000, 0x248000, 0x7A8000, 0x208000, 0x788000, 0xA4A000, 0xA4D400};
static const uint32_t menu_off[LABEL_ROWS] = {0x000000, 0x246000, 0x7A1000, 0x204000, 0x782000, 0xA41000, 0xA49400};

/* The units of the age and weight page, right of the numbers. The age is also on the grave, above its unit. The new ones are as tall as the digits. */
#define UNIT_MASK 0x000000FFUL
static const uint32_t unit_years[LABEL_ROWS] = {0x04, 0x7E, 0x04, 0x1E, 0x24, 0x44, 0x0C};
static const uint32_t unit_years_grave[LABEL_ROWS] = {0x08, 0xFC, 0x08, 0x3C, 0x48, 0x88, 0x18}; // one pixel to the left
static const uint32_t unit_weight[LABEL_ROWS] = {0x1C, 0x24, 0x1C, 0x06, 0x3C, 0x44, 0x38};
static const uint8_t letter_a[LABEL_ROWS] = {0b011000, 0b100100, 0b100100, 0b111100, 0b100100, 0b100100, 0b100100};
static const uint8_t letter_g[LABEL_ROWS] = {0b011000, 0b100100, 0b100000, 0b101100, 0b100100, 0b100100, 0b011000};

static bool label_matches(const uint32_t *frame, const uint32_t *label, uint32_t mask)
{
  for (uint8_t i = 0; i < LABEL_ROWS; i++)
  {
    if ((frame[i] & mask) != label[i])
      return false;
  }
  return true;
}

/* Replaces the masked part of the 8 rows by the text, starting at column x of row y */
static void draw_label(uint32_t *rows, uint32_t mask, const char *text, uint8_t x, uint8_t y)
{
  for (uint8_t i = 0; i < 8; i++)
    rows[i] &= ~mask;

  for (; *text; text++)
  {
    for (const glyph_t &glyph : glyphs)
    {
      if (glyph.letter != *text)
        continue;
      for (uint8_t i = 0; i < GLYPH_ROWS; i++)
        rows[y + i] |= (uint32_t)glyph.rows[i] << (32 - x - glyph.width);
      x += glyph.width + 1;
      break;
    }
  }
}

static void draw_unit(uint32_t *rows, const uint8_t *letter)
{
  for (uint8_t i = 0; i < LABEL_ROWS; i++)
    rows[i] = (rows[i] & ~UNIT_MASK) | letter[i];
}

static void translate_frame(uint32_t *frame)
{
  if (label_matches(frame, unit_years, UNIT_MASK) && label_matches(frame + 8, unit_weight, UNIT_MASK))
  {
    draw_unit(frame, letter_a);
    draw_unit(frame + 8, letter_g);
    return;
  }

  if (label_matches(frame + 8, unit_years_grave, UNIT_MASK))
  {
    draw_unit(frame + 8, letter_a);
    return;
  }

  for (const title_t &title : titles)
  {
    if (label_matches(frame, title.rows, 0xFFFFFFFFUL))
    {
      draw_label(frame, 0xFFFFFFFFUL, title.english, 0, 1);
      return;
    }
  }

  if (label_matches(frame, message_retry, 0xFFFFFFFFUL))
  {
    draw_label(frame, 0xFFFFFFFFUL, "RETRY", 6, 2);
    return;
  }

  if (label_matches(frame, menu_food, MENU_MASK) && label_matches(frame + 8, menu_protein, MENU_MASK))
  {
    /* "PROTEIN" needs the blank column between the arrow and the original text */
    draw_label(frame, MENU_MASK, "FOOD", 7, 2);
    draw_label(frame + 8, MENU_MASK, "PROTEIn", 7, 2);
    return;
  }

  if (label_matches(frame, menu_on, MENU_MASK) && label_matches(frame + 8, menu_off, MENU_MASK))
  {
    draw_label(frame, MENU_MASK, "ON", 7, 2);
    draw_label(frame + 8, MENU_MASK, "OFF", 7, 2);
  }
}
