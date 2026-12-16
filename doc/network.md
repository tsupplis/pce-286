# NE2000 Ethernet for DOS and ELKS

Start with a working [XT](ibmxt-config.md) or [AT](ibmat-config.md).
Choose one connection per guest, then follow the instructions for
[ELKS](#elks-on-an-ibm-at) or [DOS with mTCP](#install-the-dos-packet-driver).

Omit the `ethernet` section to disable the NE2000. The default
[guest message restrictions](messages.md#ibm-pc-guest-permissions) leave
a configured card operational. The host chooses the backend at startup.

| Goal | PCE driver | Guest setup |
|---|---|---|
| Link two PCE guests on the same Mac or Linux host | [UDP](#two-dos-guests-on-one-host) | One static IP per guest |
| Connect to the Mac or use outbound NAT | [vmnet](#macos-vmnet) (experimental) | DHCP |
| Exchange files with a Linux host | [TAP](#linux-host-and-dos-guest) | Static IP or [DHCP](#dhcp) |
| Check card detection without a network | `loopback` | Check the driver reports the expected MAC |

The UDP link connects guests over `127.0.0.1`. The host itself has no
IP address on that link. To reach the host, use vmnet on macOS or TAP
on Linux. PCE leaves DHCP, NAT and DNS to the network.

## ELKS on an IBM AT

ELKS 0.9.2 includes the `ne0` driver and the `ktcp` network stack. Skip the
DOS packet driver and mTCP steps. This example connects two ELKS guests
on one host using PCE's UDP link. No host routing or DHCP server is needed.

### Set up the two guests

Make two writable copies of your 1.44 MB ELKS boot floppy. Use a separate
[AT configuration](ibmat-config.md) for each guest. Set `boot = 0` in
`system`, `floppy0_type = 4` in `cmos` and `drive0_rpm = 300` in `fdc`.
Point the drive 0 `disk` section at the corresponding copy. The test used
an AMI BIOS, an 80286, 640 KiB of base RAM and 1 MiB of extended RAM.

Add this top-level section to the **server** configuration.

```ini
ethernet {
    device  = "ne2000"
    address = 0x300
    irq     = 5
    mac     = "02:50:43:45:00:01"
    driver  = "udp:local=5101:remote=5102"
}
```

Use the same section on the **client** with `mac = "02:50:43:45:00:02"`
and `driver = "udp:local=5102:remote=5101"`. Use any two free UDP ports
as long as each guest's remote port matches the other guest's local port.

### Enable networking in ELKS

Edit `/bootopts` on each floppy copy. Replace the commented examples with
these settings on the server. On the client change only `LOCALIP` to
`192.0.2.2`. Keep the whole file within its 1,023-byte limit.

```text
LOCALIP=192.0.2.1
GATEWAY=0.0.0.0
NETMASK=255.255.255.0
ne0=5,0x300
net=ne0
```

`ne0` takes the IRQ first and the I/O address second. Both must match
PCE. `net=ne0` tells `/etc/rc.sys` to run `net start ne0` at boot.
`LOCALIP` selects static addressing. Leave it unset only on a network
that provides DHCP.

In `/etc/net.cfg`, replace `netstart="telnetd ftpd"` with
`netstart="httpd"` on the server and `netstart=""` on the client.
This starts only the web server for the test. For ping alone, use
`netstart=""` on both.

### Verify the link

Boot the server first. Check that `ifconfig` shows `ne0` at `192.0.2.1`
and `netstat` shows port 80 in the `LISTEN` state. Boot the client and run

```sh
ifconfig
ping -c 3 192.0.2.1
urlget http://192.0.2.1/ > /tmp/page
cat /tmp/page
```

Expect the client address `192.0.2.2`, three replies and the server's
`/var/www/index.html`. The stock page contains `Welcome to ELKS`.
For a byte check, compare `md5sum /tmp/page` on the client with
`md5sum /var/www/index.html` on the server.

If the card is detected but ping times out, check `netstat` for ARP
requests and replies. Check that the MAC addresses differ, both guests
use the same subnet and the UDP ports are reversed. Older PCE builds
cleared the card's station address when ELKS opened the interface,
which prevented unicast replies from reaching the guest.

## Install the DOS packet driver

PCE emulates the card. DOS loads a resident packet driver. Each mTCP
application uses that driver and reads the file named by `MTCPCFG`.

The examples use `C:\NET` on a writable DOS disk. Choose the correct
`NE2000.COM` for the machine. Both drivers have the same filename.

| Machine | Tested packet driver | Where to get it |
|---|---|---|
| IBM 5160 with 8088, 8086, V20, V30 or µPD9002 | NE2000 8-bit mod 11.4.3 | [ISA 8-bit driver](https://github.com/skiselev/isa8_eth/tree/main/software/driver) |
| IBM 5170 with 80286 | Crynwr NE2000 11.4.3 | [images/tcp.img](../images/tcp.img) |

Copy the [mTCP](https://www.brutman.com/mTCP/mTCP.html) programs you want
into the same directory. The examples use the January 2025 release.
`tcp.img` contains `DHCP.EXE` and `HTGET.EXE`. Get `SPDTEST.EXE` for the
two-guest test from the full mTCP package.

**XT** — Create `C:\NET` and copy in the 8-bit driver and your mTCP
programs using media your XT can read.

**AT** — To use the supplied 1.2 MB floppy as a data disk, boot DOS from
`C:` first. Insert a copy of `tcp.img` in a compatible drive. With the
floppy in `A:`, run these commands once.

```bat
MD C:\NET
COPY A:\NE2000.COM C:\NET
COPY A:\DHCP.EXE C:\NET
COPY A:\HTGET.EXE C:\NET
```

Booting directly from `tcp.img` runs the [automated Linux test](testing.md#dos-network-test)
and exits PCE. Keep the master image unchanged.

## Match the card and DOS settings

Add **one** top-level `ethernet` block to [pce-ibmpc.cfg](../src/arch/ibmpc/pce-ibmpc.cfg.in)
or your own file passed to `pce-ibmpc -c`, alongside `cpu` and `video`.
Omit it to disable Ethernet. For a card-only
check, `ethernet {}` selects loopback at `0x300`, IRQ 5. Loopback returns
eligible frames to the same card. It has no peer to answer DHCP or HTTP.

For any of the networks below, put these lines in `C:\AUTOEXEC.BAT` or run
them once at the DOS prompt after boot.

```bat
SET MTCPCFG=C:\NET\MTCP.CFG
C:\NET\NE2000.COM 0x60 5 0x300
```

| Driver argument | Must match |
|---|---|
| `0x60` | `PACKETINT 0x60` in `MTCP.CFG`. This is a DOS software interrupt. |
| `5` | `irq = 5` in PCE. This is the card's hardware IRQ. |
| `0x300` | `address = 0x300` in PCE. The card occupies ports `300h–31Fh`. |

**XT with a native hard disk controller:** `hdc {}` normally occupies IRQ 5.
If IRQ 3 is free, change the card to `irq = 3` and use
`NE2000 0x60 3 0x300`. Check COM2 and the serial mouse first. Keep
`PACKETINT 0x60` unchanged. The XT example below uses PCEX without `hdc`.

Check the `NE2000:` line in PCE's startup log against the DOS driver banner.
Both should show the same address, IRQ and MAC. Run the mTCP examples from
`C:\NET`.

## Two DOS guests on one host

Use separate writable disks. The following pair was tested on macOS with
an 8088 XT receiving from a 286 AT. Either guest can use the other machine
type with its matching packet driver. Keep the MAC and IP addresses distinct
and swap the UDP port numbers between the two PCE configurations.

### Guest 1 receiver

Add to the first PCE configuration.

```ini
ethernet {
    device  = "ne2000"
    address = 0x300
    irq     = 5
    mac     = "02:50:43:45:00:01"
    driver  = "udp:local=5101:remote=5102"
}
```

Save as `C:\NET\MTCP.CFG` in guest 1.

```text
PACKETINT 0x60
HOSTNAME PCE1
MTU 1500
IPADDR 192.0.2.1
NETMASK 255.255.255.252
```

### Guest 2 sender

Add to the second PCE configuration.

```ini
ethernet {
    device  = "ne2000"
    address = 0x300
    irq     = 5
    mac     = "02:50:43:45:00:02"
    driver  = "udp:local=5102:remote=5101"
}
```

Save as `C:\NET\MTCP.CFG` in guest 2.

```text
PACKETINT 0x60
HOSTNAME PCE2
MTU 1500
IPADDR 192.0.2.2
NETMASK 255.255.255.252
```

### Check the link

Boot both guests and load their packet drivers. Skip DHCP. The two guests
share a subnet and need no gateway or name server. In guest 1, run

```bat
C:\NET\SPDTEST -listen 2000 -receive
```

While guest 1 is listening, run this in guest 2.

```bat
C:\NET\SPDTEST -target 192.0.2.1 2000 -send -mb 1
```

Expect `Received: 1048576` on guest 1 and `Bytes sent: 1048576` on guest 2.
TCP port 2000 belongs to the DOS applications. UDP ports 5101 and 5102
belong to the host. A DOS prompt with only the packet driver loaded
does not run a TCP/IP service.

## macOS vmnet

This experimental backend uses Apple's [vmnet framework](https://developer.apple.com/documentation/vmnet).
Run `./autogen.sh` after updating a source checkout, add `--enable-vmnet`
to your usual `./configure` options and rebuild. The default build omits
vmnet. The Linux `--enable-tun` switch is independent.

Choose **one** of these lines inside the guest's `ethernet` section.
Leave out `mac`. PCE uses the address assigned by macOS for the card's
station PROM. The address and lease can change on restart.

```ini
ethernet {
    driver = "vmnet:mode=host"      # Mac and other host-mode guests
    # driver = "vmnet:mode=shared"  # Mac and outbound Internet via NAT
}
```

The program needs permission to open a vmnet interface. A regular unsigned
build can compile and still fail at startup. Apple controls the
`com.apple.vm.networking` entitlement. PCE installs no privileged helper
and never falls back to another network. Error 1001 is a generic framework
failure. Check the build's access to vmnet before troubleshooting DOS.

Once PCE logs the assigned MAC on its `NE2000:` line, load the matching
packet driver and follow the [DHCP steps](#dhcp). Use the lease provided
by macOS. The static addresses in the Linux example belong to a different
network. To verify a transfer, serve a file on the Mac's vmnet address
and use that address in the `HTGET` command below.

`make check-ne2000-vmnet` tests the adapter against a simulated interface.
Live DHCP and host transfers still need verification on a Mac with access.

## Linux host and DOS guest

This example uses an isolated TAP interface. The Linux host owns
`192.0.2.1` and the DOS guest owns `192.0.2.2`. Choose an unused interface
name and subnet. From the account that will run PCE, prepare the interface.

```sh
sudo ip tuntap add dev pcetest0 mode tap user "$(id -u)"
sudo ip addr add 192.0.2.1/30 dev pcetest0
sudo ip link set pcetest0 up
```

Run PCE as the interface owner. Use this block in the guest configuration
in place of any UDP or loopback block.

```ini
ethernet {
    device  = "ne2000"
    address = 0x300
    irq     = 5
    mac     = "02:50:43:45:00:02"
    driver  = "tap:if=pcetest0"
}
```

For static addressing use the [guest 2 configuration](#guest-2-sender)
for `C:\NET\MTCP.CFG`. No DHCP server is needed. To try a download, serve
a single test file from a temporary directory on Linux.

```sh
share=$(mktemp -d)
printf 'Hello from Linux\r\n' > "$share/hello.txt"
python3 -m http.server 8080 --bind 192.0.2.1 --directory "$share"
```

In DOS, with the packet driver loaded, run

```bat
C:
CD \NET
HTGET -o HELLO.TXT http://192.0.2.1:8080/hello.txt
TYPE HELLO.TXT
```

Expect `Hello from Linux`. Stop the server with Ctrl+C. After PCE exits,
remove the test interface if you created it for this session.

```sh
sudo ip tuntap del dev pcetest0 mode tap
```

## DHCP

macOS supplies DHCP in both vmnet modes. Linux TAP requires a DHCP
server for this option. For the isolated TAP example only, configure
that server to offer `192.0.2.2/30`.
Start with a writable `C:\NET\MTCP.CFG` containing

```text
PACKETINT 0x60
HOSTNAME PCEAT
MTU 1500
DHCP_LEASE_THRESHOLD 180
```

After loading the packet driver, run

```bat
C:\NET\DHCP -retries 2 -timeout 8
TYPE C:\NET\MTCP.CFG
```

Check the assigned `IPADDR` and `NETMASK`. DHCP writes the lease into the
file. To switch back to static addresses, replace the file with the static
example. The [automated mTCP test](testing.md#dos-network-test) provides
its own HTTP server and expects a separately configured DHCP service.

## Troubleshooting

| Symptom | Check |
|---|---|
| PCE rejects the address or IRQ | Choose 32 free ports starting on a `0x20` boundary from `0x200` through `0x3E0` and a free IRQ. Update both PCE and the DOS command. |
| Driver fails to detect the card | Check the XT versus AT driver, the PCE startup log and the DOS command. |
| mTCP cannot find the driver | Run `ECHO %MTCPCFG%` and check the file it names and the `PACKETINT` value. Load the driver once per boot. |
| UDP bind fails or a guest times out | Use two free, distinct host ports. Swap local and remote on the peer. Check both guests are running and the receiver is listening. |
| TAP fails to open | Check `/dev/net/tun`, the interface name, its owner and whether another process is using it. |
| Backend unavailable | Check the [build options and network tests](../README.md#ethernet-build-and-tests). Enable the requested driver and rebuild. |
