/* NE2000 ISA adapter with a DP8390-compatible controller.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * National Semiconductor DP8390D, sections 7, 10 and 12. Transfers and
 * interrupts complete synchronously. No bus arbitration, line timing,
 * collisions or physical transceiver are modelled.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "ne2000.h"

#define RAM_START  0x4000
#define RAM_END    0x8000
#define FRAME_MIN  60
#define FRAME_MAX  1514

#define CR_STOP    0x01
#define CR_START   0x02
#define CR_TXP     0x04
#define CR_DMA     0x38
#define DMA_READ   0x08
#define DMA_WRITE  0x10
#define DMA_ABORT  0x20

#define ISR_PRX    0x01
#define ISR_PTX    0x02
#define ISR_TXE    0x08
#define ISR_OVW    0x10
#define ISR_CNT    0x20
#define ISR_RDC    0x40
#define ISR_RST    0x80

#define RCR_RUNT   0x02
#define RCR_BCAST  0x04
#define RCR_MCAST  0x08
#define RCR_PROM   0x10
#define RCR_MON    0x20
#define TCR_NOCRC  0x01
#define TCR_LOOP   0x06
#define DCR_WORD   0x01

typedef struct {
	unsigned char cr, isr, imr;
	unsigned char pstart, pstop, bnry, curr;
	unsigned char tpsr, tsr, rsr, rcr, tcr, dcr;
	unsigned char par[6], mar[8], missed;
	unsigned char fifo[8], fifo_pos;
	uint16_t      tbcr, crda, rbcr, clda;
} ne2000_regs_t;

struct ne2000_s {
	mem_blk_t     io;
	ne2000_regs_t reg;
	unsigned char prom[32];
	unsigned char ram[RAM_END - RAM_START];

	unsigned char irq;
	void          *irq_ext;
	void          (*set_irq) (void *, unsigned char);
	void          *send_ext;
	int           (*send) (void *, const unsigned char *, unsigned);
};

static
void ne2000_irq (ne2000_t *nic)
{
	unsigned char level;

	level = (nic->reg.isr & nic->reg.imr) != 0;
	if (level != nic->irq) {
		nic->irq = level;
		if (nic->set_irq != NULL) nic->set_irq (nic->irq_ext, level);
	}
}

void ne2000_set_irq_fct (ne2000_t *nic, void *ext,
	void (*fct) (void *, unsigned char))
{
	if (nic->irq && nic->set_irq != NULL) nic->set_irq (nic->irq_ext, 0);
	nic->irq_ext = ext;
	nic->set_irq = fct;
	if (fct != NULL) fct (ext, nic->irq);
}

void ne2000_set_send_fct (ne2000_t *nic, void *ext,
	int (*fct) (void *, const unsigned char *, unsigned))
{
	nic->send_ext = ext;
	nic->send = fct;
}

void ne2000_reset (ne2000_t *nic)
{
	memset (&nic->reg, 0, sizeof (nic->reg));
	nic->reg.cr = CR_STOP | DMA_ABORT;
	nic->reg.isr = ISR_RST;
	nic->reg.dcr = 0x04;
	ne2000_irq (nic);
}

static
uint32_t ne2000_crc (const unsigned char *data, unsigned len)
{
	uint32_t crc = 0xffffffffUL;
	unsigned i;

	while (len-- != 0) {
		crc ^= *data++;
		for (i = 0; i < 8; i++) {
			crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
		}
	}
	return (~crc);
}

static
int ne2000_match (const ne2000_regs_t *r, const unsigned char *dst)
{
	static const unsigned char broadcast[6] = { 255, 255, 255, 255, 255, 255 };
	uint32_t crc;
	unsigned i, hash;

	if (!(dst[0] & 1)) {
		return ((r->rcr & RCR_PROM) || memcmp (r->par, dst, 6) == 0);
	}
	if (memcmp (broadcast, dst, 6) == 0) return ((r->rcr & RCR_BCAST) != 0);
	if (!(r->rcr & RCR_MCAST)) return (0);

	/* The filter uses the top six bits of the unreflected CRC register. */
	crc = ~ne2000_crc (dst, 6);
	hash = 0;
	for (i = 0; i < 6; i++) {
		hash = (hash << 1) | (crc & 1);
		crc >>= 1;
	}
	return ((r->mar[hash >> 3] >> (hash & 7)) & 1);
}

static
int ne2000_ring_valid (const ne2000_regs_t *r)
{
	return (r->pstart >= (RAM_START >> 8) && r->pstop <= (RAM_END >> 8)
		&& r->pstart < r->pstop);
}

