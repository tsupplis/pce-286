# PCE/ibmpc - IBM PC Emulator

PCE/ibmpc emulates the IBM PC, XT and AT. Use a BIOS for the selected machine.

| Component | Support |
|---|---|
| CPU | 8088, 8086, 80188, 80186, 80286, NEC V20/V30 and experimental µPD9002 |
| Timer | 8253 on PC/XT and 8254 on AT, binary and BCD counting. AT also supports [status and count read-back](https://www.scs.stanford.edu/25sp-cs212/pintos/specs/8254.pdf#page=9). |
| DMA | 8237 byte transfers. AT adds channel 4 cascade and 16-bit transfers on channels 5–7. |
| Interrupts and I/O | 8259 PIC, 8255 PPI on PC/XT, cascaded PICs and 8042 keyboard controller on AT |
| Serial and parallel | UARTs, Microsoft serial mouse and parallel output |
| Video | MDA, CGA, Plantronics ColorPlus, Wyse 700, HGC, EGA and VGA |
| Memory | EMS and XMS with DOS drivers |
| Disks | PCEX INT 13h, native floppy controller and AT WD1003 fixed disks |
| Sound | PC speaker, Covox and optional AdLib |

## Configuration

PCE/ibmpc is configured by means of a config file. A documented example config
file is installed in $(prefix)/etc/pce-ibmpc.cfg.

The system.memtest value controls simulated startup: 1 requests normal cold
POST; 0 seeds the BIOS warm-start marker. On AT machines, the 8042 SYS flag
also reflects that simulated warm start while the marker is valid, allowing
BIOSes such as AMI to recognise it. The BIOS determines which POST tests are
skipped; this is not a separate abbreviated RAM-test implementation.

The cpu.speed value (also the -s option) is an integer multiplier of the
4.77 MHz base clock, not a frequency in MHz. A value of 1 supplies four CPU
clocks per PIT clock; 2 supplies eight (~9.55 MHz nominal); 8 supplies 32
(~38.18 MHz nominal). A value of 0 selects the existing adaptive-speed mode.

The AT examples use 2 as a diagnostic preset. Current 80286 instruction
execution inherits many earlier-CPU timings; passing the IBM refresh-rate
check at this setting does not establish cycle-accurate 6/8 MHz AT operation.
The [AT acceptance tests](testing.md) cover native POST and DOS boot with IBM
and AMI BIOSes.

### Boot turbo

`system { boot_turbo = N }` runs the first N emulated seconds after power-on or
an emulator reset as fast as the host allows. The default 0 disables it. The
maximum is 600. A guest warm boot, such as Ctrl-Alt-Del, does not start it.

Set N close to the guest's normal boot time. Until the window ends, timers,
the cursor, key repeat, sound, serial and network timeouts also run fast.
Afterwards the guest runs 1/16 slower until its clock matches the host again:
about 16 seconds for each second gained. Sound can stutter during that time.

### Optional devices

The AT defaults to the 84-key keyboard. Select the enhanced model for scan
sets 1 and 2, 8042 translation and programmable typematic repeat. Controller
timing is approximate. PC/XT keyboard handling is independent of this option.

```ini
keyboard { model = "enhanced" }
```

AdLib is absent unless configured. To use SDL output, set the driver in the
existing speaker section to `"null"` and leave Covox disabled. SDL 1.x has a
single audio output. Add this section to either a PC/XT or an AT configuration.

```ini
adlib { address = 0x388 driver = "sdl" }
```

Use `adlib {}` for silent operation with the default null driver. The card
implements the [YM3812](https://www.xentax.org/images/LSI-2438124-Yamaha-YM3812-OPL2-Application-Manual.pdf#page=12)
timers and nine channels of two-operator FM. Envelope, rhythm and modulation
behaviour are approximate.

### Native AT hard disks

Match the disk geometry to a type supported by the selected BIOS. CMOS
accepts 0 for absent, 1–14 directly and 16–255 via extended type bytes.
15 is reserved. A saved CMOS file overrides these settings.

The WD1003 supports [format-track and long-sector transfers](https://minuszerodegrees.net/oa/OA%20-%20IBM%20PC%20AT%20Fixed%20Disk%20and%20Diskette%20Drive%20Adapter.pdf#page=13).
Formatting clears the selected track. Sector data persists in writable
images. Bad-sector marks and custom ECC bytes are held in memory only.
Use a scratch image for destructive diagnostics. See [disk setup](disk-creation.md)
for the difference between native and PCEX-assisted access.

## Running PCE/ibmpc

After starting the emulator, pce is in command mode (unless the -r
option was used). Type 'h' to get a short summary of the available
commands.

The 'g' command starts the simulation. It can be interrupted by
pressing Ctrl-`.
