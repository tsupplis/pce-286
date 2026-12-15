/* Link the real transport to a simulated vmnet interface. No network access.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <drivers/net.h>
#include <stdio.h>
#include <string.h>
#include <sys/uio.h>
#include <vmnet/vmnet.h>

static unsigned checks, failures;
static unsigned starts, stops;
static operating_modes_t mode;
static vmnet_return_t start_status;
static const char *mac;
static unsigned char frame[2048];
static size_t length;
static int accept_write;
static struct vmnet_interface { int active; } iface;

#define CHECK(expr) do { \
	checks++; \
	if (!(expr)) { \
		fprintf (stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
		failures++; \
	} \
} while (0)

interface_ref vmnet_start_interface (xpc_object_t desc, dispatch_queue_t q,
	vmnet_start_interface_completion_handler_t handler)
{
	xpc_object_t info = xpc_dictionary_create (NULL, NULL, 0);
	vmnet_return_t status = start_status;

	starts++;
	CHECK (!iface.active);
	CHECK (xpc_dictionary_get_uuid (desc, vmnet_interface_id_key) != NULL);
	mode = xpc_dictionary_get_uint64 (desc, vmnet_operation_mode_key);
	iface.active = status == VMNET_SUCCESS;
	if (mac) xpc_dictionary_set_string (info, vmnet_mac_address_key, mac);
	xpc_dictionary_set_uint64 (info, vmnet_max_packet_size_key, sizeof (frame));
	dispatch_async (q, ^{
		handler (status, status == VMNET_SUCCESS ? info : NULL);
		xpc_release (info);
	});
	return (&iface);
}

vmnet_return_t vmnet_stop_interface (interface_ref ref, dispatch_queue_t q,
	vmnet_interface_completion_handler_t handler)
{
	stops++;
	CHECK (ref == &iface && iface.active);
	iface.active = 0;
	dispatch_async (q, ^{ handler (VMNET_SUCCESS); });
	return (VMNET_SUCCESS);
}

vmnet_return_t vmnet_write (interface_ref ref, struct vmpktdesc *pkt, int *count)
{
	CHECK (ref == &iface && iface.active && *count == 1);
	CHECK (pkt->vm_pkt_iovcnt == 1 && pkt->vm_flags == 0);
	CHECK (pkt->vm_pkt_iov->iov_len == pkt->vm_pkt_size);
	if (pkt->vm_pkt_size > sizeof (frame)) return (VMNET_PACKET_TOO_BIG);
	if (!accept_write) *count = 0;
	else {
		length = pkt->vm_pkt_size;
		memcpy (frame, pkt->vm_pkt_iov->iov_base, length);
	}
	return (VMNET_SUCCESS);
}

vmnet_return_t vmnet_read (interface_ref ref, struct vmpktdesc *pkt, int *count)
{
	CHECK (ref == &iface && iface.active && *count == 1);
	CHECK (pkt->vm_pkt_iovcnt == 1 && pkt->vm_flags == 0);
	if (pkt->vm_pkt_size < sizeof (frame) || pkt->vm_pkt_iov->iov_len < sizeof (frame)) {
		return (VMNET_INVALID_ARGUMENT);
	}
	if (!length) *count = 0;
	else {
		memcpy (pkt->vm_pkt_iov->iov_base, frame, length);
		pkt->vm_pkt_size = length;
		length = 0;
	}
	return (VMNET_SUCCESS);
}

int main (void)
{
	net_drv_t drv = { 0 };
	unsigned char tx[1514], rx[1515];
	unsigned i;

	CHECK (net_vmnet_open (&drv, "vmnet:mode=host:mode=shared") != 0);
	CHECK (starts == 0);
	start_status = VMNET_FAILURE;
	CHECK (net_vmnet_open (&drv, "vmnet:mode=host") != 0);
	CHECK (starts == 1 && stops == 0);
	start_status = VMNET_SUCCESS;
	CHECK (net_vmnet_open (&drv, "vmnet:mode=host") != 0); /* Missing MAC */
	CHECK (stops == 1 && drv.close == NULL);

	mac = "02:00:00:00:12:34";
	if (net_vmnet_open (&drv, "vmnet:mode=host")) return (1);
	CHECK (mode == VMNET_HOST_MODE);
	CHECK (drv.mac && !strcmp (drv.mac, mac));
	for (i = 0; i < sizeof (tx); i++) tx[i] = i;
	CHECK (drv.send (drv.ext, tx, 60) != 0); /* Zero packets accepted */
	accept_write = 1;
	CHECK (drv.send (drv.ext, tx, sizeof (tx)) == 0);
	CHECK (drv.recv (drv.ext, rx, sizeof (rx)) == sizeof (tx));
	CHECK (!memcmp (tx, rx, sizeof (tx)));
	CHECK (drv.recv (drv.ext, rx, sizeof (rx)) == 0);
	length = 1515;
	CHECK (drv.recv (drv.ext, rx, sizeof (rx)) == 0);
	length = 13;
	CHECK (drv.recv (drv.ext, rx, sizeof (rx)) == 0);
	length = 42;
	memset (rx, 0xff, sizeof (rx));
	CHECK (drv.recv (drv.ext, rx, sizeof (rx)) == 60);
	CHECK (!memcmp (tx, rx, 42));
	for (i = 42; i < 60 && rx[i] == 0; i++) {}
	CHECK (i == 60 && rx[60] == 0xff);
	drv.close (drv.ext);

	memset (&drv, 0, sizeof (drv));
	if (net_vmnet_open (&drv, "vmnet:mode=shared")) return (1);
	CHECK (mode == VMNET_SHARED_MODE);
	drv.close (drv.ext);
	CHECK (starts == 4 && stops == 3 && !iface.active);
	printf ("vmnet (simulated): %u checks, %u failures\n", checks, failures);
	return (failures != 0);
}