static
uint16_t ne2000_advance (const ne2000_regs_t *r, uint16_t addr)
{
	addr++;
	if (addr == (r->pstop << 8) && ne2000_ring_valid (r)) {
		addr = r->pstart << 8;
	}
	return (addr);
}

static
void ne2000_missed (ne2000_t *nic)
{
	ne2000_regs_t *r = &nic->reg;

	r->rsr = 0x10;
	if (++r->missed == 128) r->isr |= ISR_CNT;
	ne2000_irq (nic);
}

int ne2000_receive (ne2000_t *nic, const unsigned char *frame, unsigned len)
{
	ne2000_regs_t *r = &nic->reg;
	unsigned char *header;
	unsigned i, pages, next;
	uint16_t addr;
	uint32_t crc;

	if ((r->cr & (CR_STOP | CR_START)) != CR_START || (r->tcr & TCR_LOOP)
		|| frame == NULL || len < 8 || len > FRAME_MAX
		|| (len < FRAME_MIN && !(r->rcr & RCR_RUNT)) || !ne2000_match (r, frame)) {
		return (0);
	}
	if (r->rcr & RCR_MON) {
		ne2000_missed (nic);
		return (0);
	}
	if (!ne2000_ring_valid (r) || r->curr < r->pstart || r->curr >= r->pstop
		|| r->bnry < r->pstart || r->bnry >= r->pstop) {
		return (0);
	}

	/* Reserve the entire packet before touching any unread data. Both
	 * the four-byte packet header and the FCS occupy ring space. */
	pages = (len + 8 + 255) >> 8;
	next = r->curr;
	for (i = 0; i < pages; i++) {
		if (++next == r->pstop) next = r->pstart;
		if (next == r->bnry) {
			r->isr |= ISR_OVW | ISR_RST;
			ne2000_missed (nic);
			return (0);
		}
	}

	addr = r->curr << 8;
	header = nic->ram + (addr - RAM_START);
	r->rsr = (frame[0] & 1) ? 0x21 : 0x01;
	header[0] = r->rsr;
	header[1] = next;
	header[2] = (len + 4) & 0xff;
	header[3] = (len + 4) >> 8;
	addr += 4;
	crc = ne2000_crc (frame, len);
	for (i = 0; i < len + 4; i++) {
		nic->ram[addr - RAM_START] = (i < len) ? frame[i] : (crc >> (8 * (i - len)));
		addr = ne2000_advance (r, addr);
	}
	r->clda = addr;
	r->curr = next;
	r->isr |= ISR_PRX;
	ne2000_irq (nic);
	return (1);
}

/* DP8390 diagnostic loopback writes the split FIFO, never the receive
 * ring. The automatic-CRC test deliberately reports a CRC error. */
static
void ne2000_loopback (ne2000_regs_t *r, const unsigned char *data, unsigned len)
{
	static const unsigned char status[4] = { 0, 0x53, 0x43, 0x03 };
	unsigned char buf[FRAME_MAX + 4];
	unsigned i;
	uint32_t crc;
	int error;

	if (r->dcr & DCR_WORD) {
		len /= 2;
		for (i = 0; i < len; i++) buf[i] = data[2 * i + !(r->dcr & 2)];
	}
	else {
		memcpy (buf, data, len);
	}
	if (r->tcr & TCR_NOCRC) {
		error = ne2000_crc (buf, len) != 0x2144df1cUL;
	}
	else {
		crc = ne2000_crc (buf, len);
		for (i = 0; i < 4; i++) buf[len++] = crc >> (8 * i);
		error = 1;
	}

	for (i = 0; i < len; i++) r->fifo[i & 7] = buf[i];
	r->fifo[len & 7] = len & 0xff;
	r->fifo[(len + 1) & 7] = len >> 8;
	r->fifo[(len + 2) & 7] = len >> 8;
	r->fifo_pos = 0;
	r->tsr = status[(r->tcr & TCR_LOOP) >> 1];
	r->rsr = 1;
	if (ne2000_match (r, buf)) {
		if (error) r->rsr = 2;
		if (buf[0] & 1) r->rsr |= 0x20;
	}
}

