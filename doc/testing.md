# Testing

Run tests from the repository root after configuring the project:

```sh
make check-help            # List suites and overrides
make check-npx-unit        # Experimental NPX state/arithmetic/conversions/guest-interface tests
make check-npx-convert     # Focused 8087/287 comparisons and format conversions (no ROMs)
make check-build           # Build every C test without running it
make check-unit            # Run every C test; no external ROMs or disk images
make check-cpu-regression  # Cross-CPU regression gate (Python 3)
make check-at-build        # Build AT component tests, emulator and ASM payloads
make check-at-unit         # AT keyboard, CMOS, I/O, port 92 and memory components
```

Individual C tests remain directly buildable and runnable, for example:

```sh
make tests/test_286_prot
./tests/test_286_prot
```

`make check` runs C tests, fixed CPU guest images, emulator exit checks and
native IBM/AMI AT boot and acceptance. Builds with sim405 also run its guest
permission checks. IBM PC guest tests use null display/audio,
have timeouts and retain logs. CPU guest logs go to
`tests/memory-validation/e2e/`; native AT evidence goes to
`tests/memory-validation/make-at/`, with one directory per test.

Prepare external prerequisites before running the guest tests. Install Python 3,
NASM and mtools (`mcopy`, `mdir`, `mformat`, `mtype`). Install NASM before `./configure`
so the build detects it. Put these ROMs directly under the public repository-root
`testroms/` directory:

| File | Size | Used by |
|---|---:|---|
| `testroms/ibm-basic-1.10.rom` | 32,768 bytes | Fixed CPU guest tests |
| `testroms/glabios-5160-0.4.2.rom` | 8,192 bytes | Fixed CPU guest tests |
| `testroms/ibm-vga.rom` | 24,576 bytes | CPU and native AT guest tests |
| `testroms/ibm-at-1985-11-15-02.rom` | 65,536 bytes | Native IBM AT tests |
| `testroms/ami-at-158c.rom` | 65,536 bytes | Native AMI AT and HDD tests |

ROMs are supplied locally and excluded from Git. Tests do not use `private/` or
require the `ibmat-os2` or `ibmxt-dos` sample installations.

The repository includes `images/dos.img`, a bootable 1.44 MB MS-DOS 4.01N disk.
The native AT tests copy `IO.SYS`, `MSDOS.SYS`, `COMMAND.COM` and the DOS license
onto disposable 1.2 MB floppies. The builder also accepts PC DOS disks with
`IBMBIO.COM`, `IBMDOS.COM` and `COMMAND.COM`. The master stays unchanged.

Rebuild the fixed CPU guest images after changing the master disk.

```sh
make
make check-images
make check
```

The fixed CPU tests use `tests/test.cfg` and the generated
`src/arch/ibmpc/bios/ibmpc-pcex.rom`. PCEX provides host services for those tests;
they do not establish native AT controller compatibility. The separate native AT
suites exercise the BIOS and real emulated floppy/controller paths.

| Target | Scope |
|---|---|
| `check-exit` | CLI exit and cleanup, XT/AT guest permissions, monitor commands and startup checks using generated ROMs |
| `check-sim405-guest` | PowerPC guest file transfers, control messages and monitor access using temporary files (when sim405 is enabled) |
| `check-e2e` | Fixed 186/286/NEC CPU guest images |
| `check-at` | AT C components plus both BIOS smoke suites |
| `check-at-boot` | IBM and AMI native POST/DOS boot |
| `check-at-acceptance` | Keyboard, floppy writes/readback, Ctrl-Alt-Del and persistence |
| `check-at-full-ram` | Boot and acceptance with 15,232 KB extended RAM; longer run |
| `check-at-floppy-soak` | Repeated writes/readback and reboot on both BIOSes; longer run |
| `check-at-disk` | Native WD1003 hard-disk acceptance using an explicitly supplied image |
| `check-at-pm-soak` | Prepare native HDD fixture, then repeated CPL0 protected-mode entries |
| `check-all` | Normal checks plus full-RAM/floppy soaks; adds HDD/PM when `AT_DISK_IMAGE` is set |

