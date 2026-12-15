/* macOS vmnet Ethernet transport.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <config.h>

#include <drivers/net.h>
#include <lib/log.h>

#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <uuid/uuid.h>
#include <vmnet/vmnet.h>

#define VMNET_TIMEOUT (5 * NSEC_PER_SEC)

typedef struct {
	interface_ref iface;
	char          mac[18];
	size_t        capacity;
	unsigned char *buffer;
	int           read_error;
} net_vmnet_t;

static
int net_vmnet_send (void *ext, const unsigned char *data, unsigned len)
{
	net_vmnet_t *net = ext;
	struct iovec iov = { (void *) data, len };
	struct vmpktdesc pkt = { len, &iov, 1, 0 };
	int count = 1;

	if (len < 14 || len > 1514 || len > net->capacity) return (1);
	return (vmnet_write (net->iface, &pkt, &count) != VMNET_SUCCESS || count != 1);
}

static
unsigned net_vmnet_recv (void *ext, unsigned char *data, unsigned size)
{
	net_vmnet_t *net = ext;
	struct iovec iov = { net->buffer, net->capacity };
	struct vmpktdesc pkt = { net->capacity, &iov, 1, 0 };
	int count = 1;
	vmnet_return_t rc;
	size_t len;

	/* vmnet needs a full-size buffer even if the NIC cannot accept
	 * every frame the host can supply. Never deliver a partial frame. */
	rc = vmnet_read (net->iface, &pkt, &count);
	if (rc != VMNET_SUCCESS) {
		if (!net->read_error) pce_log (MSG_ERR, "*** vmnet read failed (%u)\n", rc);
		net->read_error = 1;
		return (0);
	}
	net->read_error = 0;
	len = pkt.vm_pkt_size;
	if (count != 1 || len < 14 || len > 1514 || len >= size || size < 60) return (0);
	memcpy (data, net->buffer, len);
	if (len < 60) {
		memset (data + len, 0, 60 - len);
		len = 60;
	}
	return (len);
}

static
void net_vmnet_close (void *ext)
{
	net_vmnet_t *net = ext;
	dispatch_queue_t q = dispatch_get_global_queue (DISPATCH_QUEUE_PRIORITY_DEFAULT, 0);
	dispatch_group_t done = dispatch_group_create ();
	__block vmnet_return_t result;
	vmnet_return_t rc;

	/* A late callback only owns its result and the entered group. */
	dispatch_group_enter (done);
	rc = vmnet_stop_interface (net->iface, q, ^(vmnet_return_t status) {
		result = status;
		dispatch_group_leave (done);
	});
	if (rc != VMNET_SUCCESS) {
		dispatch_group_leave (done);
		pce_log (MSG_ERR, "*** vmnet stop request failed (%u)\n", rc);
	}
	else if (dispatch_group_wait (done, dispatch_time (DISPATCH_TIME_NOW, VMNET_TIMEOUT))) {
		pce_log (MSG_ERR, "*** vmnet stop timed out\n");
	}
	else if (result != VMNET_SUCCESS) {
		pce_log (MSG_ERR, "*** vmnet stop failed (%u)\n", result);
	}
	dispatch_release (done);
	free (net->buffer);
	free (net);
}

/* Only startup and shutdown wait for Apple callbacks. Keep all packet
 * processing, logging and access to the guest on the emulator thread. */
static
int net_vmnet_start (net_vmnet_t *net, operating_modes_t mode)
{
	dispatch_queue_t q = dispatch_get_global_queue (DISPATCH_QUEUE_PRIORITY_DEFAULT, 0);
	dispatch_group_t done = dispatch_group_create ();
	xpc_object_t desc = xpc_dictionary_create (NULL, NULL, 0);
	__block vmnet_return_t result;
	__block xpc_object_t info = NULL;
	interface_ref iface;
	uuid_t id;
	const char *mac;
	uint64_t capacity;

	uuid_generate_random (id);
	xpc_dictionary_set_uuid (desc, vmnet_interface_id_key, id);
	xpc_dictionary_set_uint64 (desc, vmnet_operation_mode_key, mode);
	dispatch_group_enter (done);
	iface = vmnet_start_interface (desc, q, ^(vmnet_return_t status, xpc_object_t params) {
		result = status;
		if (status == VMNET_SUCCESS && params) info = xpc_retain (params);
		dispatch_group_leave (done);
	});
	xpc_release (desc);
	if (iface == NULL) {
		dispatch_group_leave (done);
		dispatch_release (done);
		pce_log (MSG_ERR, "*** vmnet start request failed\n");
		return (1);
	}
	if (dispatch_group_wait (done, dispatch_time (DISPATCH_TIME_NOW, VMNET_TIMEOUT))) {
		/* Hand a late successful start back to vmnet. Neither closure
		 * references net, which the caller can now free immediately. */
		dispatch_group_notify (done, q, ^{
			if (info) xpc_release (info);
			if (result == VMNET_SUCCESS) {
				vmnet_stop_interface (iface, q, ^(vmnet_return_t rc) { (void) rc; });
			}
		});
		dispatch_release (done);
		pce_log (MSG_ERR, "*** vmnet start timed out\n");
		return (1);
	}
	dispatch_release (done);
	if (result != VMNET_SUCCESS) {
		pce_log (MSG_ERR, "*** vmnet start failed (%u). Check macOS vmnet access.\n", result);
		return (1);
	}
	net->iface = iface;
	if (info == NULL) {
		pce_log (MSG_ERR, "*** vmnet returned no interface parameters\n");
		return (1);
	}
	mac = xpc_dictionary_get_string (info, vmnet_mac_address_key);
	capacity = xpc_dictionary_get_uint64 (info, vmnet_max_packet_size_key);
	if (!mac || strlen (mac) != sizeof (net->mac) - 1 || capacity < 1514 || capacity > 65536) {
		xpc_release (info);
		pce_log (MSG_ERR, "*** invalid vmnet MAC or maximum packet size\n");
		return (1);
	}
	memcpy (net->mac, mac, sizeof (net->mac));
	net->capacity = capacity;
	xpc_release (info);
	net->buffer = malloc (net->capacity);
	return (net->buffer == NULL);
}

int net_vmnet_open (net_drv_t *drv, const char *options)
{
	net_vmnet_t *net;
	operating_modes_t mode;

	if (strcmp (options, "vmnet:mode=host") == 0) mode = VMNET_HOST_MODE;
	else if (strcmp (options, "vmnet:mode=shared") == 0) mode = VMNET_SHARED_MODE;
	else {
		pce_log (MSG_ERR, "*** expected vmnet:mode=host or vmnet:mode=shared\n");
		return (1);
	}

	net = calloc (1, sizeof (*net));
	if (net == NULL) return (1);
	if (net_vmnet_start (net, mode)) {
		if (net->iface) net_vmnet_close (net);
		else free (net);
		return (1);
	}
	drv->ext = net;
	drv->send = net_vmnet_send;
	drv->recv = net_vmnet_recv;
	drv->close = net_vmnet_close;
	drv->mac = net->mac;
	return (0);
}
