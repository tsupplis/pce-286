/* WD1003-compatible fixed-disk controller with optional CHS media.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Register/IRQ contract: IBM AT Fixed Disk and Diskette Drive Adapter,
 * August 31, 1984, pp. 2-10, 15. Normal 512-byte CHS READ/WRITE,
 * VERIFY, restore, seek, diagnostics and drive parameters are supported.
 * Format-track and long commands use logical media with volatile marks.
 * Command latency is approximate (1 ms), not physical drive timing.
 */
#include <stdlib.h>
#include <string.h>
#include "wd1003.h"

#define WD_BUSY 0x80
#define WD_ERROR 0x01
#define WD_ABORT 0x04
#define WD_READY 0x50
#define WD_DRQ 0x08
#define WD_IDNF 0x10
#define WD_READ 1
#define WD_WRITE 2
#define WD_COMMIT 3
#define WD_CORRECTED 0x04

/* Raw images hold only data. Remember nonstandard check bytes and bad
 * sector marks while the medium is attached, including across resets. */
struct wd1003_mark {
	struct wd1003_mark *next;
	uint32_t lba, ecc;
	int bad;
};

static
struct wd1003_mark **wd1003_find (wd1003_t *wd, unsigned d, uint32_t lba)
{
	struct wd1003_mark **p = &wd->marks[d][lba % WD1003_BUCKETS];

	while (*p && (*p)->lba != lba) p = &(*p)->next;
	return p;
}

static
void wd1003_clear_marks (wd1003_t *wd, unsigned d)
{
	unsigned i;

	for (i = 0; i < WD1003_BUCKETS; i++) {
		while (wd->marks[d][i]) {
			struct wd1003_mark *m = wd->marks[d][i];
			wd->marks[d][i] = m->next;
			free (m);
		}
	}
}

/* IBM AT Fixed Disk Adapter, p. 11. Model the A1/F8 data mark and
 * MSB-first 32-bit remainder. No ECC computation on ordinary clean I/O. */
#define WD_POLY 0x140a0445U
static
uint32_t wd1003_ecc (const unsigned char *data)
{
	uint32_t r = 0xffffffffU;
	unsigned i, j;

	for (i = 0; i < 514; i++) {
		unsigned byte = i == 0 ? 0xa1 : i == 1 ? 0xf8 : data[i - 2];
		r ^= (uint32_t) byte << 24;
		for (j = 0; j < 8; j++) {
			r = (r << 1) ^ ((r & 0x80000000U) ? WD_POLY : 0);
		}
	}
	return r;
}

/* Divide out successive powers of x until the syndrome fits a burst of
 * at most five bits. The low 32 bits of the codeword are the check field. */
static
int wd1003_correct (unsigned char *data, uint32_t syndrome)
{
	unsigned i, bit;

	if (!syndrome) return 0;
	for (i = 0; i < 516 * 8; i++) {
		if (syndrome <= 31 && (i <= 516 * 8 - 5 || (syndrome >> (516 * 8 - i)) == 0)) {
			for (bit = i; syndrome; bit++, syndrome >>= 1) {
				if (bit >= 32 && (syndrome & 1)) data[515 - bit / 8] ^= 1U << (bit % 8);
			}
			return WD_CORRECTED;
		}
		syndrome = (syndrome >> 1) ^ ((syndrome & 1) ? (0x80000000U | (WD_POLY >> 1)) : 0);
	}
	return WD_ERROR;
}

static
int wd1003_write (wd1003_t *wd, unsigned d, uint32_t lba, unsigned char *data, int bad)
{
	struct wd1003_mark **slot = wd1003_find (wd, d, lba);
	struct wd1003_mark *mark = NULL;

	if (bad || ((wd->command & 2) && wd->ecc != wd1003_ecc (data))) {
		if ((mark = malloc (sizeof (*mark))) == NULL) return 1;
		mark->lba = lba;
		mark->bad = bad;
		mark->ecc = wd->ecc;
	}
	if (dsk_write_lba (wd->disk[d], data, lba, 1)) {
		free (mark);
		return 1;
	}
	if (*slot) {
		struct wd1003_mark *old = *slot;
		*slot = old->next;
		free (old);
	}
	if (mark) {
		mark->next = *slot;
		*slot = mark;
	}
	return 0;
}

