/* Optional ISA Ethernet wiring. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCE_IBMPC_ETHERNET_H
#define PCE_IBMPC_ETHERNET_H 1

struct ibmpc_t;
typedef struct pc_ethernet_s pc_ethernet_t;

/* Called after other ISA devices have claimed their ports and IRQs. */
int pc_ethernet_setup (struct ibmpc_t *pc);
void pc_ethernet_free (struct ibmpc_t *pc);
void pc_ethernet_reset (pc_ethernet_t *eth);
void pc_ethernet_poll (pc_ethernet_t *eth);

#endif