/* Strip any driver-supplied FCS and never expose stale RAM as padding. */
static
int ne2000_send (ne2000_t *nic, const unsigned char *data, unsigned len)
{
	unsigned char pad[FRAME_MIN];

	if (nic->reg.tcr & TCR_NOCRC) len -= 4;
	if (nic->send == NULL || len < 14) return (1);
	if (len < FRAME_MIN) {
		memcpy (pad, data, len);
		memset (pad + len, 0, FRAME_MIN - len);
		data = pad;
		len = FRAME_MIN;
	}
	return (nic->send (nic->send_ext, data, len));
}

static
void ne2000_transmit (ne2000_t *nic)
{
	ne2000_regs_t *r = &nic->reg;
	unsigned addr = r->tpsr << 8;
	unsigned len = r->tbcr;
	const unsigned char *data;
	unsigned width, limit;

	width = ((r->tcr & TCR_LOOP) && (r->dcr & DCR_WORD)) ? 2 : 1;
	limit = FRAME_MAX + ((r->tcr & TCR_NOCRC) ? 4 : 0);
	r->tsr = 0x08; /* Aborted unless the full transfer succeeds. */
	if (addr >= RAM_START && addr < RAM_END && len <= RAM_END - addr
		&& len >= 6 * width && len <= limit * width) {
		data = nic->ram + (addr - RAM_START);
		if (r->tcr & TCR_LOOP) {
			ne2000_loopback (r, data, len);
		}
		else if (ne2000_send (nic, data, len) == 0) {
			r->tsr = 1;
		}
	}
	r->cr &= ~CR_TXP;
	r->isr |= (r->tsr & 1) ? ISR_PTX : ISR_TXE;
}

/* Remote DMA is local to the card. Only an access in the requested
 * direction consumes a byte, including the last byte of an odd count. */
static
unsigned char ne2000_dma (ne2000_t *nic, unsigned dir, unsigned char val)
{
	ne2000_regs_t *r = &nic->reg;
	unsigned addr = r->crda;

	if ((r->cr & CR_DMA) != dir || r->rbcr == 0) return (0xff);
	if (dir == DMA_READ) {
		if (addr < sizeof (nic->prom)) val = nic->prom[addr];
		else if (addr >= RAM_START && addr < RAM_END) val = nic->ram[addr - RAM_START];
		else val = 0xff;
	}
	else if (addr >= RAM_START && addr < RAM_END) {
		nic->ram[addr - RAM_START] = val;
	}
	r->crda = ne2000_advance (r, addr);
	if (--r->rbcr == 0) {
		r->cr = (r->cr & ~CR_DMA) | DMA_ABORT;
		r->isr |= ISR_RDC;
		ne2000_irq (nic);
	}
	return (val);
}

/* The programmed DMA width determines the transfer, independently of
 * the CPU instruction. IN AL in word mode discards the upper byte. */
static
unsigned short ne2000_data (ne2000_t *nic, unsigned dir, unsigned short val)
{
	unsigned short data;

	data = ne2000_dma (nic, dir, val & 0xff);
	if (nic->reg.dcr & DCR_WORD) {
		data |= ne2000_dma (nic, dir, val >> 8) << 8;
	}
	return (data);
}

static
void ne2000_command (ne2000_t *nic, unsigned char val)
{
	ne2000_regs_t *r = &nic->reg;

	r->cr = val;
	if (val & CR_STOP) r->isr |= ISR_RST;
	else if (val & CR_START) {
		r->isr &= ~ISR_RST;
		/* A zero-length remote read is used to probe the IRQ. */
		if ((val & CR_DMA) == DMA_READ && r->rbcr == 0) {
			r->isr |= ISR_RDC;
			r->cr = (val & ~CR_DMA) | DMA_ABORT;
		}
		if (val & CR_TXP) ne2000_transmit (nic);
	}
	ne2000_irq (nic);
}