static
int wd1003_format (wd1003_t *wd, unsigned d)
{
	unsigned char seen[256] = { 0 }, zero[512] = { 0 };
	unsigned i, n = wd->reg[2];

	/* Validate the entire interleave table before writing any sector.
	 * Physical interleave has no effect on a logical sector image. */
	for (i = 0; i < n; i++) {
		unsigned id = wd->data[2 * i + 1];
		if ((wd->data[2 * i] & 0x7f) || !id || id > n || seen[id]) return 1;
		seen[id] = 1;
	}
	for (i = 0; i < n; i++) {
		unsigned id = wd->data[2 * i + 1];
		if (wd1003_write (wd, d, wd->lba + id - 1, zero, wd->data[2 * i])) return 1;
	}
	return 0;
}



static
void wd1003_irq (wd1003_t *wd)
{
	unsigned char val;

	val = wd->pending && ((wd->ctl & 6) == 0);
	if (val != wd->irq) {
		wd->irq = val;
		if (wd->set_irq != NULL) {
			wd->set_irq (wd->irq_ext, val);
		}
	}
}

void wd1003_set_irq_fct (wd1003_t *wd, void *ext,
	void (*fct) (void *, unsigned char))
{
	wd->irq_ext = ext;
	wd->set_irq = fct;
	if (fct != NULL) {
		fct (ext, wd->irq);
	}
}

static
unsigned wd1003_ready (wd1003_t *wd)
{
	return wd->disk[(wd->reg[6] >> 4) & 1] ? WD_READY : 0;
}

int wd1003_set_disk (wd1003_t *wd, unsigned drive, disk_t *disk)
{
	if (drive > 1 || (wd->reg[7] & (WD_BUSY | WD_DRQ))) return 1;
	if (disk && (!disk->visible_c || disk->visible_c > 1024 ||
		!disk->visible_h || disk->visible_h > 16 ||
		!disk->visible_s || disk->visible_s > 255 ||
		(uint64_t) disk->visible_c * disk->visible_h * disk->visible_s > disk->blocks)) return 1;
	if (disk != wd->disk[drive]) wd1003_clear_marks (wd, drive);
	wd->disk[drive] = disk;
	wd->reg[7] = wd1003_ready (wd);
	return 0;
}

static
void wd1003_fail (wd1003_t *wd, unsigned error)
{
	wd->phase = 0;
	wd->reg[1] = error;
	wd->reg[7] = wd1003_ready (wd) | WD_ERROR;
	wd->pending = 1;
	wd1003_irq (wd);
}

static
int wd1003_address (wd1003_t *wd)
{
	unsigned d = (wd->reg[6] >> 4) & 1;
	unsigned c = wd->reg[4] | (wd->reg[5] << 8);
	unsigned h = wd->reg[6] & ((wd->ctl & 8) ? 15 : 7);
	unsigned s = wd->reg[3];
	disk_t *disk = wd->disk[d];

	if (!disk) { wd1003_fail (wd, WD_ABORT); return 1; }
	if (c >= disk->visible_c || h >= disk->visible_h || s == 0 || s > disk->visible_s) {
		wd1003_fail (wd, WD_IDNF); return 1;
	}
	wd->lba = (c * disk->visible_h + h) * disk->visible_s + s - 1;
	if (wd->command != 0x50) {
		struct wd1003_mark *m = *wd1003_find (wd, d, wd->lba);
		if (m && m->bad) { wd1003_fail (wd, 0x80); return 1; }
	}
	return 0;
}

