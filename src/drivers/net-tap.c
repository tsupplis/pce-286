/* Linux TAP Ethernet transport. SPDX-License-Identifier: GPL-2.0-or-later */
#include <config.h>

#include <drivers/net.h>
#include <drivers/options.h>
#include <lib/log.h>
#include <lib/tun.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fcntl.h>
#include <sys/socket.h>
#include <linux/if.h>

static
void net_tap_close (void *ext)
{
	int *fd = ext;

	tun_close (*fd);
	free (fd);
}

static
int net_tap_send (void *ext, const unsigned char *data, unsigned len)
{
	return (tun_set_packet (*(int *) ext, data, len));
}

static
unsigned net_tap_recv (void *ext, unsigned char *data, unsigned size)
{
	unsigned len = size;

	if (size < 60 || tun_get_packet (*(int *) ext, data, &len)) return (0);
	if (len < 14 || len >= size) return (0);

	/* TAP can supply an unpadded frame, e.g. a 42-byte ARP request.
	 * Present the minimum Ethernet length before the NIC appends its FCS. */
	if (len < 60) {
		memset (data + len, 0, 60 - len);
		len = 60;
	}
	return (len);
}

int net_tap_open (net_drv_t *drv, const char *options)
{
	char *name;
	int *fd, flags;

	/* tap_open truncates long names. Require one explicit interface and
	 * reject kernel allocation patterns such as tap%d. */
	name = drv_get_option (options, "if");
	if (!name || !*name || strlen (name) >= IFNAMSIZ || strpbrk (name, "%/: \t\n")) {
		pce_log (MSG_ERR, "*** Ethernet TAP requires an interface name, e.g. tap:if=tap0\n");
		free (name);
		return (1);
	}

	fd = malloc (sizeof (*fd));
	if (fd == NULL) {
		free (name);
		return (1);
	}
	*fd = tap_open (name);
	if (*fd == -1) {
		pce_log (MSG_ERR, "*** Ethernet TAP open %s failed (%s)\n", name, strerror (errno));
		free (name);
		free (fd);
		return (1);
	}
	free (name);

	/* Only the Ethernet endpoint uses nonblocking I/O. Leave the existing
	 * PPP and SLIP descriptors and their polling semantics unchanged. */
	flags = fcntl (*fd, F_GETFL);
	if (flags == -1 || fcntl (*fd, F_SETFL, flags | O_NONBLOCK) == -1
		|| fcntl (*fd, F_SETFD, FD_CLOEXEC) == -1) {
		pce_log (MSG_ERR, "*** Ethernet TAP setup failed (%s)\n", strerror (errno));
		net_tap_close (fd);
		return (1);
	}
	drv->ext = fd;
	drv->send = net_tap_send;
	drv->recv = net_tap_recv;
	drv->close = net_tap_close;
	return (0);
}