static
unsigned char ne2000_read8 (void *ext, unsigned long port)
{
	ne2000_t *nic = ext;
	ne2000_regs_t *r = &nic->reg;
	unsigned char val;

	if (port == 0) return (r->cr);
	if (port >= 0x18) {
		unsigned char par[sizeof (r->par)];

		/* Keep the programmed station address across a reset-port read.
		 * ELKS sets PAR during probe and resets again on interface open. */
		memcpy (par, r->par, sizeof (par));
		ne2000_reset (nic);
		memcpy (r->par, par, sizeof (par));
		return (0);
	}
	if (port >= 0x10) return (ne2000_data (nic, DMA_READ, 0) & 0xff);

	switch (r->cr >> 6) {
	case 0:
		switch (port) {
		case 1: return (r->clda & 0xff);
		case 2: return (r->clda >> 8);
		case 3: return (r->bnry);
		case 4: return (r->tsr);
		case 5: return (0); /* No collisions. */
		case 6: return (r->fifo[r->fifo_pos++ & 7]);
		case 7: return (r->isr);
		case 8: return (r->crda & 0xff);
		case 9: return (r->crda >> 8);
		case 12: return (r->rsr);
		case 13: case 14: return (0); /* No alignment or CRC errors on the link. */
		case 15:
			val = r->missed;
			r->missed = 0;
			return (val);
		}
		break;
	case 1:
		if (port < 7) return (r->par[port - 1]);
		if (port == 7) return (r->curr);
		return (r->mar[port - 8]);
	case 2:
		switch (port) {
		case 1: return (r->pstart);
		case 2: return (r->pstop);
		case 4: return (r->tpsr);
		case 12: return (r->rcr);
		case 13: return (r->tcr);
		case 14: return (r->dcr);
		case 15: return (r->imr);
		}
		break;
	}
	return (0xff);
}

static
void ne2000_write8 (void *ext, unsigned long port, unsigned char val)
{
	ne2000_t *nic = ext;
	ne2000_regs_t *r = &nic->reg;

	if (port == 0) {
		ne2000_command (nic, val);
		return;
	}
	if (port >= 0x18) return; /* Reset latch acknowledgement. */
	if (port >= 0x10) {
		ne2000_data (nic, DMA_WRITE, val);
		return;
	}

	switch (r->cr >> 6) {
	case 0:
		switch (port) {
		case 1: r->pstart = val; break;
		case 2: r->pstop = val; break;
		case 3: r->bnry = val; break;
		case 4: r->tpsr = val; break;
		case 5: r->tbcr = (r->tbcr & 0xff00) | val; break;
		case 6: r->tbcr = (r->tbcr & 0xff) | (val << 8); break;
		case 7:
			r->isr &= ~(val & 0x7f);
			ne2000_irq (nic);
			break;
		case 8: r->crda = (r->crda & 0xff00) | val; break;
		case 9: r->crda = (r->crda & 0xff) | (val << 8); break;
		case 10: r->rbcr = (r->rbcr & 0xff00) | val; break;
		case 11: r->rbcr = (r->rbcr & 0xff) | (val << 8); break;
		case 12: r->rcr = val & 0x3f; break;
		case 13: r->tcr = val & 0x1f; break;
		case 14: r->dcr = val & 0x7f; break;
		case 15:
			r->imr = val & 0x7f;
			ne2000_irq (nic);
			break;
		}
		break;
	case 1:
		if (port < 7) r->par[port - 1] = val;
		else if (port == 7) r->curr = val;
		else r->mar[port - 8] = val;
		break;
	}
}

static
unsigned short ne2000_read16 (void *ext, unsigned long port)
{
	if (port >= 0x10 && port < 0x18) return (ne2000_data (ext, DMA_READ, 0));
	return (ne2000_read8 (ext, port));
}

static
void ne2000_write16 (void *ext, unsigned long port, unsigned short val)
{
	if (port >= 0x10 && port < 0x18) ne2000_data (ext, DMA_WRITE, val);
	else ne2000_write8 (ext, port, val & 0xff);
}

ne2000_t *ne2000_new (unsigned long base, const unsigned char mac[6])
{
	ne2000_t *nic;
	unsigned i;

	if (base > 0xffe0 || mac == NULL) return (NULL);
	nic = calloc (1, sizeof (*nic));
	if (nic == NULL) return (NULL);

	mem_blk_init (&nic->io, base, 32, 0);
	nic->io.ext = nic;
	nic->io.get_uint8 = ne2000_read8;
	nic->io.set_uint8 = ne2000_write8;
	nic->io.get_uint16 = ne2000_read16;
	nic->io.set_uint16 = ne2000_write16;
	mem_blk_fix_fct (&nic->io);

	/* NE2000 word-wide station PROM with the duplicated WW signature. */
	for (i = 0; i < 6; i++) {
		nic->prom[2 * i] = nic->prom[2 * i + 1] = mac[i];
	}
	memset (nic->prom + 28, 0x57, 4);
	ne2000_reset (nic);
	return (nic);
}

mem_blk_t *ne2000_get_io (ne2000_t *nic)
{
	return (&nic->io);
}

void ne2000_del (ne2000_t *nic)
{
	if (nic == NULL) return;
	ne2000_set_irq_fct (nic, NULL, NULL);
	mem_blk_free (&nic->io);
	free (nic);
}
