/*
 * TamaLIB - A hardware agnostic Tamagotchi P1 emulation library
 *
 * Copyright (C) 2021 Jean-Christophe Rona <jc@rona.fr>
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
#include "hw.h"
#include "cpu.h"
#include "hal.h"

#define NOT_A_COLUMN		0xFF

/* SEG -> LCD column mapping of the 1997 Digimon V-Pet. Its LCD is wired upside down
 * compared to the Tamagotchi P1: COM0 is the bottom row. SEG 0, 9-11, 28 and 37-39
 * drive the icons, SEG 40-50 are not connected.
 */
static const u8_t seg_pos[40] = {
	NOT_A_COLUMN, 31, 30, 29, 28, 27, 26, 25, 24,
	NOT_A_COLUMN, NOT_A_COLUMN, NOT_A_COLUMN, 23, 22, 21, 20, 19, 18, 17, 16,
	0, 1, 2, 3, 4, 5, 6, 7,
	NOT_A_COLUMN, 8, 9, 10, 11, 12, 13, 14, 15,
	NOT_A_COLUMN, NOT_A_COLUMN, NOT_A_COLUMN,
};

static u8_t lcd_ctrl = LCD_CTRL_ALL_OFF;

/* The buzzer is driven by both the regular and the one-shot output */
static bool_t buzzer_en = 0;
static bool_t buzzer_shot_en = 0;


bool_t hw_init(void)
{
	/* Buttons are active LOW */
	cpu_set_input_pin(PIN_K00, PIN_STATE_HIGH);
	cpu_set_input_pin(PIN_K01, PIN_STATE_HIGH);
	cpu_set_input_pin(PIN_K02, PIN_STATE_HIGH);
	cpu_set_input_pin(PIN_K03, PIN_STATE_HIGH);

	return 0;
}

void hw_release(void)
{
}

void hw_set_lcd_pin(u8_t seg, u8_t com, u8_t val)
{
	if (seg >= sizeof(seg_pos)) {
		return;
	}

	if (seg_pos[seg] != NOT_A_COLUMN) {
		g_hal->set_lcd_matrix(seg_pos[seg], LCD_HEIGHT - 1 - com, val);
	} else if (com == 15) {
		switch (seg) {
			case 28: g_hal->set_lcd_icon(ICON_STATUS, val); break;
			case 37: g_hal->set_lcd_icon(ICON_FEED, val); break;
			case 38: g_hal->set_lcd_icon(ICON_TRAIN, val); break;
			case 39: g_hal->set_lcd_icon(ICON_BATTLE, val); break;
		}
	} else if (com == 0) {
		switch (seg) {
			case 11: g_hal->set_lcd_icon(ICON_FLUSH, val); break;
			case 10: g_hal->set_lcd_icon(ICON_LIGHT, val); break;
			case 9: g_hal->set_lcd_icon(ICON_MEDIC, val); break;
			case 0: g_hal->set_lcd_icon(ICON_CALL, val); break;
		}
	}
}

void hw_set_lcd_ctrl(u4_t val)
{
	lcd_ctrl = val;
}

u4_t hw_get_lcd_ctrl(void)
{
	return lcd_ctrl;
}

void hw_set_button(button_t btn, btn_state_t state)
{
	pin_state_t pin_state = (state == BTN_STATE_PRESSED) ? PIN_STATE_LOW : PIN_STATE_HIGH;

	switch (btn) {
		case BTN_LEFT:
			cpu_set_input_pin(PIN_K02, pin_state);
			break;

		case BTN_MIDDLE:
			cpu_set_input_pin(PIN_K01, pin_state);
			break;

		case BTN_RIGHT:
			cpu_set_input_pin(PIN_K00, pin_state);
			break;
	}
}

void hw_set_buzzer_freq(u4_t freq)
{
	/* in dHz */
	static const uint16_t snd_freq[] = {40960, 32768, 27307, 23406, 20480, 16384, 13653, 11703};

	if (freq > 7) {
		return;
	}
	g_hal->set_frequency(snd_freq[freq]);
}

void hw_enable_buzzer(bool_t en)
{
	buzzer_en = en;
	g_hal->play_frequency(buzzer_en || buzzer_shot_en);
}

void hw_enable_buzzer_shot(bool_t en)
{
	buzzer_shot_en = en;
	g_hal->play_frequency(buzzer_en || buzzer_shot_en);
}
