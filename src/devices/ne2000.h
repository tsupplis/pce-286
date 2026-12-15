/* NE2000 ISA Ethernet adapter.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef PCE_DEVICES_NE2000_H
#define PCE_DEVICES_NE2000_H 1

#include <devices/memory.h>

typedef struct ne2000_s ne2000_t;

ne2000_t *ne2000_new (unsigned long base, const unsigned char mac[6]);
void ne2000_del (ne2000_t *nic);
void ne2000_reset (ne2000_t *nic);

/* The adapter owns this 32-port block. Unmap it before deleting the adapter. */
mem_blk_t *ne2000_get_io (ne2000_t *nic);

/* The IRQ sink receives the current level on attachment, then changes only. */
void ne2000_set_irq_fct (ne2000_t *nic, void *ext,
	void (*fct) (void *, unsigned char));

/* Frames include the Ethernet header, exclude preamble and FCS. Calls are
 * synchronous on the emulator thread. Buffers are borrowed for one call.
 * The sender must return promptly (0 on success), without reentering the
 * transmitting adapter. A NULL sender disconnects the link. */
void ne2000_set_send_fct (ne2000_t *nic, void *ext,
	int (*fct) (void *, const unsigned char *, unsigned));

/* Returns 1 if the receiver queued the frame, 0 if rejected or dropped. */
int ne2000_receive (ne2000_t *nic, const unsigned char *frame, unsigned len);

#endif
