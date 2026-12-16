/* Directory-relative I/O for guest messages and file transfers.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <config.h>
#include <lib/guestfs.h>
#include <lib/log.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef HAVE_FCNTL_H
#include <fcntl.h>
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h>
#endif
#ifdef HAVE_SYS_STAT_H
#include <sys/stat.h>
#endif

#if defined(AT_SYMLINK_NOFOLLOW) && defined(O_NOFOLLOW) && defined(O_DIRECTORY) && \
    defined(O_CLOEXEC) && defined(HAVE_FTRUNCATE)

struct pce_guest_dir_s {
	int fd;
	int readable;
	int writable;
};

static
pce_guest_dir_t *guest_dir_open (const char *path, int readable, int writable)
{
	pce_guest_dir_t *dir;

	if ((path == NULL) || (*path != '/')) return (NULL);

	dir = malloc (sizeof (*dir));
	if (dir == NULL) return (NULL);

	/* The host chooses this directory. Guest names never select a directory. */
	dir->fd = open (path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (dir->fd < 0) {
		free (dir);
		return (NULL);
	}
	dir->readable = readable;
	dir->writable = writable;
	return (dir);
}

static
void guest_dir_close (pce_guest_dir_t *dir)
{
	if (dir == NULL) return;
	close (dir->fd);
	free (dir);
}

static
int guest_regular (const struct stat *st)
{
	return (S_ISREG (st->st_mode) && (st->st_nlink == 1));
}

/* Accept one filename only. Never strip a path or search other directories.
 * Verify the opened file before truncating existing output. */
static
int guest_open (const pce_guest_dir_t *dir, const char *name, int flags)
{
	int         fd;
	struct stat st;

	if ((dir == NULL) || (name == NULL) || !*name) return (-1);
	if (!dir->readable && ((flags & O_ACCMODE) != O_WRONLY)) return (-1);
	if (!dir->writable && ((flags & O_ACCMODE) != O_RDONLY)) return (-1);
	if (strpbrk (name, "/:\\") || !strcmp (name, ".") || !strcmp (name, "..")) {
		return (-1);
	}

	if (fstatat (dir->fd, name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
		if (!guest_regular (&st)) return (-1);
	}
	else {
		if ((errno != ENOENT) || !(flags & O_CREAT)) return (-1);
		flags |= O_EXCL;
	}
	fd = openat (dir->fd, name, flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | O_NOCTTY, 0600);
	if ((fd >= 0) && (fstat (fd, &st) || !guest_regular (&st))) {
		close (fd);
		return (-1);
	}
	return (fd);
}

/* Check the host's primary configuration by file identity. A matching
 * basename alone is insufficient, and no guest read access is needed. */
int pce_guest_dir_contains (const pce_guest_dir_t *dir, const char *host_name)
{
	char        *path, *base;
	struct stat source, entry;
	int         local;

	if ((dir == NULL) || (host_name == NULL)) return (0);
	if ((path = realpath (host_name, NULL)) == NULL) return (0);

	base = strrchr (path, '/');
	local = (base != NULL) && (stat (path, &source) == 0) &&
		(fstatat (dir->fd, base + 1, &entry, AT_SYMLINK_NOFOLLOW) == 0) &&
		guest_regular (&entry) && (entry.st_dev == source.st_dev) &&
		(entry.st_ino == source.st_ino);
	free (path);
	return (local);
}

FILE *pce_guest_input (const pce_guest_dir_t *dir, const char *name)
{
	int  fd;
	FILE *fp;

	fd = guest_open (dir, name, O_RDONLY);
	if (fd < 0) return (NULL);
	fp = fdopen (fd, "rb");
	if (fp == NULL) close (fd);
	return (fp);
}

FILE *pce_guest_output (const pce_guest_dir_t *dir, const char *name)
{
	int  fd;
	FILE *fp;

	fd = guest_open (dir, name, O_WRONLY | O_CREAT);
	if (fd < 0) return (NULL);
	if ((fp = fdopen (fd, "wb")) == NULL) {
		close (fd);
		return (NULL);
	}
	if (ftruncate (fd, 0)) {
		fclose (fp);
		return (NULL);
	}
	return (fp);
}

FILE *pce_guest_image (const pce_guest_dir_t *dir, const char *name, int *ro)
{
	int  fd;
	FILE *fp;

	fd = guest_open (dir, name, O_RDWR);
	*ro = (fd < 0);
	if (*ro) fd = guest_open (dir, name, O_RDONLY);
	if (fd < 0) return (NULL);
	fp = fdopen (fd, *ro ? "rb" : "r+b");
	if (fp == NULL) close (fd);
	return (fp);
}

#else

/* No equivalent directory-relative operations on this build. */
static
pce_guest_dir_t *guest_dir_open (const char *path, int readable, int writable) { return (NULL); }
static
void guest_dir_close (pce_guest_dir_t *dir) {}
int pce_guest_dir_contains (const pce_guest_dir_t *dir, const char *name) { return (0); }
FILE *pce_guest_input (const pce_guest_dir_t *dir, const char *name) { return (NULL); }
FILE *pce_guest_output (const pce_guest_dir_t *dir, const char *name) { return (NULL); }
FILE *pce_guest_image (const pce_guest_dir_t *dir, const char *name, int *ro) { return (NULL); }

#endif

static
pce_guest_dir_t *guest_setup_dir (ini_sct_t *ini, const char *const *keys,
	int readable, int writable)
{
	const char      *path;
	pce_guest_dir_t *dir;

	/* An explicit empty setting takes precedence over older spellings. */
	while ((keys[1] != NULL) && (ini_get_val (ini, *keys, 0) == NULL)) keys++;
	ini_get_string (ini, *keys, &path, NULL);
	if ((path == NULL) || (*path == 0)) return (NULL);

	dir = guest_dir_open (path, readable, writable);
	if (dir == NULL) {
		pce_log (MSG_ERR, "GUEST:    %s unavailable, access disabled (expected an absolute directory)\n", *keys);
	}
	return (dir);
}

void pce_guest_init (pce_guest_t *guest, ini_sct_t *ini, int removable)
{
	static const char *const file_keys[] = {
		"privilege.path", "priviledge.path", NULL
	};
	static const char *const storage_keys[] = {
		"storage.path", "privileged.storage.path", "priviledged.storage.path", NULL
	};

	ini_get_bool (ini, "privileged.read", &guest->read, 0);
	ini_get_bool (ini, "privileged.write", &guest->write, 0);
	ini_get_bool (ini, "privileged.control", &guest->control, 0);
	guest->mount = 0;
	if (removable) {
		ini_get_bool (ini, "privileged.mount", &guest->mount, 0);
	}

	guest->files = NULL;
	guest->storage = NULL;
	if (guest->read || guest->write) {
		guest->files = guest_setup_dir (ini, file_keys, guest->read, guest->write);
	}
	if (guest->mount) {
		/* Once mounted, the disk follows ordinary image write protection. */
		guest->storage = guest_setup_dir (ini, storage_keys, 1, 1);
	}
}

void pce_guest_free (pce_guest_t *guest)
{
	guest_dir_close (guest->files);
	guest_dir_close (guest->storage);
}
