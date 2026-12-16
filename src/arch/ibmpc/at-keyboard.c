/* IBM AT and enhanced keyboard command protocol and scan generation.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "main.h"
#include "at-keyboard.h"

#include <string.h>

static
void at_keyboard_defaults (at_keyboard_t *kbd)
{
	kbd->scan_set = 2;
	kbd->repeat_key = PCE_KEY_NONE;
	kbd->repeat_ticks = 0;
	memset (kbd->down, 0, sizeof (kbd->down));
	kbd->leds = 0;
	kbd->typematic = 0x2b;
}

void at_keyboard_init (at_keyboard_t *kbd)
{
	memset (kbd, 0, sizeof (*kbd));
	at_keyboard_defaults (kbd);
	kbd->scanning = 1;
}

static
void at_keyboard_reply (at_keyboard_t *kbd, unsigned char val)
{
	kbd->reply[(kbd->head + kbd->count) % AT_KEYBOARD_REPLIES] = val;
	kbd->count += 1;
}

void at_keyboard_sent (at_keyboard_t *kbd, unsigned char val)
{
	if (val != 0xfe) {
		kbd->last = val;
		kbd->last_valid = 1;
	}
}

int at_keyboard_read (at_keyboard_t *kbd, unsigned char *val)
{
	if (kbd->count == 0) {
		return (1);
	}
	*val = kbd->reply[kbd->head];
	kbd->head = (kbd->head + 1) % AT_KEYBOARD_REPLIES;
	kbd->count -= 1;
	at_keyboard_sent (kbd, *val);
	return (0);
}

int at_keyboard_write (at_keyboard_t *kbd, unsigned char val)
{
	int clear;
	unsigned needed = 1;

	clear = (val == 0xff) || ((val >= 0xf4) && (val <= 0xf6));

	if (kbd->enhanced && val == 0xf2) needed = 3;
	if (kbd->command == 0xf0 && val == 0) needed = 2;
	if (!clear && (kbd->count + needed > AT_KEYBOARD_REPLIES)) {
		return (-1);
	}
	if (clear) {
		kbd->repeat_key = PCE_KEY_NONE;
		memset (kbd->down, 0, sizeof (kbd->down));
		kbd->head = 0;
		kbd->count = 0;
	}

	if (kbd->command && (val < 0xed)) {
		if (kbd->command == 0xf0) {
			if (val > 2) {
				at_keyboard_reply (kbd, 0xfe);
				return (0);
			}
			at_keyboard_reply (kbd, 0xfa);
			if (val) kbd->scan_set = val;
			else at_keyboard_reply (kbd, kbd->scan_set);
			kbd->command = 0;
			kbd->scanning = kbd->resume_scanning;
			return (0);
		}
		if (((kbd->command == 0xed) && (val > 7)) ||
			((kbd->command == 0xf3) && (val & 0x80)))
		{
			at_keyboard_reply (kbd, 0xfe);
			return (0);
		}
		if (kbd->command == 0xed) {
			kbd->leds = val;
		}
		else {
			kbd->typematic = val;
		}
		kbd->command = 0;
		kbd->scanning = kbd->resume_scanning;
		at_keyboard_reply (kbd, 0xfa);
		return (0);
	}

	/* A new command cancels a parameter transaction. Scanning stays stopped
	 * until enabled explicitly, as specified for the original AT keyboard. */
	kbd->command = 0;
	switch (val) {
	case 0xff:
		at_keyboard_defaults (kbd);
		kbd->scanning = 1;
		at_keyboard_reply (kbd, 0xfa);
		at_keyboard_reply (kbd, 0xaa);
		break;
	case 0xfe:
		at_keyboard_reply (kbd, kbd->last_valid ? kbd->last : 0xfe);
		break;
	case 0xf6:
		at_keyboard_defaults (kbd);
		at_keyboard_reply (kbd, 0xfa);
		break;
	case 0xf5:
		at_keyboard_defaults (kbd);
		kbd->scanning = 0;
		at_keyboard_reply (kbd, 0xfa);
		break;
	case 0xf4:
		kbd->scanning = 1;
		at_keyboard_reply (kbd, 0xfa);
		break;
	case 0xf2:
		at_keyboard_reply (kbd, 0xfa);
		if (kbd->enhanced) {
			at_keyboard_reply (kbd, 0xab);
			at_keyboard_reply (kbd, 0x83);
		}
		break;
	case 0xf0:
		if (!kbd->enhanced) {
			at_keyboard_reply (kbd, 0xfa);
			break;
		}
		/* fall through */
	case 0xf3:
	case 0xed:
		kbd->command = val;
		kbd->resume_scanning = kbd->scanning;
		kbd->scanning = 0;
		at_keyboard_reply (kbd, 0xfa);
		break;
	case 0xee:
		at_keyboard_reply (kbd, 0xee);
		break;
	default:
		/* Preserve the original 84-key keyboard's acknowledged NOPs. */
		at_keyboard_reply (kbd, (val >= 0xef) ? 0xfa : 0xfe);
		break;
	}
	return (clear ? AT_KEYBOARD_CLEAR_SCAN : 0);
}

