/* Ethernet frame transport. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef PCE_DRIVERS_NET_H
#define PCE_DRIVERS_NET_H 1

/* One frame per call, without preamble or FCS. Both callbacks run on the
 * emulator thread, must not block and borrow the buffer only for the call.
 * send returns zero on success. recv returns the length or zero if empty.
 * Pass one extra byte beyond the maximum frame length to recv so a
 * truncated datagram cannot be mistaken for a valid maximum-size frame.
 * recv and close may be NULL for an in-memory loopback. The owner calls
 * close once after disconnecting the controller. Zero-initialize before
 * open. If the transport assigns a MAC, it owns the string until close. */
typedef struct {
	void *ext;
	int (*send) (void *ext, const unsigned char *data, unsigned len);
	unsigned (*recv) (void *ext, unsigned char *data, unsigned size);
	void (*close) (void *ext);
	const char *mac;
} net_drv_t;

int net_tap_open (net_drv_t *drv, const char *options);
int net_udp_open (net_drv_t *drv, const char *options);
int net_vmnet_open (net_drv_t *drv, const char *options);

#endif