Boot and acceptance targets also have `-ibm` and `-ami` variants. Full-RAM variants
are `check-at-boot-full-ibm`, `check-at-boot-full-ami`,
`check-at-acceptance-full-ibm` and `check-at-acceptance-full-ami`. Floppy variants
are `check-at-floppy-ibm` and `check-at-floppy-ami`.

The machine I/O audit exercises PIT read-back and BCD counting, DMA cascade
and word transfers with a test device, enhanced keyboard commands, and AdLib
timers and in-memory samples. WD1003 format and long-sector tests use a RAM
disk. Native boot and persistence are checked separately by `check-at-disk`.

```sh
make tests/test_at_io_audit && ./tests/test_at_io_audit
```

The normal acceptance runs use the default AT keyboard. To repeat with the
enhanced keyboard, run the following for each BIOS.

```sh
for bios in ibm ami; do
    python3 tests/test_at_native_acceptance.py --emulator src/arch/ibmpc/pce-ibmpc \
        --bios "$bios" --enhanced --output "tests/memory-validation/kbd-$bios" || break
done
```

HDD and PM tests require a standalone bootable DOS hard-disk image with an active
FAT16 partition and total image size at most 65,454,080 bytes. Its startup must
work with only that drive attached. Supply it explicitly; there is no sample
image default. The test copies it and adjusts geometry only in the copy for
AMI type 4 (940 cylinders, 8 heads, 17 sectors). PM soak tests 10,000 CPL0 rounds
per boot, including memory and INT/IRET; it does not cover privilege changes,
task switching or PM exit.

```sh
make check-at-disk AT_DISK_IMAGE=/absolute/path/to/dos-hd.img
make check-at-pm-soak AT_DISK_IMAGE=/absolute/path/to/dos-hd.img
make check-at-floppy-ami AT_SOAK_CYCLES=1 AT_SOAK_ROUNDS=8
```

Overrides: `TEST_EMULATOR` selects the executable for guest/exit tests;
`AT_TEST_DIR` and `E2E_TEST_DIR` select evidence directories. `AT_TIMEOUT` overrides
the timeout in seconds per native guest boot, `E2E_TIMEOUT` defaults to 30 seconds
per CPU guest, `AT_SOAK_CYCLES=3`, `AT_SOAK_ROUNDS=64` and `AT_PM_RUNS=3` control
soaks. Native defaults allow longer BIOS POST runs, especially with full RAM.

Missing native prerequisites fail immediately with a diagnostic. Missing fixed
CPU images (or NASM not detected at configure time) produce explicit `SKIP`
messages; use `check-images` to prepare them. C tests and the CPU regression gate
need no external ROMs or DOS media. OS/2 and daily XT sample acceptance remain
separate workflows and are not prerequisites of any target above.

## DOS network test

`make check-ne2000-mtcp` runs separately from `make check`. It boots a
writable copy of `images/tcp.img` using the native IBM AT and VGA ROMs
listed above. This 1.2 MB FAT12 disk uses the MS-DOS 4.01N boot code and
system files from `images/dos.img` with the geometry adjusted for the AT.
Its `README.TXT` identifies the software, licenses and included sources.

1. Use a Linux build with TAP support and Python 3. Prepare the dedicated
   [pcetest0 interface](../README.md#linux-tap) at `192.0.2.1/30`. Keep it
   isolated from other networks. Leave TCP port 8080 free on that address.
2. Provide DHCP on that interface only. Offer `192.0.2.2`, mask
   `255.255.255.252`, for an hour. The mTCP client requires more than
   180 seconds remaining on the lease. No DNS or Internet access is needed.
3. Run `make check-ne2000-mtcp` as the unprivileged interface owner.
   The test starts its own HTTP server and exits after at most 150 seconds
   of guest execution. A build without TAP reports a skip.

The guest loads Crynwr NE2000 11.4.3 at port `300h`, IRQ 5, packet interrupt
`60h`. It runs mTCP DHCP and HTGET, then exits via `PCEEXIT.COM`. The host
checks the DOS version, assigned lease, both requests and every byte of the
257-byte and 131,071-byte files on the floppy. The test reads the disposable
image directly and needs no mounted filesystem. If a step fails, the last
stage recorded by `AUTOEXEC.BAT` helps distinguish boot, DHCP and HTTP failures.