/* Each scan set has its own make byte. The enhanced navigation pad and
 * right-hand modifiers use E0 so they stay distinct from the keypad. */
static const struct {
	unsigned char set2, set1, extended;
} scans[PCE_KEY_RIGHT + 1] = {
	[PCE_KEY_ESC]          = { 0x76, 0x01, 0 },
	[PCE_KEY_1]            = { 0x16, 0x02, 0 },
	[PCE_KEY_2]            = { 0x1e, 0x03, 0 },
	[PCE_KEY_3]            = { 0x26, 0x04, 0 },
	[PCE_KEY_4]            = { 0x25, 0x05, 0 },
	[PCE_KEY_5]            = { 0x2e, 0x06, 0 },
	[PCE_KEY_6]            = { 0x36, 0x07, 0 },
	[PCE_KEY_7]            = { 0x3d, 0x08, 0 },
	[PCE_KEY_8]            = { 0x3e, 0x09, 0 },
	[PCE_KEY_9]            = { 0x46, 0x0a, 0 },
	[PCE_KEY_0]            = { 0x45, 0x0b, 0 },
	[PCE_KEY_MINUS]        = { 0x4e, 0x0c, 0 },
	[PCE_KEY_EQUAL]        = { 0x55, 0x0d, 0 },
	[PCE_KEY_BACKSPACE]    = { 0x66, 0x0e, 0 },
	[PCE_KEY_TAB]          = { 0x0d, 0x0f, 0 },
	[PCE_KEY_Q]            = { 0x15, 0x10, 0 },
	[PCE_KEY_W]            = { 0x1d, 0x11, 0 },
	[PCE_KEY_E]            = { 0x24, 0x12, 0 },
	[PCE_KEY_R]            = { 0x2d, 0x13, 0 },
	[PCE_KEY_T]            = { 0x2c, 0x14, 0 },
	[PCE_KEY_Y]            = { 0x35, 0x15, 0 },
	[PCE_KEY_U]            = { 0x3c, 0x16, 0 },
	[PCE_KEY_I]            = { 0x43, 0x17, 0 },
	[PCE_KEY_O]            = { 0x44, 0x18, 0 },
	[PCE_KEY_P]            = { 0x4d, 0x19, 0 },
	[PCE_KEY_LBRACKET]     = { 0x54, 0x1a, 0 },
	[PCE_KEY_RBRACKET]     = { 0x5b, 0x1b, 0 },
	[PCE_KEY_RETURN]       = { 0x5a, 0x1c, 0 },
	[PCE_KEY_LCTRL]        = { 0x14, 0x1d, 0 },
	[PCE_KEY_A]            = { 0x1c, 0x1e, 0 },
	[PCE_KEY_S]            = { 0x1b, 0x1f, 0 },
	[PCE_KEY_D]            = { 0x23, 0x20, 0 },
	[PCE_KEY_F]            = { 0x2b, 0x21, 0 },
	[PCE_KEY_G]            = { 0x34, 0x22, 0 },
	[PCE_KEY_H]            = { 0x33, 0x23, 0 },
	[PCE_KEY_J]            = { 0x3b, 0x24, 0 },
	[PCE_KEY_K]            = { 0x42, 0x25, 0 },
	[PCE_KEY_L]            = { 0x4b, 0x26, 0 },
	[PCE_KEY_SEMICOLON]    = { 0x4c, 0x27, 0 },
	[PCE_KEY_QUOTE]        = { 0x52, 0x28, 0 },
	[PCE_KEY_BACKQUOTE]    = { 0x0e, 0x29, 0 },
	[PCE_KEY_LSHIFT]       = { 0x12, 0x2a, 0 },
	[PCE_KEY_BACKSLASH]    = { 0x5d, 0x2b, 0 },
	[PCE_KEY_Z]            = { 0x1a, 0x2c, 0 },
	[PCE_KEY_X]            = { 0x22, 0x2d, 0 },
	[PCE_KEY_C]            = { 0x21, 0x2e, 0 },
	[PCE_KEY_V]            = { 0x2a, 0x2f, 0 },
	[PCE_KEY_B]            = { 0x32, 0x30, 0 },
	[PCE_KEY_N]            = { 0x31, 0x31, 0 },
	[PCE_KEY_M]            = { 0x3a, 0x32, 0 },
	[PCE_KEY_COMMA]        = { 0x41, 0x33, 0 },
	[PCE_KEY_PERIOD]       = { 0x49, 0x34, 0 },
	[PCE_KEY_SLASH]        = { 0x4a, 0x35, 0 },
	[PCE_KEY_RSHIFT]       = { 0x59, 0x36, 0 },
	[PCE_KEY_KP_STAR]      = { 0x7c, 0x37, 0 },
	[PCE_KEY_LALT]         = { 0x11, 0x38, 0 },
	[PCE_KEY_SPACE]        = { 0x29, 0x39, 0 },
	[PCE_KEY_CAPSLOCK]     = { 0x58, 0x3a, 0 },
	[PCE_KEY_F1]           = { 0x05, 0x3b, 0 },
	[PCE_KEY_F2]           = { 0x06, 0x3c, 0 },
	[PCE_KEY_F3]           = { 0x04, 0x3d, 0 },
	[PCE_KEY_F4]           = { 0x0c, 0x3e, 0 },
	[PCE_KEY_F5]           = { 0x03, 0x3f, 0 },
	[PCE_KEY_F6]           = { 0x0b, 0x40, 0 },
	[PCE_KEY_F7]           = { 0x83, 0x41, 0 },
	[PCE_KEY_F8]           = { 0x0a, 0x42, 0 },
	[PCE_KEY_F9]           = { 0x01, 0x43, 0 },
	[PCE_KEY_F10]          = { 0x09, 0x44, 0 },
	[PCE_KEY_NUMLOCK]      = { 0x77, 0x45, 0 },
	[PCE_KEY_SCRLK]        = { 0x7e, 0x46, 0 },
	[PCE_KEY_KP_7]         = { 0x6c, 0x47, 0 },
	[PCE_KEY_KP_8]         = { 0x75, 0x48, 0 },
	[PCE_KEY_KP_9]         = { 0x7d, 0x49, 0 },
	[PCE_KEY_KP_MINUS]     = { 0x7b, 0x4a, 0 },
	[PCE_KEY_KP_4]         = { 0x6b, 0x4b, 0 },
	[PCE_KEY_KP_5]         = { 0x73, 0x4c, 0 },
	[PCE_KEY_KP_6]         = { 0x74, 0x4d, 0 },
	[PCE_KEY_KP_PLUS]      = { 0x79, 0x4e, 0 },
	[PCE_KEY_KP_1]         = { 0x69, 0x4f, 0 },
	[PCE_KEY_KP_2]         = { 0x72, 0x50, 0 },
	[PCE_KEY_KP_3]         = { 0x7a, 0x51, 0 },
	[PCE_KEY_KP_0]         = { 0x70, 0x52, 0 },
	[PCE_KEY_KP_PERIOD]    = { 0x71, 0x53, 0 },
	[PCE_KEY_LESS]         = { 0x61, 0x56, 0 },
	[PCE_KEY_F11]          = { 0x78, 0x57, 0 },
	[PCE_KEY_F12]          = { 0x07, 0x58, 0 },
	[PCE_KEY_KP_ENTER]     = { 0x5a, 0x1c, 1 },
	[PCE_KEY_RCTRL]        = { 0x14, 0x1d, 1 },
	[PCE_KEY_KP_SLASH]     = { 0x4a, 0x35, 1 },
	[PCE_KEY_RALT]         = { 0x11, 0x38, 1 },
	[PCE_KEY_HOME]         = { 0x6c, 0x47, 1 },
	[PCE_KEY_UP]           = { 0x75, 0x48, 1 },
	[PCE_KEY_PAGEUP]       = { 0x7d, 0x49, 1 },
	[PCE_KEY_LEFT]         = { 0x6b, 0x4b, 1 },
	[PCE_KEY_RIGHT]        = { 0x74, 0x4d, 1 },
	[PCE_KEY_END]          = { 0x69, 0x4f, 1 },
	[PCE_KEY_DOWN]         = { 0x72, 0x50, 1 },
	[PCE_KEY_PAGEDN]       = { 0x7a, 0x51, 1 },
	[PCE_KEY_INS]          = { 0x70, 0x52, 1 },
	[PCE_KEY_DEL]          = { 0x71, 0x53, 1 },
};

