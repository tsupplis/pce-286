/* Exercise the NE2000 exclusively through its ISA ports and frame interface.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include <devices/ne2000.h>

#define CHECK(expr) do { \
	if (!(expr)) { \
		fprintf (stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
		return (1); \
	} \
} while (0)

enum {
	CR = 0, PSTART = 1, PSTOP = 2, BNRY = 3, TPSR = 4, TBCR0 = 5,
	TBCR1 = 6, ISR = 7, RSAR0 = 8, RSAR1 = 9, RBCR0 = 10, RBCR1 = 11,
	RCR = 12, TCR = 13, DCR = 14, IMR = 15, DATA = 16, RESET = 31
};

typedef struct {
	ne2000_t *nic;
	memory_t *bus;
	unsigned long base;
	unsigned irq, edges;
} card_t;

static const unsigned char mac[6] = { 2, 0x50, 0x43, 0x45, 0, 1 };
static const unsigned char peer[6] = { 2, 0x50, 0x43, 0x45, 0, 2 };

static void irq (void *ext, unsigned char level)
{
	card_t *c = ext;

	c->irq = level;
	c->edges++;
}

static void outb (card_t *c, unsigned port, unsigned char val)
{
	mem_set_uint8 (c->bus, c->base + port, val);
}

static unsigned char inb (card_t *c, unsigned port)
{
	return (mem_get_uint8 (c->bus, c->base + port));
}

static void dma (card_t *c, unsigned addr, unsigned count, int write)
{
	outb (c, CR, 0x22);
	outb (c, ISR, 0x40);
	outb (c, RSAR0, addr);
	outb (c, RSAR1, addr >> 8);
	outb (c, RBCR0, count);
	outb (c, RBCR1, count >> 8);
	outb (c, CR, write ? 0x12 : 0x0a);
}

static void setup (card_t *c, const unsigned char *addr)
{
	unsigned i;

	ne2000_reset (c->nic);
	outb (c, DCR, 0x48);
	outb (c, PSTART, 0x46);
	outb (c, PSTOP, 0x80);
	outb (c, BNRY, 0x46);
	outb (c, CR, 0x61);
	for (i = 0; i < 6; i++) outb (c, 1 + i, addr[i]);
	outb (c, 7, 0x47);
	outb (c, CR, 0x22);
}

static void packet (unsigned char *buf, unsigned len)
{
	unsigned i;

	memcpy (buf, mac, 6);
	for (i = 6; i < len; i++) buf[i] = i;
}

static int probe (card_t *c, card_t *next)
{
	unsigned i;

	CHECK (inb (c, CR) == 0x21 && inb (c, ISR) == 0x80);
	CHECK (mem_get_blk (c->bus, c->base - 1) == NULL);
	CHECK (mem_get_blk (c->bus, c->base + 31) == ne2000_get_io (c->nic));
	CHECK (mem_get_blk (c->bus, c->base + 32) == ne2000_get_io (next->nic));
	CHECK (mem_get_blk (c->bus, next->base + 32) == NULL);
	outb (c, IMR, 0xff);
	CHECK (c->irq == 0);
	outb (c, DCR, 0x48);
	dma (c, 0, 32, 0);
	for (i = 0; i < 32; i++) {
		unsigned char b = inb (c, DATA);
		if (i < 12) CHECK (b == mac[i / 2]);
		if (i >= 28) CHECK (b == 0x57);
	}
	CHECK (inb (c, ISR) == 0x40 && c->irq);
	outb (c, RESET, inb (c, RESET));
	CHECK (inb (c, ISR) == 0x80 && !c->irq);
	dma (c, 0, 1, 1);
	outb (c, DATA, 0xaa);
	dma (c, 0, 1, 0);
	CHECK (inb (c, DATA) == mac[0]);
	/* Crynwr NE2000.COM 11.4.3 reads only the low byte of each word. */
	outb (c, DCR, 0x49);
	dma (c, 0, 32, 0);
	for (i = 0; i < 16; i++) {
		unsigned char b = inb (c, DATA);
		if (i < 6) CHECK (b == mac[i]);
		if (i >= 14) CHECK (b == 0x57);
	}
	CHECK (inb (c, 8) == 32 && inb (c, ISR) == 0x40);
	setup (c, peer);
	outb (c, CR, 0x62);
	CHECK (inb (c, 6) == peer[5] && inb (c, 7) == 0x47);
	outb (c, CR, 0xa2);
	CHECK (inb (c, 1) == 0x46 && inb (c, 2) == 0x80 && inb (c, 14) == 0x48);
	dma (c, 10, 1, 0);
	CHECK (inb (c, DATA) == mac[5]);
	return (0);
}

