/* IBM PC ISA Ethernet wiring and offline loopback.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "main.h"
#include "ibmpc.h"
#include "ethernet.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <devices/ne2000.h>
#include <drivers/net.h>
#include <lib/log.h>

struct pc_ethernet_s {
	ne2000_t      *nic;
	net_drv_t     driver;
	e8259_t       *pic;
	unsigned      line;
	unsigned      len;
	unsigned char frame[1514 + 1]; /* Extra byte distinguishes oversized datagrams. */
};

static
void ethernet_irq (void *ext, unsigned char level)
{
	pc_ethernet_t *eth = ext;

	e8259_set_irq (eth->pic, eth->line, level);
}

/* Never re-enter the controller from its transmit callback. Keep one
 * private copy until the next machine poll. A full slot signals TX error. */
static
int ethernet_loopback (void *ext, const unsigned char *data, unsigned len)
{
	pc_ethernet_t *eth = ext;

	if (eth->len || len >= sizeof (eth->frame)) return (1);
	memcpy (eth->frame, data, len);
	eth->len = len;
	return (0);
}

void pc_ethernet_poll (pc_ethernet_t *eth)
{
	/* Limit host work to one datagram per poll even under continuous input. */
	if (eth->driver.recv) {
		eth->len = eth->driver.recv (eth->driver.ext, eth->frame, sizeof (eth->frame));
	}
	if (eth->len) {
		ne2000_receive (eth->nic, eth->frame, eth->len);
		eth->len = 0;
	}
}

void pc_ethernet_reset (pc_ethernet_t *eth)
{
	eth->len = 0;
	ne2000_reset (eth->nic);
}

void pc_ethernet_free (ibmpc_t *pc)
{
	pc_ethernet_t *eth = pc->ethernet;

	if (eth == NULL) return;
	mem_rmv_blk (pc->prt, ne2000_get_io (eth->nic));
	ne2000_del (eth->nic);
	if (eth->driver.close) eth->driver.close (eth->driver.ext);
	free (eth);
	pc->ethernet = NULL;
}

static
int ethernet_mac (const char *str, unsigned char mac[6])
{
	unsigned i, any = 0;

	if (str == NULL || strlen (str) != 17) return (1);
	for (i = 0; i < 6; i++, str += 3) {
		if (!isxdigit ((unsigned char) str[0]) || !isxdigit ((unsigned char) str[1])
			|| (i < 5 && str[2] != ':')) return (1);
		mac[i] = strtoul (str, NULL, 16);
		any |= mac[i];
	}
	return (!any || (mac[0] & 1));
}

static
int ethernet_irq_available (const ibmpc_t *pc, unsigned long irq)
{
	if (irq < 2 || irq > 15) return (0);
	if (pc->model & PCE_IBMPC_5170) {
		/* Cascade, real-time clock, coprocessor and native fixed disk. */
		if (irq == 2 || irq == 8 || irq == 13 || (irq == 14 && pc->wd1003)) return (0);
	}
	else if (irq >= 8) return (0);
	return ((pc->device_irqs & (1U << irq)) == 0);
}

