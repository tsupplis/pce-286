/*****************************************************************************
 * pce                                                                       *
 *****************************************************************************/

/*****************************************************************************
 * File name:   src/arch/ibmpc/msg.c                                         *
 * Created:     2004-09-25 by Hampa Hug <hampa@hampa.ch>                     *
 * Copyright:   (C) 2004-2024 Hampa Hug <hampa@hampa.ch>                     *
 *****************************************************************************/

/*****************************************************************************
 * This program is free software. You can redistribute it and / or modify it *
 * under the terms of the GNU General Public License version 2 as  published *
 * by the Free Software Foundation.                                          *
 *                                                                           *
 * This program is distributed in the hope  that  it  will  be  useful,  but *
 * WITHOUT  ANY   WARRANTY,   without   even   the   implied   warranty   of *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General *
 * Public License for more details.                                          *
 *****************************************************************************/


#include "main.h"
#include "ibmpc.h"

#include <string.h>

#include <devices/cassette.h>

#include <drivers/block/block.h>
#include <drivers/block/blkraw.h>

#include <lib/log.h>
#include <lib/monitor.h>
#include <lib/msg.h>
#include <lib/msgdsk.h>
#include <lib/sysdep.h>


extern monitor_t par_mon;


typedef struct {
	const char *msg;

	int (*set_msg) (ibmpc_t *pc, const char *msg, const char *val);
	int guest; /* handler accepts no host paths or driver specifications */
} pc_msg_list_t;