static int port_reset (card_t *c)
{
	unsigned char buf[60];
	unsigned i;

	/* ELKS programs the station address during probe, then resets the
	 * adapter and starts the receive ring without rewriting PAR. */
	setup (c, peer);
	outb (c, RESET, inb (c, RESET));
	CHECK (inb (c, CR) == 0x21 && inb (c, ISR) == 0x80 && !c->irq);
	outb (c, DCR, 0x49);
	outb (c, RCR, 4);
	outb (c, PSTART, 0x46);
	outb (c, PSTOP, 0x80);
	outb (c, BNRY, 0x46);
	outb (c, CR, 0x61);
	for (i = 0; i < 6; i++) CHECK (inb (c, 1 + i) == peer[i]);
	outb (c, 7, 0x47);
	outb (c, CR, 0x22);
	outb (c, IMR, 1);
	packet (buf, sizeof (buf));
	CHECK (!ne2000_receive (c->nic, buf, sizeof (buf)) && !c->irq);
	memcpy (buf, peer, 6);
	CHECK (ne2000_receive (c->nic, buf, sizeof (buf)) && c->irq);
	return (0);
}

static int transfers (card_t *c)
{
	unsigned long port = c->base + DATA;
	unsigned edges;

	setup (c, mac);
	dma (c, 0x4003, 1, 1);
	outb (c, DATA, 0xab);
	outb (c, DCR, 0x49);
	dma (c, 0x4000, 3, 1);
	mem_set_uint16_le (c->bus, port, 0x1234);
	CHECK (inb (c, ISR) == 0 && inb (c, 8) == 2);
	mem_set_uint16_le (c->bus, port, 0x7856);
	CHECK (inb (c, ISR) == 0x40 && !c->irq && inb (c, 8) == 3);
	edges = c->edges;
	outb (c, IMR, 0x40);
	outb (c, IMR, 0x40);
	CHECK (c->irq && c->edges == edges + 1);
	outb (c, ISR, 0x02);
	CHECK (c->irq);
	outb (c, ISR, 0x40);
	CHECK (!c->irq);
	dma (c, 0x4000, 4, 0);
	CHECK (mem_get_uint16_le (c->bus, port) == 0x1234);
	CHECK (mem_get_uint16_le (c->bus, port) == 0xab56 && c->irq);
	CHECK (mem_get_uint16_le (c->bus, port) == 0xffff && inb (c, 8) == 4);
	dma (c, 0, 0, 0);
	CHECK (c->irq && inb (c, ISR) == 0x40);
	dma (c, 0x4000, 4, 1);
	outb (c, CR, 0x22);
	outb (c, DATA, 0x80);
	CHECK (!c->irq && inb (c, 8) == 0);
	dma (c, 0x4000, 1, 0);
	CHECK (inb (c, DATA) == 0x34);
	dma (c, 0xffff, 2, 0);
	CHECK (mem_get_uint16_le (c->bus, port) == 0x02ff);
	return (0);
}

static int filters (card_t *c)
{
	unsigned char buf[60];
	const unsigned char group[6] = { 1, 0, 0x5e, 0, 0, 1 };

	setup (c, peer);
	packet (buf, sizeof (buf));
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, RCR, 0x10);
	CHECK (ne2000_receive (c->nic, buf, 60));
	memset (buf, 0xff, 6);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, RCR, 0);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, RCR, 4);
	CHECK (ne2000_receive (c->nic, buf, 60) && inb (c, 12) == 0x21);
	memcpy (buf, group, 6);
	outb (c, RCR, 8);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, CR, 0x62);
	outb (c, 11, 0x80); /* 01:00:5e:00:00:01 hashes to bit 31. */
	outb (c, CR, 0x22);
	CHECK (ne2000_receive (c->nic, buf, 60));
	buf[5] = 2;
	CHECK (!ne2000_receive (c->nic, buf, 60));
	memcpy (buf, peer, 6);
	CHECK (!ne2000_receive (c->nic, buf, 42));
	outb (c, RCR, 2);
	CHECK (ne2000_receive (c->nic, buf, 42));
	outb (c, RCR, 0x20);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, CR, 0x62);
	CHECK (inb (c, 7) == 0x4b);
	return (0);
}

static int monitor (card_t *c)
{
	unsigned char buf[60];
	unsigned i;

	setup (c, mac);
	packet (buf, sizeof (buf));
	outb (c, RCR, 0x20);
	outb (c, IMR, 0x20);
	for (i = 0; i < 128; i++) CHECK (!ne2000_receive (c->nic, buf, 60));
	buf[5]++;
	CHECK (!ne2000_receive (c->nic, buf, 60));
	CHECK (c->irq && inb (c, ISR) == 0x20);
	CHECK (inb (c, 15) == 128 && inb (c, 15) == 0);
	outb (c, ISR, 0x20);
	CHECK (!c->irq);
	outb (c, CR, 0x62);
	CHECK (inb (c, 7) == 0x47);
	return (0);
}