unsigned char at_keyboard_translate (unsigned char code)
{
	unsigned i;

	/* ACK, BAT, prefix bytes and other keyboard replies pass unchanged. */
	if (code > 0x83) return code;
	/* Set 2 query result. Unlike 01 (F9), 02 has no host key entry. */
	if (code == 2) return 0x41;
	for (i = 1; i <= PCE_KEY_RIGHT; i++) {
		if (scans[i].set2 == code && code) return scans[i].set1;
	}
	return code;
}

static
unsigned at_keyboard_scan (at_keyboard_t *kbd, unsigned key, int up, unsigned char *buf)
{
	unsigned n = 0;
	int set2 = kbd->scan_set == 2;

	if (key == PCE_KEY_PAUSE) {
		static const unsigned char pause2[] = { 0xe1, 0x14, 0x77, 0xe1, 0xf0, 0x14, 0xf0, 0x77 };
		static const unsigned char pause1[] = { 0xe1, 0x1d, 0x45, 0xe1, 0x9d, 0xc5 };

		if (up) return 0;
		n = set2 ? sizeof (pause2) : sizeof (pause1);
		memcpy (buf, set2 ? pause2 : pause1, n);
		return n;
	}
	if (key == PCE_KEY_PRTSCN) {
		static const unsigned char print2[2][6] = {
			{ 0xe0, 0x12, 0xe0, 0x7c }, { 0xe0, 0xf0, 0x7c, 0xe0, 0xf0, 0x12 }
		};
		static const unsigned char print1[2][4] = {
			{ 0xe0, 0x2a, 0xe0, 0x37 }, { 0xe0, 0xb7, 0xe0, 0xaa }
		};

		n = (set2 && up) ? 6 : 4;
		memcpy (buf, set2 ? print2[up] : print1[up], n);
		return n;
	}
	if (!scans[key].set2) return 0;
	if (scans[key].extended) buf[n++] = 0xe0;
	if (set2 && up) buf[n++] = 0xf0;
	buf[n++] = set2 ? scans[key].set2 : (scans[key].set1 | (up ? 0x80 : 0));
	return n;
}

