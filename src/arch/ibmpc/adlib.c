/* AdLib ISA card, YM3812 register interface and two-operator FM.
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The 3.58 MHz clock is three times the PIT clock. One output sample
 * takes 72 chip clocks. Envelope rates, rhythm, LFOs and DAC are models
 * of the functional behaviour, not a reconstruction of the chip pipeline.
 */
#include "adlib.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };

typedef struct {
	uint32_t phase, fraction;
	unsigned stage, attenuation;
	int keyed;
	int last, previous;
} operator_t;

typedef struct {
	unsigned char reg[256], address, status;
	unsigned timer[2];
	unsigned clocks, samples;
	uint32_t noise;
	operator_t op[22]; /* Indexed by the YM3812 slot offset, with holes. */
} opl_t;

struct pc_adlib {
	opl_t opl;
	int sine[1024], level[512];
	uint16_t buf[512];
	unsigned count;
	void *ext;
	pc_adlib_output_t output;
};

/* The carrier register is three addresses above the modulator. */
static const unsigned slots[9] = { 0, 1, 2, 8, 9, 10, 16, 17, 18 };

static
void flush (pc_adlib_t *card)
{
	if (card->count && card->output) {
		card->output (card->ext, card->buf, card->count);
	}
	card->count = 0;
}

void pc_adlib_reset (pc_adlib_t *card)
{
	flush (card);
	memset (&card->opl, 0, sizeof (card->opl));
	card->opl.noise = 1;
}

pc_adlib_t *pc_adlib_new (void *ext, pc_adlib_output_t output)
{
	pc_adlib_t *card = calloc (1, sizeof (*card));
	unsigned i;

	if (!card) return NULL;
	card->output = output;
	card->ext = ext;
	for (i = 0; i < 1024; i++) {
		card->sine[i] = (int) (4095 * sin (i * (6.283185307179586 / 1024)));
	}
	/* Attenuation steps of 0.1875 dB. */
	for (i = 0; i < 512; i++) card->level[i] = (int) (32767 * pow (10, -0.1875 * i / 20));
	pc_adlib_reset (card);
	return card;
}

void pc_adlib_del (pc_adlib_t *card)
{
	if (card) flush (card);
	free (card);
}

static
void key (operator_t *op, int on)
{
	if (on && !op->keyed) {
		if (op->stage == OFF) op->attenuation = 511;
		op->stage = ATTACK;
		op->phase = op->fraction = 0;
		op->previous = op->last = 0;
	}
	else if (!on && op->keyed && op->stage != OFF) {
		op->stage = RELEASE;
	}
	op->keyed = on;
}

static
void update_keys (opl_t *opl, unsigned ch)
{
	unsigned slot = slots[ch];
	unsigned rhythm = opl->reg[0xbd];
	int on = opl->reg[0xb0 + ch] & 0x20;

	if (ch >= 6 && (rhythm & 0x20)) {
		static const unsigned mask[3][2] = { {16,16}, {1,8}, {4,2} };
		key (&opl->op[slot], rhythm & mask[ch - 6][0]);
		key (&opl->op[slot + 3], rhythm & mask[ch - 6][1]);
	}
	else {
		key (&opl->op[slot], on);
		key (&opl->op[slot + 3], on);
	}
}

static
unsigned timer_period (opl_t *opl, unsigned i)
{
	return (256 - opl->reg[2 + i]) * (i ? 384 : 96);
}

unsigned char pc_adlib_read (pc_adlib_t *card, unsigned long addr)
{
	unsigned status = card->opl.status;

	if (addr) return 0xff;
	return (status ? 0x86 | status : 0x06);
}

void pc_adlib_write (pc_adlib_t *card, unsigned long addr, unsigned char val)
{
	opl_t *opl = &card->opl;
	unsigned reg = opl->address;
	unsigned i;

	if (addr == 0) {
		opl->address = val;
		return;
	}
	if (reg == 4) {
		/* IRQ reset leaves both timer enables and masks unchanged. */
		if (val & 0x80) {
			opl->status = 0;
			return;
		}
		opl->status &= ~(val & 0x60);
		for (i = 0; i < 2; i++) {
			if (!(val & (1U << i))) opl->timer[i] = 0;
			else if (!opl->timer[i]) opl->timer[i] = timer_period (opl, i);
		}
	}
	opl->reg[reg] = val;
	if (reg >= 0xb0 && reg <= 0xb8) update_keys (opl, reg - 0xb0);
	if (reg == 0xbd) {
		for (i = 6; i < 9; i++) update_keys (opl, i);
	}
}

/* Rates double every four steps. The envelope is logarithmic on attack,
 * then increases attenuation linearly for decay and release. */
static
void envelope (operator_t *op, unsigned ad, unsigned sr, unsigned flags, unsigned code)
{
	unsigned rate, steps;

	/* Zero sustain attenuation is reached at the end of attack, even
	 * when the decay rate is zero. Select the stage before its rate. */
	if (op->stage == DECAY) {
		unsigned sustain = (sr >> 4) == 15 ? 496 : (sr >> 4) * 16;
		if (op->attenuation >= sustain) op->stage = SUSTAIN;
	}

	switch (op->stage) {
	case ATTACK: rate = ad >> 4; break;
	case DECAY: rate = ad & 15; break;
	case SUSTAIN:
		if (flags & 0x20) return;
		/* fall through */
	case RELEASE: rate = sr & 15; break;
	default: return;
	}
	if (!rate) return;
	rate = 4 * rate + ((flags & 0x10) ? code : code >> 2);
	if (rate > 63) rate = 63;
	op->fraction += (4U + (rate & 3)) << (rate >> 2);
	steps = op->fraction >> 15;
	op->fraction &= 0x7fff;
	if (op->stage == ATTACK) {
		if (rate >= 60) op->attenuation = 0;
		while (steps-- && op->attenuation) op->attenuation -= (op->attenuation >> 3) + 1;
		if (op->attenuation == 0) op->stage = DECAY;
	}
	else {
		op->attenuation += steps;
		if (op->attenuation >= 511) op->stage = OFF;
	}
}