static int ring (card_t *c)
{
	unsigned char buf[300];
	unsigned i;

	setup (c, mac);
	packet (buf, sizeof (buf));
	outb (c, CR, 0x62);
	outb (c, 7, 0x7f);
	outb (c, CR, 0x22);
	outb (c, BNRY, 0x7e);
	outb (c, IMR, 0x41);
	CHECK (ne2000_receive (c->nic, buf, 300) && c->irq);
	dma (c, 0x7f00, 308, 0);
	CHECK (inb (c, DATA) == 1 && inb (c, DATA) == 0x47);
	CHECK (inb (c, DATA) == 0x30 && inb (c, DATA) == 1);
	for (i = 0; i < 300; i++) CHECK (inb (c, DATA) == buf[i]);
	/* Independent Ethernet CRC-32 of the 300-byte fixture. */
	CHECK (inb (c, DATA) == 0x4a && inb (c, DATA) == 0x72);
	CHECK (inb (c, DATA) == 0x60 && inb (c, DATA) == 0xfc);
	CHECK (inb (c, 8) == 0x34 && inb (c, 9) == 0x46);
	CHECK (inb (c, ISR) == 0x41);
	outb (c, ISR, 1);
	CHECK (c->irq);
	outb (c, ISR, 0x40);
	CHECK (!c->irq);
	outb (c, CR, 0x62);
	CHECK (inb (c, 7) == 0x47);
	return (0);
}

static int overflow (card_t *c)
{
	unsigned char buf[300];

	setup (c, mac);
	packet (buf, sizeof (buf));
	outb (c, PSTOP, 0x4a);
	outb (c, IMR, 0x10);
	CHECK (ne2000_receive (c->nic, buf, 300));
	buf[6] = 0xaa;
	CHECK (!ne2000_receive (c->nic, buf, 300));
	CHECK ((inb (c, ISR) & 0x10) && c->irq);
	CHECK (inb (c, 15) == 1 && inb (c, 15) == 0);
	outb (c, CR, 0x62);
	CHECK (inb (c, 7) == 0x49);
	outb (c, CR, 0x21);
	outb (c, RBCR0, 0);
	outb (c, RBCR1, 0);
	outb (c, TCR, 2);
	dma (c, 0x470a, 1, 0);
	CHECK (inb (c, DATA) == 6);
	outb (c, BNRY, 0x48);
	outb (c, ISR, 0x10);
	outb (c, TCR, 0);
	CHECK (!c->irq && ne2000_receive (c->nic, buf, 300));
	return (0);
}

static void transmit (card_t *c, const unsigned char *buf, unsigned len)
{
	unsigned i;

	dma (c, 0x4000, len, 1);
	for (i = 0; i < len; i++) outb (c, DATA, buf[i]);
	outb (c, ISR, 0x40);
	outb (c, TPSR, 0x40);
	outb (c, TBCR0, len);
	outb (c, TBCR1, len >> 8);
	outb (c, CR, 0x26);
}

static int deliver (void *ext, const unsigned char *buf, unsigned len)
{
	return (ne2000_receive (ext, buf, len) ? 0 : 1);
}

static int link_test (card_t *tx, card_t *rx)
{
	unsigned char buf[1514];
	unsigned i;

	setup (tx, peer);
	setup (rx, mac);
	outb (tx, IMR, 2);
	outb (rx, IMR, 1);
	ne2000_set_send_fct (tx->nic, rx->nic, deliver);
	packet (buf, sizeof (buf));
	transmit (tx, buf, sizeof (buf));
	CHECK (tx->irq && rx->irq);
	CHECK (inb (tx, ISR) == 2 && inb (tx, 4) == 1 && !(inb (tx, CR) & 4));
	CHECK (inb (rx, ISR) == 1);
	dma (rx, 0x4700, 1518, 0);
	CHECK (inb (rx, DATA) == 1 && inb (rx, DATA) == 0x4d);
	CHECK (inb (rx, DATA) == 0xee && inb (rx, DATA) == 5);
	for (i = 0; i < sizeof (buf); i++) CHECK (inb (rx, DATA) == buf[i]);
	outb (rx, ISR, 0x7f);
	CHECK (tx->irq && !rx->irq);
	ne2000_reset (tx->nic);
	CHECK (!tx->irq);
	setup (tx, peer);
	transmit (tx, buf, 14);
	CHECK (rx->irq);
	dma (rx, 0x4d04, 60, 0);
	for (i = 0; i < 60; i++) CHECK (inb (rx, DATA) == (i < 14 ? buf[i] : 0));
	ne2000_set_send_fct (tx->nic, NULL, NULL);
	transmit (tx, buf, 60);
	CHECK (inb (tx, ISR) & 8);
	return (0);
}

/* Alternate one- and two-page packets across the end of a four-page ring.
 * Read back every byte, including split FCS, before releasing the pages. */
