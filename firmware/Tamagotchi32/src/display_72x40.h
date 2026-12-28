#pragma once
/*
 * Renderer for the 0.42" 72x40 OLED found on small ESP32-C3 boards.
 * The 32x16 LCD is drawn at 2x (64x32, centered), with the 8 icons in a row below.
 * The selected icon is inverted. Included by main.cpp, uses its buffers.
 */

#define ICON_CELL_WIDTH 9
#define ICON_ROW_Y 32
#define LCD_OFFSET_X 4

void displayTama()
{
  prepare_frame();
  display.clearBuffer();

  for (uint8_t y = 0; y < LCD_HEIGHT; y++)
  {
    for (uint8_t x = 0; x < LCD_WIDTH; x++)
    {
      if (lcd_pixel(x, y))
        display.drawBox(LCD_OFFSET_X + x * 2, y * 2, 2, 2);
    }
  }

  display.setBitmapMode(1); // transparent, so icons can be drawn inverted
  for (uint8_t i = 0; i < ICON_NUM; i++)
  {
    const bool lit = lcd_icon(i);
    const uint8_t x = i * ICON_CELL_WIDTH;
    const bool attention = (i == ICON_NUM - 1);
    if (attention && !lit)
      continue; // only shown while the pet is calling

    if (lit && !attention)
    {
      display.drawBox(x, ICON_ROW_Y, ICON_CELL_WIDTH, SMALL_ICON_SIZE + 1);
      display.setDrawColor(0);
    }
    display.drawXBMP(x + 1, ICON_ROW_Y + 1, SMALL_ICON_SIZE, SMALL_ICON_SIZE, small_icons[i]);
    display.setDrawColor(1);
  }

  display.sendBuffer();
}
