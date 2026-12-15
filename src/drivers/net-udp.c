/* Point-to-point Ethernet over localhost UDP.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <config.h>

#include <drivers/net.h>
#include <drivers/options.h>
#include <lib/log.h>

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

static
void udp_close (void *ext)
{
	int *fd = ext;

	close (*fd);
	free (fd);
}

static
int udp_send (void *ext, const unsigned char *data, unsigned len)
{
	int fd = *(int *) ext;
	ssize_t n = send (fd, data, len, 0);

	/* An asynchronous refusal reports an earlier datagram sent while
	 * the other emulator was offline. Retry this frame at most once. */
	if (n < 0 && errno == ECONNREFUSED) n = send (fd, data, len, 0);
	return (n != (ssize_t) len);
}

static
unsigned udp_recv (void *ext, unsigned char *data, unsigned size)
{
	int fd = *(int *) ext;
	ssize_t n = recv (fd, data, size, 0);

	/* The caller provides one spare byte to detect oversized datagrams. */
	if (n < 60 || n >= (ssize_t) size) return (0);
	return (n);
}

int net_udp_open (net_drv_t *drv, const char *options)
{
	unsigned long local, remote;
	struct sockaddr_in addr;
	int *fd, flags;

	local = drv_get_option_uint (options, "local", 0);
	remote = drv_get_option_uint (options, "remote", 0);
	if (!local || !remote || local > 65535 || remote > 65535 || local == remote) {
		pce_log (MSG_ERR, "*** Ethernet UDP requires distinct local and remote ports (1-65535)\n");
		return (1);
	}

	fd = malloc (sizeof (*fd));
	if (fd == NULL) return (1);
	*fd = socket (AF_INET, SOCK_DGRAM, 0);
	if (*fd == -1) {
		pce_log (MSG_ERR, "*** Ethernet UDP socket failed (%s)\n", strerror (errno));
		free (fd);
		return (1);
	}
	flags = fcntl (*fd, F_GETFL);
	if (flags == -1 || fcntl (*fd, F_SETFL, flags | O_NONBLOCK) == -1
		|| fcntl (*fd, F_SETFD, FD_CLOEXEC) == -1) {
		pce_log (MSG_ERR, "*** Ethernet UDP socket setup failed (%s)\n", strerror (errno));
		udp_close (fd);
		return (1);
	}

	memset (&addr, 0, sizeof (addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
	addr.sin_port = htons (local);
	if (bind (*fd, (struct sockaddr *) &addr, sizeof (addr)) == -1) {
		pce_log (MSG_ERR, "*** Ethernet UDP bind to 127.0.0.1:%lu failed (%s)\n",
			local, strerror (errno));
		udp_close (fd);
		return (1);
	}

	/* A connected datagram socket accepts only the configured peer.
	 * The peer can start later or reopen its port after a restart. */
	addr.sin_port = htons (remote);
	if (connect (*fd, (struct sockaddr *) &addr, sizeof (addr)) == -1) {
		pce_log (MSG_ERR, "*** Ethernet UDP connect to 127.0.0.1:%lu failed (%s)\n",
			remote, strerror (errno));
		udp_close (fd);
		return (1);
	}
	drv->ext = fd;
	drv->send = udp_send;
	drv->recv = udp_recv;
	drv->close = udp_close;
	return (0);
}