static
void wd1003_advance (wd1003_t *wd)
{
	unsigned d = (wd->reg[6] >> 4) & 1;
	unsigned h, c, s;

	wd->remaining--;
	wd->reg[2] = wd->remaining & 255;
	if (!wd->remaining) return;
	s = wd->reg[3] + 1;
	wd->reg[3] = s & 255;
	if (s > wd->sectors[d]) {
		wd->reg[3] = 1;
		h = (wd->reg[6] & 15) + 1;
		if (h >= wd->heads[d]) {
			h = 0;
			c = (wd->reg[4] | (wd->reg[5] << 8)) + 1;
			wd->reg[4] = c & 255;
			wd->reg[5] = c >> 8;
		}
		wd->reg[6] = (wd->reg[6] & 0xf0) | h;
	}
}

static
unsigned wd1003_read_check (wd1003_t *wd, unsigned d)
{
	struct wd1003_mark *m = *wd1003_find (wd, d, wd->lba);

	if (wd->command & 2) {
		wd->ecc = m ? m->ecc : wd1003_ecc (wd->data);
		return 0;
	}
	if (!m) return 0;
	return wd1003_correct (wd->data, m->ecc ^ wd1003_ecc (wd->data));
}

static
void wd1003_sector (wd1003_t *wd, int interrupt)
{
	disk_t *disk;

	if (wd1003_address (wd)) return;
	disk = wd->disk[(wd->reg[6] >> 4) & 1];
	wd->pos = 0;
	if (wd->phase == WD_READ && dsk_read_lba (disk, wd->data, wd->lba, 1)) {
		wd1003_fail (wd, 0x40); return;
	}
	if (wd->phase == WD_WRITE && disk->readonly) {
		wd1003_fail (wd, WD_ABORT); return;
	}
	wd->reg[7] = WD_READY | WD_DRQ;
	if (wd->phase == WD_READ) {
		wd->reg[7] |= wd1003_read_check (wd, (wd->reg[6] >> 4) & 1);
		if (wd->reg[7] & WD_ERROR) wd->reg[1] = 0x40;
	}
	wd->pending = interrupt;
	wd1003_irq (wd);
}

static
void wd1003_signature (wd1003_t *wd)
{
	memset (wd->reg, 0, sizeof (wd->reg));
	wd->reg[1] = 1; /* Controller diagnostics succeeded, not drive readiness. */
	wd->reg[2] = 1;
	wd->reg[3] = 1;
	wd->reg[6] = 0xa0;
	wd->reg[7] = wd1003_ready (wd);
	wd->pos = wd->remaining = wd->phase = 0;
	memset (wd->heads, 0, sizeof (wd->heads));
	memset (wd->sectors, 0, sizeof (wd->sectors));
}

void wd1003_reset (wd1003_t *wd)
{
	wd->ctl = 0;
	wd->command = 0;
	wd->delay = 0;
	wd->pending = 0;
	wd1003_signature (wd);
	wd1003_irq (wd);
}

