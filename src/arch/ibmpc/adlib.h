/* AdLib ISA card. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCE_IBMPC_ADLIB_H
#define PCE_IBMPC_ADLIB_H 1

#include <stdint.h>

typedef struct pc_adlib pc_adlib_t;

/* The caller owns the signed mono PCM sink. Input clocks are PIT ticks. */
#define PC_ADLIB_RATE 49716
typedef void (*pc_adlib_output_t) (void *, const uint16_t *, unsigned);
pc_adlib_t *pc_adlib_new (void *ext, pc_adlib_output_t output);
void pc_adlib_del (pc_adlib_t *card);
void pc_adlib_reset (pc_adlib_t *card);
void pc_adlib_clock (pc_adlib_t *card, unsigned long ticks);
unsigned char pc_adlib_read (pc_adlib_t *card, unsigned long addr);
void pc_adlib_write (pc_adlib_t *card, unsigned long addr, unsigned char val);

#endif