unsigned at_keyboard_event (at_keyboard_t *kbd, unsigned event, unsigned key, unsigned char *buf)
{
	unsigned n;

	if (key > PCE_KEY_RIGHT) return 0;
	if (event == PCE_KEY_EVENT_UP) {
		if (!kbd->down[key]) return 0;
		kbd->down[key] = 0;
		if (kbd->repeat_key == key) kbd->repeat_key = PCE_KEY_NONE;
		return at_keyboard_scan (kbd, key, 1, buf);
	}
	if (!kbd->scanning || event != PCE_KEY_EVENT_DOWN || kbd->down[key]) return 0;
	n = at_keyboard_scan (kbd, key, 0, buf);
	if (!n) return 0;
	kbd->down[key] = 1;
	switch (key) {
	case PCE_KEY_LCTRL: case PCE_KEY_RCTRL: case PCE_KEY_LALT: case PCE_KEY_RALT:
	case PCE_KEY_LSHIFT: case PCE_KEY_RSHIFT: case PCE_KEY_PAUSE: case PCE_KEY_PRTSCN:
	case PCE_KEY_NUMLOCK: case PCE_KEY_CAPSLOCK: case PCE_KEY_SCRLK:
		break;
	default:
		kbd->repeat_key = key;
		kbd->repeat_ticks = (1 + ((kbd->typematic >> 5) & 3)) * PCE_IBMPC_CLK2 / 4;
		break;
	}
	return n;
}

unsigned at_keyboard_clock (at_keyboard_t *kbd, unsigned long ticks, unsigned char *buf)
{
	unsigned period;

	if (!kbd->repeat_key || !kbd->scanning) return 0;
	if (kbd->repeat_ticks > ticks) {
		kbd->repeat_ticks -= ticks;
		return 0;
	}
	/* F3 rate = 240 / ((8 + A) * 2^B) characters per second. */
	period = (8 + (kbd->typematic & 7)) << ((kbd->typematic >> 3) & 3);
	kbd->repeat_ticks = PCE_IBMPC_CLK2 * period / 240;
	return at_keyboard_scan (kbd, kbd->repeat_key, 0, buf);
}