void wd1003_clock (wd1003_t *wd, unsigned long clocks)
{
	unsigned drive, op;
	disk_t *disk;

	if (wd->delay == 0 || (wd->ctl & 4)) return;
	if (clocks < wd->delay) { wd->delay -= clocks; return; }
	wd->delay = 0;
	drive = (wd->reg[6] >> 4) & 1;
	disk = wd->disk[drive];
	wd->reg[7] = wd1003_ready (wd);
	if (wd->phase == WD_READ) { wd1003_sector (wd, 1); return; }
	if (wd->phase == WD_COMMIT && wd->command == 0x50) {
		if (wd1003_format (wd, drive)) { wd1003_fail (wd, WD_ABORT); return; }
		wd->phase = 0;
	}
	else if (wd->phase == WD_COMMIT) {
		if (!disk || wd1003_write (wd, drive, wd->lba, wd->data, 0)) {
			wd1003_fail (wd, WD_ABORT); return;
		}
		wd1003_advance (wd);
		if (wd->remaining) {
			wd->phase = WD_WRITE;
			wd1003_sector (wd, 1); return;
		}
		wd->phase = 0;
	}
	else if (wd->command == 0x100 || wd->command == 0x90) {
		wd1003_signature (wd);
	}
	else if (wd->command == 0x91) {
		wd->heads[drive] = (wd->reg[6] & 15) + 1;
		wd->sectors[drive] = wd->reg[2];
		if (!wd->sectors[drive]) { wd1003_fail (wd, WD_ABORT); return; }
	}
	else {
		op = wd->command;
		if (!disk) { wd1003_fail (wd, WD_ABORT); return; }
		if ((op & 0xf0) == 0x10) {
			wd->reg[4] = wd->reg[5] = 0;
		}
		else if ((op & 0xf0) == 0x70) {
			if ((wd->reg[4] | (wd->reg[5] << 8)) >= disk->visible_c) {
				wd1003_fail (wd, WD_IDNF); return;
			}
		}
		else if (op == 0x50) {
			if (wd->reg[2] != disk->visible_s) { wd1003_fail (wd, WD_ABORT); return; }
			wd->reg[3] = 1;
			wd->phase = WD_WRITE;
			wd1003_sector (wd, 0);
			return;
		}
		else if ((op & 0xfc) == 0x20 || (op & 0xfc) == 0x30 || (op & 0xfe) == 0x40) {
			wd->remaining = wd->reg[2] ? wd->reg[2] : 256;
			if (wd->remaining > 1 && (!wd->heads[drive] || !wd->sectors[drive])) {
				wd1003_fail (wd, WD_ABORT); return;
			}
			if ((op & 0xfe) == 0x40) {
				do {
					if (wd1003_address (wd)) return;
					if (dsk_read_lba (disk, wd->data, wd->lba, 1)) {
						wd1003_fail (wd, 0x40); return;
					}
					wd->reg[7] |= wd1003_read_check (wd, drive);
					if (wd->reg[7] & WD_ERROR) { wd1003_fail (wd, 0x40); return; }
					wd1003_advance (wd);
				} while (wd->remaining);
			}
			else {
				wd->phase = ((op & 0xfc) == 0x20) ? WD_READ : WD_WRITE;
				wd1003_sector (wd, wd->phase == WD_READ); return;
			}
		}
		else { wd1003_fail (wd, WD_ABORT); return; }
	}
	wd->pending = (wd->command != 0x100);
	wd1003_irq (wd);
}

static
void wd1003_read_done (wd1003_t *wd)
{
	wd->reg[7] &= ~WD_DRQ;
	if (wd->reg[7] & WD_ERROR) {
		wd->phase = 0;
		return;
	}
	wd1003_advance (wd);
	if (wd->remaining) {
		wd->reg[7] = WD_BUSY;
		wd->delay = wd->input_clock / 1000 + 1;
	}
	else wd->phase = 0;
}

static
void wd1003_write_done (wd1003_t *wd)
{
	wd->phase = WD_COMMIT;
	wd->reg[7] = WD_BUSY;
	wd->delay = wd->input_clock / 1000 + 1;
}

static
unsigned char wd1003_get (wd1003_t *wd, unsigned long addr)
{
	if (addr == 7) {
		wd->pending = 0;
		wd1003_irq (wd);
	}
	if (wd->reg[7] & WD_BUSY) {
		return (WD_BUSY);
	}
	/* Only the four bytes following a long transfer use byte I/O. */
	if (!addr && wd->phase == WD_READ && (wd->reg[7] & WD_DRQ) && wd->pos >= 512) {
		unsigned char val = wd->ecc >> (8 * (515 - wd->pos));
		if (++wd->pos == 516) wd1003_read_done (wd);
		return val;
	}
	return ((addr == 0) ? 0xff : wd->reg[addr & 7]);
}

