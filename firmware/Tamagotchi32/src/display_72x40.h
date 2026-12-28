#pragma once
/*
 * Renderer for the 0.42" 72x40 OLED found on small ESP32-C3 boards.
 * The 32x16 LCD is drawn at 2x (64x32, centered), with the 8 icons in a row below.
 * The selected icon is inverted. Included by main.cpp, uses its buffers.
 */

#define SMALL_ICON_SIZE 7
#define ICON_CELL_WIDTH 9
#define ICON_ROW_Y 32
#define LCD_OFFSET_X 4

/* 7x7 icons in XBM format, one byte per row */
static const uint8_t small_icons[ICON_NUM][SMALL_ICON_SIZE] PROGMEM = {
  {0x25, 0x35, 0x37, 0x32, 0x22, 0x22, 0x22}, // food
  {0x1C, 0x22, 0x22, 0x22, 0x1C, 0x1C, 0x08}, // light
  {0x60, 0x70, 0x38, 0x1C, 0x06, 0x19, 0x18}, // game
  {0x50, 0x20, 0x58, 0x14, 0x0A, 0x07, 0x03}, // medicine
  {0x06, 0x07, 0x46, 0x7E, 0x7E, 0x3C, 0x00}, // bathroom
  {0x3E, 0x41, 0x49, 0x59, 0x41, 0x3E, 0x00}, // status
  {0x21, 0x53, 0x47, 0x27, 0x07, 0x23, 0x01}, // discipline
  {0x3E, 0x63, 0x55, 0x41, 0x5D, 0x63, 0x3E}, // attention
};

void displayTama()
{
  display.clearBuffer();

  for (uint8_t y = 0; y < LCD_HEIGHT; y++)
  {
    for (uint8_t x = 0; x < LCD_WIDTH; x++)
    {
      if (matrix_buffer[y][x / 8] & (0b10000000 >> (x % 8)))
        display.drawBox(LCD_OFFSET_X + x * 2, y * 2, 2, 2);
    }
  }

  display.setBitmapMode(1); // transparent, so icons can be drawn inverted
  for (uint8_t i = 0; i < ICON_NUM; i++)
  {
    const uint8_t x = i * ICON_CELL_WIDTH;
    const bool attention = (i == ICON_NUM - 1);
    if (attention && !icon_buffer[i])
      continue; // only shown while the pet is calling

    if (icon_buffer[i] && !attention)
    {
      display.drawBox(x, ICON_ROW_Y, ICON_CELL_WIDTH, SMALL_ICON_SIZE + 1);
      display.setDrawColor(0);
    }
    display.drawXBMP(x + 1, ICON_ROW_Y + 1, SMALL_ICON_SIZE, SMALL_ICON_SIZE, small_icons[i]);
    display.setDrawColor(1);
  }

  display.sendBuffer();
}