int pc_ethernet_setup (ibmpc_t *pc)
{
	ini_sct_t *sct;
	ini_val_t *val;
	pc_ethernet_t *eth;
	mem_blk_t *io;
	const char *mac = "02:50:43:45:00:01";
	const char *device = "ne2000", *driver = "loopback";
	unsigned char addr[6];
	unsigned long base = 0x300, irq = 5, port;
	int (*open_driver) (net_drv_t *, const char *) = NULL;

	pc->ethernet = NULL;
	sct = ini_next_sct (pc->cfg, NULL, "ethernet");
	if (sct == NULL) return (0);
	if (ini_next_sct (pc->cfg, sct, "ethernet") != NULL) {
		pce_log (MSG_ERR, "*** only one ethernet section is supported\n");
		return (1);
	}
	val = ini_get_val (sct, "device", 0);
	if (val) device = ini_val_get_str (val);
	val = ini_get_val (sct, "driver", 0);
	if (val) driver = ini_val_get_str (val);
	if (!device || strcmp (device, "ne2000") || !driver) {
		pce_log (MSG_ERR, "*** expected ethernet device ne2000 and a driver string\n");
		return (1);
	}
	if (strncmp (driver, "udp:", 4) == 0) {
#ifdef PCE_ENABLE_NET_UDP
		open_driver = net_udp_open;
#else
		pce_log (MSG_ERR, "*** Ethernet UDP unavailable in this build (requires --enable-net-udp)\n");
		return (1);
#endif
	}
	else if (strncmp (driver, "tap:", 4) == 0) {
#ifdef PCE_ENABLE_TUN
		open_driver = net_tap_open;
#else
		pce_log (MSG_ERR, "*** Ethernet TAP unavailable in this build (requires Linux TUN/TAP and --enable-tun)\n");
		return (1);
#endif
	}
	else if (strncmp (driver, "vmnet:", 6) == 0) {
#ifdef PCE_ENABLE_VMNET
		if (ini_get_val (sct, "mac", 0)) {
			pce_log (MSG_ERR, "*** omit ethernet mac for vmnet (assigned by macOS)\n");
			return (1);
		}
		open_driver = net_vmnet_open;
#else
		pce_log (MSG_ERR, "*** Ethernet vmnet unavailable in this build (requires macOS and --enable-vmnet)\n");
		return (1);
#endif
	}
	else if (strcmp (driver, "loopback")) {
		pce_log (MSG_ERR, "*** expected ethernet driver loopback, udp:local=N:remote=M, tap:if=NAME or vmnet:mode=host|shared\n");
		return (1);
	}
	val = ini_get_val (sct, "mac", 0);
	if (val) mac = ini_val_get_str (val);
	if (ethernet_mac (mac, addr)) {
		pce_log (MSG_ERR, "*** ethernet mac must be a nonzero unicast address like 02:50:43:45:00:01\n");
		return (1);
	}
	val = ini_get_val (sct, "address", 0);
	if ((val && ini_val_get_uint32 (val, &base)) || base < 0x200 || base > 0x3e0 || (base & 31)) {
		pce_log (MSG_ERR, "*** NE2000 requires a 32-port aligned address from 0x200 to 0x3e0\n");
		return (1);
	}
	for (port = base; port < base + 32; port++) {
		/* EEMS decodes these ports outside the port map. */
		if (mem_get_blk (pc->prt, port) || (pc->eems && (port == 0x218 || port == 0x219))) {
			pce_log (MSG_ERR, "*** NE2000 I/O port 0x%03lx is already in use\n", port);
			return (1);
		}
	}
	val = ini_get_val (sct, "irq", 0);
	if (val && ini_val_get_uint32 (val, &irq)) {
		pce_log (MSG_ERR, "*** NE2000 irq must be an integer\n");
		return (1);
	}
	if (!ethernet_irq_available (pc, irq)) {
		pce_log (MSG_ERR, "*** NE2000 IRQ %lu unavailable or already in use\n", irq);
		return (1);
	}

	eth = calloc (1, sizeof (*eth));
	if (eth == NULL) return (1);
	if (open_driver == NULL) {
		eth->driver.ext = eth;
		eth->driver.send = ethernet_loopback;
	}
	else if (open_driver (&eth->driver, driver)) {
		free (eth);
		return (1);
	}
	/* The station PROM must contain the address assigned by the transport. */
	if (eth->driver.mac) {
		mac = eth->driver.mac;
		if (ethernet_mac (mac, addr)) {
			pce_log (MSG_ERR, "*** Ethernet driver returned an invalid MAC address\n");
			goto fail;
		}
	}
	eth->nic = ne2000_new (base, addr);
	if (eth->nic == NULL) goto fail;
	pc->ethernet = eth;
	io = ne2000_get_io (eth->nic);
	mem_add_blk (pc->prt, io, 0);
	if (mem_get_blk (pc->prt, base) != io) {
		pce_log (MSG_ERR, "*** failed to map NE2000 I/O ports\n");
		pc_ethernet_free (pc);
		return (1);
	}
	eth->pic = (irq < 8) ? &pc->pic : &pc->pic2;
	eth->line = irq & 7;
	ne2000_set_irq_fct (eth->nic, eth, ethernet_irq);
	ne2000_set_send_fct (eth->nic, eth->driver.ext, eth->driver.send);
	pce_log_tag (MSG_INF, "NE2000:", "addr=0x%03lx irq=%lu mac=%s driver=%s\n",
		base, irq, mac, driver);
	return (0);

fail:
	if (eth->driver.close) eth->driver.close (eth->driver.ext);
	free (eth);
	return (1);
}