static
void wd1003_start (wd1003_t *wd, unsigned command)
{
	wd->command = command;
	wd->phase = wd->pos = wd->remaining = 0;
	wd->reg[1] = 0;
	wd->reg[7] = WD_BUSY;
	wd->delay = wd->input_clock / 1000 + 1;
	wd->pending = 0;
	wd1003_irq (wd);
}

static
void wd1003_set (wd1003_t *wd, unsigned long addr, unsigned char val)
{
	if (wd->reg[7] & WD_BUSY) {
		return;
	}
	if (addr == 7) {
		wd1003_start (wd, val);
	}
	else if ((addr >= 2) && (addr <= 6) && !wd->phase) {
		wd->reg[addr] = val;
		if (addr == 6) wd->reg[7] = (wd->reg[7] & ~WD_READY) | wd1003_ready (wd);
	}
	else if (!addr && wd->phase == WD_WRITE && (wd->reg[7] & WD_DRQ) && wd->pos >= 512) {
		wd->ecc = (wd->ecc << 8) | val;
		if (++wd->pos == 516) wd1003_write_done (wd);
	}
}

static
void wd1003_control (wd1003_t *wd, unsigned long addr, unsigned char val)
{
	unsigned char old;

	(void) addr;
	old = wd->ctl;
	wd->ctl = val & 14;
	if (val & 4) {
		wd->reg[7] = WD_BUSY;
		wd->delay = 0;
		wd->phase = wd->remaining = wd->pos = 0;
		wd->pending = 0;
	}
	else if (old & 4) {
		wd1003_start (wd, 0x100);
	}
	wd1003_irq (wd);
}

static
unsigned char wd1003_control_get (wd1003_t *wd, unsigned long addr)
{
	(void) wd;
	(void) addr;
	return (0xff);
}

static
unsigned short wd1003_data_get (wd1003_t *wd, unsigned long addr)
{
	unsigned val;

	if (addr || wd->pos >= 512 || wd->phase != WD_READ || !(wd->reg[7] & WD_DRQ)) return 0xffff;
	val = wd->data[wd->pos] | (wd->data[wd->pos + 1] << 8);
	wd->pos += 2;
	if (wd->pos == 512 && !(wd->command & 2)) wd1003_read_done (wd);
	return val;
}

static
void wd1003_data_set (wd1003_t *wd, unsigned long addr, unsigned short val)
{
	if (addr || wd->pos >= 512 || wd->phase != WD_WRITE || !(wd->reg[7] & WD_DRQ)) return;
	wd->data[wd->pos++] = val & 255;
	wd->data[wd->pos++] = val >> 8;
	if (wd->pos == 512 && !(wd->command & 2)) wd1003_write_done (wd);
}

wd1003_t *wd1003_new (unsigned long task, unsigned long control,
	unsigned long input_clock)
{
	wd1003_t *wd;

	wd = calloc (1, sizeof (*wd));
	if (wd == NULL) {
		return (NULL);
	}
	wd->input_clock = input_clock;
	mem_blk_init (&wd->task, task, 8, 0);
	mem_blk_set_fct (&wd->task, wd, wd1003_get, wd1003_data_get, NULL,
		wd1003_set, wd1003_data_set, NULL);
	/* IBM's 3F6 is write-only, not an ATA alternate-status register. */
	mem_blk_init (&wd->control, control, 1, 0);
	mem_blk_set_fct (&wd->control, wd, wd1003_control_get, NULL, NULL,
		wd1003_control, NULL, NULL);
	wd1003_reset (wd);
	return (wd);
}

void wd1003_del (wd1003_t *wd)
{
	if (wd != NULL) {
		wd1003_clear_marks (wd, 0);
		wd1003_clear_marks (wd, 1);
		mem_blk_free (&wd->task);
		mem_blk_free (&wd->control);
		free (wd);
	}
}
