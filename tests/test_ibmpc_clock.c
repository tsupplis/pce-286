/* Real-time pacing: guest clock against host clock, with and without boot turbo.
 * Expected times follow from the PIT rate and the documented 1/16 repayment. */
#include "arch/ibmpc/main.h"
#include "arch/ibmpc/ibmpc.h"

#include <stdio.h>
#include <time.h>

static unsigned checks, failures;

static
void check (const char *name, int ok, double got)
{
	checks += 1;
	if (!ok) {
		printf ("FAIL %s: got=%.3f\n", name, got);
		failures += 1;
	}
}

/* A machine whose CPU halts at once. turbo < 0 leaves boot_turbo unset. */
static
ibmpc_t *machine (long turbo)
{
	ini_sct_t *cfg;
	ibmpc_t   *pc;

	cfg = ini_sct_new (NULL);
	if (cfg == NULL) {
		return (NULL);
	}
	ini_set_str (cfg, "system.model", "5160");
	ini_set_uint32 (cfg, "system.patch_bios_init", 0);
	ini_set_uint32 (cfg, "system.patch_bios_int19", 0);
	if (turbo >= 0) {
		ini_set_uint32 (cfg, "system.boot_turbo", turbo);
	}
	ini_set_str (cfg, "cpu.model", "8088");
	ini_set_uint32 (cfg, "cpu.speed", 1);
	ini_set_uint32 (cfg, "ram.address", 0);
	ini_set_uint32 (cfg, "ram.size", 640 * 1024UL);
	ini_set_uint32 (cfg, "rom.address", 0xf0000);
	ini_set_uint32 (cfg, "rom.size", 0x10000);
	ini_set_uint32 (cfg, "rom.default", 0xf4);
	ini_set_str (cfg, "terminal.driver", "null");
	ini_set_str (cfg, "video.device", "cga");

	pc = pc_new (cfg);
	if (pc == NULL) {
		ini_sct_del (cfg);
	}
	return (pc);
}

/* Run the guest for the given guest time. Return the host seconds used. */
static
double run (ibmpc_t *pc, double seconds)
{
	struct timespec t0, t1;
	unsigned long   end;

	end = pc_get_clock2 (pc) + (unsigned long) (seconds * PCE_IBMPC_CLK2);

	clock_gettime (CLOCK_MONOTONIC, &t0);
	while (pc_get_clock2 (pc) < end) {
		pc_clock (pc, 4);
	}
	clock_gettime (CLOCK_MONOTONIC, &t1);

	return ((t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9);
}

static
void test_disabled (const char *name, long turbo)
{
	ibmpc_t *pc;
	double  t;

	pc = machine (turbo);
	if (pc == NULL) {
		check ("machine without turbo", 0, 0);
		return;
	}
	pc_reset (pc);
	pc_clock_discontinuity (pc);
	t = run (pc, 0.5);
	check (name, t > 0.45, t);
	pc_del (pc);
}

static
void test_enabled (void)
{
	ibmpc_t *pc;
	double  t;

	pc = machine (1);
	if (pc == NULL) {
		check ("machine with turbo", 0, 0);
		return;
	}
	pc_reset (pc);
	pc_clock_discontinuity (pc);

	t = run (pc, 1.0);
	check ("turbo window outruns the host clock", t < 0.5, t);

	/* About one second is owed: 0.8 s of guest time takes 0.85 s. */
	run (pc, 0.05);
	t = run (pc, 0.8);
	check ("lead is repaid after the window", t > 0.83, t);

	/* A machine reset is another boot. */
	pc_reset (pc);
	t = run (pc, 1.0);
	check ("machine reset starts a new window", t < 0.5, t);
	pc_del (pc);
}

/* A lead of 1/16 s is gone after one guest second. */
static
void test_repaid (void)
{
	ibmpc_t *pc;
	double  t;

	pc = machine (0);
	if (pc == NULL) {
		check ("machine for repayment", 0, 0);
		return;
	}
	pc_reset (pc);
	pc_clock_discontinuity (pc);
	pc->clock_lead = PCE_IBMPC_CLK2 / 16;
	t = run (pc, 1.1);
	check ("repayment returns guest to host time", t > 1.14, t);
	check ("repayment ends", pc->clock_lead == 0, pc->clock_lead);
	pc_del (pc);
}

static
void test_limit (void)
{
	ibmpc_t *pc;

	pc = machine (600);
	check ("600 seconds is accepted", pc != NULL, 0);
	if (pc != NULL) {
		pc_del (pc);
	}
	pc = machine (601);
	check ("more than 600 seconds is rejected", pc == NULL, 0);
	if (pc != NULL) {
		pc_del (pc);
	}
}

int main (void)
{
	test_disabled ("default keeps real-time pacing", -1);
	test_disabled ("zero keeps real-time pacing", 0);
	test_enabled();
	test_repaid();
	test_limit();

	printf ("IBM PC clock: %u checks, %u failures\n", checks, failures);
	return (failures != 0);
}
