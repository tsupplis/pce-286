/* IBM AT and enhanced keyboard protocol; no motherboard dependencies. */
#ifndef PCE_IBMPC_AT_KEYBOARD_H
#define PCE_IBMPC_AT_KEYBOARD_H 1

#include <drivers/video/keys.h>

#define AT_KEYBOARD_SEQUENCE 8
#define AT_KEYBOARD_REPLIES 16
#define AT_KEYBOARD_CLEAR_SCAN 1

typedef struct {
	unsigned char enhanced;
	unsigned char scan_set;
	unsigned char down[PCE_KEY_RIGHT + 1];
	unsigned repeat_key;
	unsigned long repeat_ticks;
	unsigned char command;
	unsigned char scanning;
	unsigned char resume_scanning;
	unsigned char leds;
	unsigned char typematic;
	unsigned char last;
	unsigned char last_valid;
	unsigned head;
	unsigned count;
	unsigned char reply[AT_KEYBOARD_REPLIES];
} at_keyboard_t;

void at_keyboard_init (at_keyboard_t *kbd);
/* Returns -1 when replies are full, otherwise flags for the scan producer. */
int at_keyboard_write (at_keyboard_t *kbd, unsigned char val);
/* Transfer a reply to the controller; returns nonzero when no reply is ready. */
int at_keyboard_read (at_keyboard_t *kbd, unsigned char *val);
/* Record a scan byte transmitted by the separate scan producer for resend. */
void at_keyboard_sent (at_keyboard_t *kbd, unsigned char val);

/* Encoded bytes on the keyboard side of the controller. */
unsigned at_keyboard_event (at_keyboard_t *kbd, unsigned event, unsigned key, unsigned char *buf);
unsigned at_keyboard_clock (at_keyboard_t *kbd, unsigned long ticks, unsigned char *buf);
unsigned char at_keyboard_translate (unsigned char code);

#endif