static int burst (card_t *tx, card_t *rx)
{
	static const unsigned char fcs[2][4] = {
		{ 0x36, 0x8d, 0x5f, 0xda }, { 0xb7, 0x5f, 0x04, 0xae }
	};
	static const unsigned char pages[] = { 0x48, 0x46, 0x47, 0x49, 0x46, 0x48, 0x49, 0x47 };
	unsigned char buf[249];
	unsigned i, j, len, page = 0x47;

	setup (tx, peer);
	setup (rx, mac);
	outb (rx, PSTOP, 0x4a);
	ne2000_set_send_fct (tx->nic, rx->nic, deliver);
	packet (buf, sizeof (buf));
	for (i = 0; i < 64; i++) {
		len = 248 + (i & 1);
		transmit (tx, buf, len);
		CHECK (inb (tx, ISR) == 2 && inb (rx, ISR) == 1);
		dma (rx, page << 8, len + 8, 0);
		CHECK (inb (rx, DATA) == 1);
		page = inb (rx, DATA);
		CHECK (page == pages[i & 7]);
		CHECK (inb (rx, DATA) == len + 4 && inb (rx, DATA) == 0);
		for (j = 0; j < len; j++) CHECK (inb (rx, DATA) == buf[j]);
		for (j = 0; j < 4; j++) CHECK (inb (rx, DATA) == fcs[i & 1][j]);
		outb (rx, BNRY, (page == 0x46) ? 0x49 : page - 1);
		outb (rx, ISR, 0x41);
		outb (tx, ISR, 2);
	}
	ne2000_set_send_fct (tx->nic, NULL, NULL);
	return (0);
}

static int diagnostics (card_t *c)
{
	unsigned char buf[64];
	unsigned i;
	const unsigned char fifo[] = { 64, 0, 0, 59, 0x4a, 0x73, 0x9e, 0x41 };

	setup (c, mac);
	packet (buf, 60);
	outb (c, DCR, 0x40);
	outb (c, TCR, 2);
	transmit (c, buf, 60);
	/* National DP8390D section 12, internal loopback with automatic CRC. */
	CHECK (inb (c, ISR) == 2 && inb (c, 4) == 0x53 && inb (c, 12) == 2);
	for (i = 0; i < 8; i++) CHECK (inb (c, 6) == fifo[i]);
	outb (c, TCR, 3);
	memcpy (buf + 60, fifo + 4, 4);
	transmit (c, buf, 64);
	CHECK (inb (c, 12) == 1);
	buf[61] ^= 1;
	transmit (c, buf, 64);
	CHECK (inb (c, 12) == 2);
	outb (c, CR, 0x62);
	CHECK (inb (c, 7) == 0x47);
	return (0);
}

static int bounds (card_t *c)
{
	unsigned char buf[1515];

	packet (buf, sizeof (buf));
	ne2000_reset (c->nic);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	setup (c, mac);
	CHECK (!ne2000_receive (c->nic, buf, sizeof (buf)));
	CHECK (!ne2000_receive (c->nic, buf, 5));
	outb (c, PSTOP, 0xff);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, PSTOP, 0x80);
	outb (c, PSTART, 1);
	CHECK (!ne2000_receive (c->nic, buf, 60));
	outb (c, TCR, 2);
	outb (c, TPSR, 0x7f);
	outb (c, TBCR1, 2);
	outb (c, CR, 0x26);
	CHECK (inb (c, ISR) == 8);
	outb (c, ISR, 8);
	outb (c, TPSR, 0);
	outb (c, CR, 0x26);
	CHECK (inb (c, ISR) == 8);
	return (0);
}

int main (void)
{
	memory_t *bus = mem_new ();
	card_t a = { ne2000_new (0x300, mac), bus, 0x300, 0, 0 };
	card_t b = { ne2000_new (0x320, peer), bus, 0x320, 0, 0 };
	int failed;

	CHECK (bus && a.nic && b.nic);
	mem_add_blk (bus, ne2000_get_io (a.nic), 0);
	mem_add_blk (bus, ne2000_get_io (b.nic), 0);
	ne2000_set_irq_fct (a.nic, &a, irq);
	ne2000_set_irq_fct (b.nic, &b, irq);

	failed = probe (&a, &b);
	failed += port_reset (&a);
	failed += transfers (&b);
	failed += filters (&b);
	failed += monitor (&b);
	failed += ring (&b);
	failed += overflow (&b);
	failed += link_test (&b, &a);
	failed += burst (&a, &b);
	failed += diagnostics (&b);
	failed += bounds (&b);

	mem_del (bus);
	ne2000_del (b.nic);
	ne2000_del (a.nic);
	printf ("NE2000: %d passed, %d failed\n", 11 - failed, failed);
	return (failed != 0);
}