static
int pc_set_msg_emu_config_save (ibmpc_t *pc, const char *msg, const char *val)
{
	if (ini_write (val, pc->cfg)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_cpu_model (ibmpc_t *pc, const char *msg, const char *val)
{
	if (pc_set_cpu_model (pc, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_cpu_speed (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned f;

	if (msg_get_uint (val, &f)) {
		return (1);
	}

	pc_set_speed (pc, f);

	return (0);
}

static
int pc_set_msg_emu_cpu_speed_step (ibmpc_t *pc, const char *msg, const char *val)
{
	int v;

	if (msg_get_sint (val, &v)) {
		return (1);
	}

	v += (int) pc->speed_current;

	if (v <= 0) {
		v = 1;
	}

	pc_set_speed (pc, v);

	return (0);
}

static
int pc_set_msg_emu_disk_boot (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned v;

	if (msg_get_uint (val, &v)) {
		return (1);
	}

	pc->bootdrive = v;

	return (0);
}

static
int pc_set_msg_emu_exit (ibmpc_t *pc, const char *msg, const char *val)
{
	pc->brk = PCE_BRK_ABORT;
	mon_set_terminate (&par_mon, 1);
	return (0);
}

static
int pc_set_msg_emu_fdc_accurate (ibmpc_t *pc, const char *msg, const char *val)
{
	int v;

	if (msg_get_bool (val, &v)) {
		return (1);
	}

	if (pc->fdc != NULL) {
		pce_log (MSG_INF, "%s the FDC accurate mode\n",
			v ? "Enabling" : "Disabling"
		);

		e8272_set_accuracy (&pc->fdc->e8272, v);
	}

	return (0);
}

static
int pc_set_msg_emu_fdc_verbose (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned v;

	if (msg_get_uint (val, &v)) {
		return (1);
	}

	if (pc->fdc != NULL) {
		pce_log (MSG_INF, "FDC verbosity level %u\n", v);

		e8272_set_verbose (&pc->fdc->e8272, v);
	}

	return (0);
}

static
int pc_set_msg_emu_par1_file (ibmpc_t *pc, const char *msg, const char *val)
{
	if (pc_set_parport_file (pc, 0, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_par2_file (ibmpc_t *pc, const char *msg, const char *val)
{
	if (pc_set_parport_file (pc, 1, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_par3_file (ibmpc_t *pc, const char *msg, const char *val)
{
	if (pc_set_parport_file (pc, 2, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_parport_driver (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned idx;

	if (msg_get_prefix_uint (&val, &idx, ":", " \t")) {
		return (1);
	}

	if (pc_set_parport_driver (pc, idx, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_parport_file (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned idx;

	if (msg_get_prefix_uint (&val, &idx, ":", " \t")) {
		return (1);
	}

	if (pc_set_parport_file (pc, idx, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_pause (ibmpc_t *pc, const char *msg, const char *val)
{
	int v;

	if (msg_get_bool (val, &v)) {
		return (1);
	}

	pc->pause = v;

	pc_clock_discontinuity (pc);

	return (0);
}

static
int pc_set_msg_emu_pause_toggle (ibmpc_t *pc, const char *msg, const char *val)
{
	pc->pause = !pc->pause;

	pc_clock_discontinuity (pc);

	return (0);
}

static
int pc_set_msg_emu_reset (ibmpc_t *pc, const char *msg, const char *val)
{
	pc_reset (pc);
	return (0);
}

static
int pc_set_msg_emu_serport_driver (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned idx;

	if (msg_get_prefix_uint (&val, &idx, ":", " \t")) {
		return (1);
	}

	if (pc_set_serport_driver (pc, idx, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_serport_file (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned idx;

	if (msg_get_prefix_uint (&val, &idx, ":", " \t")) {
		return (1);
	}

	if (pc_set_serport_file (pc, idx, val)) {
		return (1);
	}

	return (0);
}

static
int pc_set_msg_emu_stop (ibmpc_t *pc, const char *msg, const char *val)
{
	pc->brk = PCE_BRK_STOP;
	return (0);
}


static pc_msg_list_t set_msg_list[] = {
	{ "emu.config.save", pc_set_msg_emu_config_save, 0 },
	{ "emu.cpu.model", pc_set_msg_emu_cpu_model, 1 },
	{ "emu.cpu.speed", pc_set_msg_emu_cpu_speed, 1 },
	{ "emu.cpu.speed.step", pc_set_msg_emu_cpu_speed_step, 1 },
	{ "emu.disk.boot", pc_set_msg_emu_disk_boot, 1 },
	{ "emu.exit", pc_set_msg_emu_exit, 1 },
	{ "emu.fdc.accurate", pc_set_msg_emu_fdc_accurate, 1 },
	{ "emu.fdc.verbose", pc_set_msg_emu_fdc_verbose, 1 },
	{ "emu.par1.file", pc_set_msg_emu_par1_file, 0 },
	{ "emu.par2.file", pc_set_msg_emu_par2_file, 0 },
	{ "emu.par3.file", pc_set_msg_emu_par3_file, 0 },
	{ "emu.parport.driver", pc_set_msg_emu_parport_driver, 0 },
	{ "emu.parport.file", pc_set_msg_emu_parport_file, 0 },
	{ "emu.pause", pc_set_msg_emu_pause, 1 },
	{ "emu.pause.toggle", pc_set_msg_emu_pause_toggle, 1 },
	{ "emu.reset", pc_set_msg_emu_reset, 1 },
	{ "emu.serport.driver", pc_set_msg_emu_serport_driver, 0 },
	{ "emu.serport.file", pc_set_msg_emu_serport_file, 0 },
	{ "emu.stop", pc_set_msg_emu_stop, 1 },
	{ NULL, NULL, 0 }
};


/* Only floppy slots may be changed by guest software. A controller may
 * bind a fixed disk to a nonstandard low ID, so check the bindings too. */
static
int pc_guest_floppy (ibmpc_t *pc, unsigned id)
{
	unsigned i;
	disk_t   *disk;

	if ((id >= pc->fd_cnt) || (id >= 4)) return (0);
	disk = dsks_get_disk (pc->dsk, id);
	for (i = 0; i < 2; i++) {
		if (pc->hdc && (pc->hdc->drv[i].drive == id)) return (0);
		if (disk && pc->wd1003 && (pc->wd1003->disk[i] == disk)) return (0);
	}
	return (1);
}

/* Open the replacement before touching the current medium. Raw images
 * retain the checked stream for their entire lifetime. */
static
int pc_guest_insert (ibmpc_t *pc, unsigned id, const char *name)
{
	int      ro;
	unsigned i;
	FILE     *fp;
	disk_t   *disk, *old;
	uint64_t size;

	fp = pce_guest_image (pc->guest.storage, name, &ro);
	if (fp == NULL) return (1);

	if (dsk_get_filesize (fp, &size) || (size % 512) ||
	    (size > 2880UL * 1024) || ((disk = dsk_img_open_fp (fp, 0, ro)) == NULL)) {
		fclose (fp);
		return (1);
	}

	dsk_set_drive (disk, id);
	dsk_set_fname (disk, name);
	/* Replace in place so allocation failure cannot eject the old floppy. */
	for (i = 0; i < pc->dsk->cnt; i++) {
		old = pc->dsk->dsk[i];
		if (dsk_get_drive (old) == id) {
			pc->dsk->dsk[i] = disk;
			dsk_del (old);
			return (0);
		}
	}
	if (dsks_add_disk (pc->dsk, disk)) {
		dsk_del (disk);
		return (1);
	}
	return (0);
}

static
int pc_guest_disk_msg (ibmpc_t *pc, const char *msg, const char *val)
{
	unsigned id;

	id = pc->guest_disk_id;
	if (!pc->guest.mount || (pc->guest.storage == NULL)) return (1);
	if (msg_is_message ("disk.id", msg) || msg_is_message ("disk.eject", msg)) {
		if (msg_dsk_get_disk_id (val, &id)) return (1);
	}
	if (!pc_guest_floppy (pc, id)) return (1);

	if (msg_is_message ("disk.id", msg)) {
		pc->guest_disk_id = id;
		return (0);
	}
	if (msg_is_message ("disk.insert", msg)) {
		if (pc_guest_insert (pc, id, val)) return (1);
	}
	else if (msg_is_message ("disk.eject", msg)) {
		if (msg_dsk_emu_disk_eject ("", pc->dsk, &id)) return (1);
		pc->guest_disk_id = id;
	}
	else {
		return (1);
	}

	if (pc->fdc) dev_fdc_media_changed (pc->fdc, id);
	return (0);
}

/* Both guest ABIs enter here. Never fall through to the monitor's generic
 * dispatcher, which accepts search paths, driver strings and new devices. */
int pc_set_guest_msg (ibmpc_t *pc, const char *msg, const char *val)
{
	pc_msg_list_t *lst;
	FILE          *fp;
	int           save, r;

	save = msg_is_message ("emu.config.save", msg);
	if (save || (strcmp (msg, "term.screenshot") == 0)) {
		if (!pc->guest.write || (pc->guest.files == NULL)) return (1);
		if (save ? !pc->guest_config_local : (pc->trm == NULL)) return (1);
		fp = pce_guest_output (pc->guest.files, val);
		if (fp == NULL) return (1);
		r = save ? ini_write_fp (fp, pc->cfg) : trm_screenshot_fp (pc->trm, fp);
		if (ferror (fp)) r = 1;
		if (fclose (fp)) r = 1;
		return (r);
	}

	for (lst = set_msg_list; lst->msg != NULL; lst++) {
		if (msg_is_message (lst->msg, msg)) {
			if (!pc->guest.control || !lst->guest) return (1);
			return (lst->set_msg (pc, msg, val));
		}
	}
	return (pc_guest_disk_msg (pc, msg, val));
}


int pc_set_msg (ibmpc_t *pc, const char *msg, const char *val)
{
	int           r;
	pc_msg_list_t *lst;

	/* a hack, for debugging only */
	if (pc == NULL) {
		pc = par_pc;
	}

	if (msg == NULL) {
		return (1);
	}

	if (val == NULL) {
		val = "";
	}

	lst = set_msg_list;

	while (lst->msg != NULL) {
		if (msg_is_message (lst->msg, msg)) {
			return (lst->set_msg (pc, msg, val));
		}

		lst += 1;
	}

	if (pc->cas != NULL) {
		if ((r = cas_set_msg (pc->cas, msg, val)) >= 0) {
			return (r);
		}
	}

	if ((r = msg_dsk_set_msg (msg, val, pc->dsk, &pc->disk_id)) >= 0) {
		/* Insert can remove old media even when opening the new image fails.
		 * Explicit notification also handles allocator reuse of disk pointers. */
		if ((pc->fdc != NULL) && (msg_is_message ("disk.insert", msg) ||
			msg_is_message ("disk.eject", msg))) {
			dev_fdc_media_changed (pc->fdc, pc->disk_id);
		}
		return (r);
	}

	if (pc->trm != NULL) {
		r = trm_set_msg_trm (pc->trm, msg, val);

		if (r >= 0) {
			return (r);
		}
	}

	if (pc->video != NULL) {
		r = pce_video_set_msg (pc->video, msg, val);

		if (r >= 0) {
			return (r);
		}
	}

	pce_log (MSG_INF, "unhandled message (\"%s\", \"%s\")\n", msg, val);

	return (1);
}