static
int oscillator (pc_adlib_t *card, unsigned ch, unsigned slot, int modulation)
{
	static const unsigned mult[16] = { 1,2,4,6,8,10,12,14,16,18,20,20,24,24,30,30 };
	static const unsigned ksl[16] = { 0,32,40,45,48,51,53,55,56,58,59,60,61,62,63,64 };
	static const unsigned shift[] = { 8,1,2,0 };
	static const int vibrato[] = { 0,1,2,1,0,-1,-2,-1 };
	opl_t *opl = &card->opl;
	operator_t *op = &opl->op[slot];
	unsigned char *r = opl->reg;
	unsigned flags, tl, block, fnum, code, phase, wave, level;
	int step, scale, result;

	if (op->stage == OFF) return 0;
	flags = r[0x20 + slot];
	tl = r[0x40 + slot];
	block = (r[0xb0 + ch] >> 2) & 7;
	fnum = r[0xa0 + ch] | ((r[0xb0 + ch] & 3) << 8);
	code = 2 * block + ((fnum >> ((r[8] & 0x40) ? 8 : 9)) & 1);
	envelope (op, r[0x60 + slot], r[0x80 + slot], flags, code);
	step = (fnum << block) * mult[flags & 15];
	if (flags & 0x40) {
		step += step * vibrato[(opl->samples >> 10) & 7] / ((r[0xbd] & 0x40) ? 128 : 256);
	}
	op->phase += step;
	phase = ((op->phase >> 11) + modulation) & 1023;
	if (r[0xbd] & 0x20) {
		/* The hi-hat and snare share a noise source. The cymbal and
		 * hi-hat also depend on each other's phase. */
		if (slot == 17 || slot == 21) {
			unsigned mix = (opl->op[17].phase ^ (opl->op[21].phase >> 2)) >> 16;
			phase = (mix & 1) ? 256 : 768;
			if (slot == 17 && (opl->noise & 1)) phase ^= 512;
		}
		if (slot == 20 && (opl->noise & 1)) phase ^= 512;
	}
	wave = (r[1] & 0x20) ? r[0xe0 + slot] & 3 : 0;
	if (wave == 1 && phase >= 512) phase = 0;
	if (wave >= 2) phase &= 511;
	if (wave == 3 && phase >= 256) phase = 0;

	level = op->attenuation + 4 * (tl & 63);
	scale = (int) ksl[fnum >> 6] - 8 * (7 - (int) block);
	if (scale > 0) level += (scale * 4) >> shift[tl >> 6];
	if (flags & 0x80) {
		unsigned ramp = (opl->samples >> 6) % 210;
		if (ramp >= 105) ramp = 209 - ramp;
		level += ramp >> ((r[0xbd] & 0x80) ? 2 : 4);
	}
	result = level < 512 ? (card->sine[phase] * card->level[level]) / 32768 : 0;
	op->previous = op->last;
	op->last = result;
	return result;
}

static
void sample (pc_adlib_t *card)
{
	opl_t *opl = &card->opl;
	int sum = 0;
	unsigned ch;

	opl->samples++;
	opl->noise = (opl->noise >> 1) ^ ((opl->noise & 1) ? 0x400181U : 0);
	for (ch = 0; ch < 9; ch++) {
		unsigned slot = slots[ch];
		operator_t *mod = &opl->op[slot];
		unsigned control = opl->reg[0xc0 + ch];
		unsigned feedback = (control >> 1) & 7;
		int offset = feedback ? (mod->last + mod->previous) / (1 << (10 - feedback)) : 0;
		int a = oscillator (card, ch, slot, offset);
		int additive = (control & 1) || (ch >= 7 && (opl->reg[0xbd] & 0x20));

		if (additive) sum += a;
		sum += oscillator (card, ch, slot + 3, additive ? 0 : a / 2);
	}
	if (sum < -32768) sum = -32768;
	if (sum > 32767) sum = 32767;
	card->buf[card->count++] = (uint16_t) sum;
	if (card->count == 512) flush (card);
}

void pc_adlib_clock (pc_adlib_t *card, unsigned long ticks)
{
	opl_t *opl = &card->opl;
	unsigned i;

	for (i = 0; i < 2; i++) {
		unsigned flag = 0x40 >> i;
		if (!opl->timer[i]) continue;
		if (ticks < opl->timer[i]) {
			opl->timer[i] -= ticks;
		}
		else {
			unsigned period = timer_period (opl, i);
			if (!(opl->reg[4] & flag)) opl->status |= flag;
			opl->timer[i] = period - (ticks - opl->timer[i]) % period;
		}
	}
	while (ticks >= 24 - opl->clocks) {
		ticks -= 24 - opl->clocks;
		opl->clocks = 0;
		sample (card);
	}
	opl->clocks += ticks;
}
