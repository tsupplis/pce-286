/* Per-machine permissions for guest messages and file transfers.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef PCE_LIB_GUESTFS_H
#define PCE_LIB_GUESTFS_H 1

#include <stdio.h>
#include <libini/libini.h>

typedef struct pce_guest_dir_s pce_guest_dir_t;

typedef struct {
	int             read, write, mount, control;
	pce_guest_dir_t *files;
	pce_guest_dir_t *storage;
} pce_guest_t;

/* The machine owns the grants until shutdown. Set removable only for a
 * guest interface that supports changing media. NULL directories deny I/O. */
void pce_guest_init (pce_guest_t *guest, ini_sct_t *ini, int removable);
void pce_guest_free (pce_guest_t *guest);

/* Check the host-selected configuration without opening it for guest I/O. */
int pce_guest_dir_contains (const pce_guest_dir_t *dir, const char *host_name);

/* Guest names are single filenames. The caller owns the returned stream.
 * Images use host file permissions, with read-only fallback. */
FILE *pce_guest_input (const pce_guest_dir_t *dir, const char *name);
FILE *pce_guest_output (const pce_guest_dir_t *dir, const char *name);
FILE *pce_guest_image (const pce_guest_dir_t *dir, const char *name, int *ro);

#endif
