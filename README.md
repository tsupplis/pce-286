# PCE-286

PCE-286 extends [PCE](http://www.hampa.ch/pce/), Hampa Hug’s excellent emulator environment.
All credit for PCE goes to Hampa.

## Enhancements to PCE

- IBM PC/AT and 80286: Protected mode and AT hardware support let you boot DOS and OS/2 1.3.
- NEC processors — The V20 and V30 can run 8080 code. The experimental µPD9002 adds Z80 mode.
- [Math coprocessors](doc/numeric-coprocessors.md) — 8087 on PC/XT and 80287 on AT or an XT with a 286 accelerator.
- [AdLib sound](doc/pce-ibmpc.md#optional-devices) — Optional OPL2 FM synthesis and timers on PC/XT and AT, with SDL audio output.
- Memory and video: EEMS bank switching on XT and AT, plus selectable 64, 128 or 256 KiB EGA memory.
- [NE2000 Ethernet](doc/network.md): Link guests over local UDP or connect to the host with Linux TAP or experimental macOS vmnet.
- Guest permissions: IBM PC and sim405 guests need explicit permission to transfer host files or send administrative messages.
- Idle CPU usage: Halted CPUs do less work on the host. `PCEIDLE.COM` lets single-task DOS use this at the prompt.
- [Boot turbo](doc/pce-ibmpc.md#boot-turbo): `boot_turbo = N` runs the first N emulated seconds after power-on or an emulator reset as fast as the host allows. Off by default.

## Guest permissions

**Changed default** — `pce-ibmpc` and `pce-sim405` disable guest administration
messages and host file transfers by default. The host monitor retains its
normal commands. Each grant defaults to `false`. A single `privileged` switch
does not enable access.

- `privileged.control` enables selected runtime messages from `PCEMSG`.
- `privileged.read` and `privileged.write` govern host files in `privilege.path`.
- `privileged.mount` lets IBM PC guests change floppies in `storage.path`
  independently of file permissions.

Host directories must be absolute. Guests supply bare filenames only.
See the [shared rules](doc/messages.md#guest-permissions), [IBM PC examples](doc/messages.md#ibm-pc-guest-permissions)
and [sim405 examples](doc/messages.md#sim405-guest-permissions).

These settings leave attached devices operational. Use read-only or disposable
disk images and omit `ethernet` if you want to run an IBM PC guest offline.

## Screenshots

| IBM PC/AT | OS/2 1.3 |
|:---:|:---:|
| ![IBM PC/AT running in PCE](doc/ibmat.png) | ![OS/2 running in PCE](doc/os2.png) |
| **Turbo Pascal on CP/M-80 (µPD9002)** | **[ELKS ping over NE2000](doc/network.md#elks-on-an-ibm-at)** |
| ![Turbo Pascal 3.01A startup screen in CP/M-80 2.2](doc/upd9002.png) | ![ELKS 0.9.2 receiving three ping replies with zero packet loss](doc/elks-ping.png) |

## Enhancements to Hampa's PCE

### Intel 80286 and IBM PC/AT

- Added protected-mode execution, descriptor checks, gates, privilege transitions and task switching.
- Added IBM 5170 hardware: cascaded interrupt controllers, 8042 keyboard controller, A20 gate, CMOS RTC and WD1003 fixed-disk controller.
- Added BCD counting on PC/XT and AT, 8254 read-back on AT, cascaded 16-bit AT DMA, and WD1003 format-track and long-sector commands.
- Added an optional [enhanced AT keyboard](doc/pce-ibmpc.md#optional-devices). The 84-key keyboard remains the default.
- Verified native DOS boot with IBM and AMI AT BIOSes. Installed and booted OS/2 1.3.

### NEC V20/V30

- Added NEC native instruction support and transitions between native and 8080 modes.
- Reused the 8080 core for emulation-mode execution.
- Verified a CP/M-80 assembler and its generated program under VCPM on CP/M-86 (V20).

### NEC μPD9002 (experimental)

- Select `cpu { model = "upd9002" }` on an IBM XT for V30-compatible native code and Z80-mode programs.
- Enter Z80 mode with `BRKEM` or `BRKEM2`, call native handlers with `CALLN`, and return with `RETEM`.
- ZEXDOC and ZEXALL each pass 67/67 groups under DOS on the emulated XT. Original-chip timing remains unverified. [XT configuration and test commands](doc/ibmxt-config.md#experimental-µpd9002-cpu)

### Intel 8087 and 80287

- 8087 on PC/XT, 80287 on AT and 286-accelerated XT. Supports 80-bit arithmetic, conversions and numeric exceptions.
- CheckIt and 87TEST pass on the emulated 80287. Timing and transcendental results remain approximate. [Configuration and limits](doc/numeric-coprocessors.md)

### AdLib sound on PC/XT and AT

- Emulates the YM3812 timers and nine channels of two-operator FM at the default base port `0x388`.
- X3 playback has been confirmed under DOS. The card is disabled by default. [Audio configuration](doc/pce-ibmpc.md#optional-devices)

### EEMS banked memory on XT and AT

- Added a 2 MiB ISA board with 24 bankable 16 KiB windows spanning 256–640 KiB.
- **Concurrent DOS XM 6.21:** `eems {}` with Internal EEMS enabled. Four concurrent tasks verified separate 48 KiB patterns at the same address on XT and AT.
- **MS-DOS 6.22:** `eems { dos_frame = 1 }` with `PCEEEMM.SYS`. Verified all 104 allocatable pages (1,664 KiB) on XT and AT.
- Documented [board and driver configuration](src/arch/ibmpc/pce-ibmpc.cfg.in) alongside the existing software EMS option.

### NE2000 Ethernet on XT and AT

See [NE2000 setup](doc/network.md) for [ELKS](doc/network.md#elks-on-an-ibm-at)
and DOS with mTCP, two-guest transfers, Linux TAP and optional macOS vmnet.

- Add `ethernet {}` for one ISA card at ports `300h–31Fh` and IRQ 5. Omit it to disable the card. The XT hard disk controller also defaults to IRQ 5. Choose a free IRQ in both the [configuration](src/arch/ibmpc/pce-ibmpc.cfg.in) and the guest driver.
- The default `loopback` driver returns one queued frame to the same card on the next poll, subject to its receive filter. A second transmit while the slot is full reports a transmit error.
- For a DOS packet driver at the default settings, run `NE2000 0x60 5 0x300`. Tested with Crynwr 11.4.3 on the 80286 and the 8-bit modification of 11.4.3 on the 8088, 8086, V20, V30 and µPD9002. The AT driver is included on `images/tcp.img`. The build and `make check-ne2000` require no guest software.

To link two PCE instances on one host, add one of these sections to each
configuration. Use separate writable disks and distinct MAC addresses.

```ini
# First guest
ethernet {
    mac    = "02:50:43:45:00:01"
    driver = "udp:local=5001:remote=5002"
}
```

```ini
# Second guest
ethernet {
    mac    = "02:50:43:45:00:02"
    driver = "udp:local=5002:remote=5001"
}
```

The UDP link carries Ethernet frames, including broadcasts, between the
two guests over `127.0.0.1`. Each port must be free when its guest starts.
Either guest can restart independently. Frames sent while its peer is
offline may be lost. Supply guest network software and static addresses
for IP traffic. The link provides no DHCP, NAT or Internet access.

#### macOS vmnet (experimental)

Build with `--enable-vmnet` to use Apple's vmnet framework. Select
`ethernet { driver = "vmnet:mode=host" }` for a private network with the
Mac or `vmnet:mode=shared` for outbound NAT. Omit `mac` in both cases.
macOS assigns it when the interface opens and provides DHCP. See the
[macOS setup and access requirements](doc/network.md#macos-vmnet).

#### Linux TAP

To connect a guest directly to its Linux host, use a dedicated TAP
interface owned by the account running PCE. For example, an administrator
can prepare a new isolated interface for the test below. Run these commands
from the PCE user's shell on a machine where `pcetest0` and this subnet are free.

```sh
sudo ip tuntap add dev pcetest0 mode tap user "$(id -u)"
sudo ip addr add 192.0.2.1/30 dev pcetest0
sudo ip link set pcetest0 up
```

```ini
ethernet {
    driver = "tap:if=pcetest0"
}
```

Run PCE as the interface owner. Set the guest to `192.0.2.2` with mask
`255.255.255.252` for this example. PCE exchanges Ethernet frames only.
It leaves addressing, DHCP, routing and bridging to the host and guest.
If the interface cannot be opened, check the exact name, ownership,
access to `/dev/net/tun` and whether another process is using it.

#### Ethernet build and tests

After updating an existing checkout, regenerate `configure` with
`./autogen.sh`, rerun `./configure` with your usual options and rebuild.
The compiler and linker check Linux TUN/TAP and POSIX UDP independently.
These checks do not open devices or sockets. Runtime access is checked
when a guest requests the driver.

- `--disable-tun` omits TAP and the TUN-dependent PPP and SLIP drivers.
- `--disable-net-udp` omits the UDP link.
- `--enable-tun` and `--enable-net-udp` require the corresponding APIs.
  Configuration fails early if a required API is missing.
- `--enable-vmnet` requires Apple's framework and C blocks. It defaults to
  off and is independent of TAP and UDP. Use `--disable-vmnet --disable-tun
  --disable-net-udp` for a loopback-only build.

With vmnet enabled, `make check-unit` includes `make check-ne2000-vmnet`.
It simulates the Apple interface and needs no networking privileges.
Live DHCP and frame delivery on macOS still need verification.

The first two opt-in tests use Python 3, NASM and a generated 8088 ROM.
They need no DOS image. An unavailable backend is reported as skipped.

- `make check-ne2000-udp` checks delivery using temporary localhost ports.
- `make check-ne2000-tap` checks a unicast ARP reply from the host on the
  isolated `pcetest0` above. Run as the interface owner with PCE stopped.
  After testing, the administrator can remove the dedicated interface
  with `sudo ip tuntap del dev pcetest0 mode tap`.
- For a full DOS network test, [`make check-ne2000-mtcp`](doc/testing.md#dos-network-test)
  boots a copy of `images/tcp.img` on an IBM AT, obtains a DHCP lease and
  verifies two HTTP downloads. This test needs a DHCP server on the isolated TAP.

### Idle CPU usage

PCE skips redundant clock checks while a native CPU is halted. For single-task real-mode DOS, run `PCEIDLE.COM` from AUTOEXEC.BAT to halt during DOS idle calls and wake on interrupts.

| Idle guest, speed 24, null display/audio | Host CPU (% of one core) |
|---|---:|
| MS-DOS 6.22 prompt, XT | 28.6% |
| MS-DOS 6.22 prompt, XT with PCEIDLE | 6.1% |
| Concurrent DOS XM 6.21, XT, four idle consoles | 29.0% with `IDLE=ON`, 32.2% with `IDLE=OFF` |
| OS/2 1.3 desktop, AT | 31.4% |

Single-host samples: 10 seconds for DOS and CDOS, 15 seconds for OS/2. Guest clock advancement and keyboard response verified on DOS and CDOS. [Measurement procedure](doc/host-debugging.md)

### Miscellaneous

- EGA supports 64K, 128K and 256K of video memory (default 256K). See the [color and monochrome configuration examples](doc/display.md).

- CGA selects an 8×14 font for BIOS-programmed 14-scanline text. Verified with the Compaq BIOS in 80×25 mode (640×350).

## Documentation

[Documentation index](doc/index.md) · [IBM XT](doc/ibmxt-config.md) · [IBM AT](doc/ibmat-config.md) · [Memory](doc/ibmpc-memory.md) · [Disks](doc/disk-creation.md) · [Testing](doc/testing.md)

## Install

To install do:

```
./autogen.sh
./configure
make
make install
```

The most important options for configure are:

```
--prefix=path
Set the installation prefix. The default is /usr/local.

--with-x11[=path]
Build the X11 based terminal.

--with-sdl
Build the SDL based terminal.
```
