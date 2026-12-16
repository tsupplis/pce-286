# PCE Messages

Messages are used to control the emulator. They can be sent using the "m"
command in the monitor, for example

```text
-m emu.disk.eject 0
```

will eject the first floppy disk. Message prefixes can be omitted, as long
as the message name is unambiguous (except where noted). The following
commands are equivalent:

```text
-m disk.eject 0
-m eject 0
```

A message has at most one parameter. If the parameter contains spaces, it
must be enclosed in double quotes in the monitor, like this:

```text
-m term.screenshot "my screenshot.ppm"
```

## PCE/atarist Messages

```text
emu.cpu.model <model>
	Set the emulated CPU model. Valid models are "68000", "68010" and
	"68020"
```

```text
emu.cpu.speed <speed>
	Set the emulated CPU clock frequency to a multiple of 8 MHz.
```

```text
emu.cpu.speed.step <step>
	Add <step> to the CPU clock frequency multiplier.
```

```text
emu.exit
	Terminate the emulator immediately.
```

```text
emu.midi.file <filename>
	Set a new MIDI output file. If <filename> is the empty string, no
	more MIDI output is saved.
```

```text
emu.pause "0" | "1"
	Resume or pause the emulator.
```

```text
emu.pause.toggle
	Resume or pause the emulator.
```

```text
emu.reset
	Reset the emulated machine.
```

```text
emu.stop
	Fall back to the monitor.
```

```text
emu.viking "0" | "1"
	Switch from or to the viking monochrome display.
```

```text
emu.viking.toggle
	Switch from or to the viking monochrome display.
```

## Guest permissions

`pce-ibmpc` and `pce-sim405` share the same permission and host file handling
code. Each machine has its own grants and supported commands. The host monitor
keeps its normal commands, including `m`. Guest programs cannot enable grants
at runtime. Restart the emulator after editing the settings on the host.

Put the settings alongside `system`, inside `pc { ... }` or `sim405 { ... }`
when the configuration uses a wrapper. All permissions default to `false`.
Neither `privileged` nor `system.privileged` grants access.

```ini
privileged.read    = false
privileged.write   = false
privileged.mount   = false
privileged.control = false

privilege.path = ""
storage.path   = ""
```

**File and directory rules**

- The host specifies existing absolute directories. A missing, empty, relative
  or unavailable setting disables access for that directory, even with all
  permissions enabled. Builds without directory-relative file operations
  keep file and media access disabled.
- Guest requests accept **one bare filename**. For a host directory of
  `/Users/test/pce`, `file.txt` is valid. PCE rejects `./file.txt`,
  `sub/file.txt`, `/Users/test/pce/file.txt` and DOS drive or directory syntax.
  PCE never searches the working directory or ROM paths for guest filenames.
  Symbolic links, files with multiple hard links and non-regular files are refused.
- For compatibility, `priviledge.path` is a fallback for `privilege.path`.
  The fallbacks for `storage.path` are `privileged.storage.path` and
  `priviledged.storage.path`, in that order. An explicit empty setting wins.

These settings apply to the guest messages and file operations below.
They leave direct stop and exit hooks and normal device I/O unchanged.
Other PCE emulators do not expose this general guest message interface.
In particular, the separate `pce-dos` executable uses its own drive mappings.

### sim405 guest permissions

The host side of `pcecp -i` (host to guest) requires `privileged.read`.
The host side of `pcecp -o` (guest to host) requires `privileged.write`.
Both use `privilege.path`. To allow the guest to import `notes.txt` from
`/srv/pce/exchange` without enabling exports or runtime controls, use

```ini
sim405 {
    privileged.read = true
    privilege.path = "/srv/pce/exchange"
    # Keep the existing system, RAM and device sections here.
}
```

With `privileged.control = true`, guest `pcemsg` can set `emu.ser.clock`
and `emu.ser.multichar` for configured serial ports, or send `emu.stop`
and `emu.exit`. Denied requests return an error to the guest utility.
Disk commit remains host-only. sim405 has no guest media-change command,
so `privileged.mount` and `storage.path` have no effect.

## PCE/ibmpc Messages

### IBM PC guest permissions

The [shared permissions](#guest-permissions) apply to all IBM PC profiles,
including XT and AT. Both guest message interfaces enforce them for full
and abbreviated names, including requests from `PCEMSG` and `PCEMNT`.
A denied message sets carry and returns AX = 1.

| Guest operation | Permission | Required host directory |
|---|---|---|
| `term.screenshot` with a filename | `privileged.write` | `privilege.path` |
| `emu.config.save` (also `save`) | `privileged.write` | The active `-c` file and the destination must both be directly in `privilege.path`. |
| CPU model and speed, boot drive, FDC settings, pause, reset, stop and exit messages | `privileged.control` | None |
| Floppy selection, insertion and ejection | `privileged.mount` | `storage.path` |
| Fixed disk changes, commit, write protection changes, host driver or port redirection, cassette controls and unlisted messages | Host only | — |

The IBM PC message interface has no general command for reading a host file
or loading a new configuration. Enabling `privileged.read` alone exposes neither.
The legacy direct boot-drive and address-mask setters require `privileged.control`.

**Saving a configuration**

With `privileged.write = true`, `privilege.path = "/Users/test/pce"` and
`-c /Users/test/pce/pce.cfg`, the guest can save to `pce.cfg` or `copy.cfg`.
If the active file is elsewhere, including in a subdirectory, all guest
configuration saves fail. A matching filename in the allowed directory
is insufficient. The saved configuration contains merged settings from
includes and command-line overrides. Use a disposable copy if needed.

**Floppy access only**

```ini
privileged.mount = true
storage.path = "/srv/pce/floppies"
```

With this configuration, `PCEMNT 0 tools.img` selects
`/srv/pce/floppies/tools.img`. The file permissions `privileged.read` and
`privileged.write` have no effect on a mounted disk. **A guest can write to
a writable image with just mount permission.** Use host file permissions
to make an image read-only. PCE falls back to read-only if opening for
read/write fails.

The guest has its own drive selection, initially drive 0. Only configured
floppy slots accept raw images with 512-byte sectors up to 2,880 KiB.
A rejected insertion leaves the current disk mounted.

**Scope** — This policy controls guest administration of the emulator.
The guest can still execute instructions, use the direct stop and exit hooks,
and access the hardware and services the host configured. That includes
writes to mounted writable disks, serial and parallel output, persistent
CMOS and traffic through an enabled network card. For an offline setup,
omit `ethernet`, use `readonly = 1` or disposable disk copies, and leave
unneeded host-backed devices unconfigured. See [network setup](network.md).

### IBM PC message reference

```text
emu.exit
	Terminate the emulator immediately.
```

```text
emu.stop
	Fall back to the monitor.
```

```text
emu.pause "0" | "1"
	Resume or pause the emulator.
```

```text
emu.pause.toggle
	Resume or pause the emulator.
```

```text
emu.reset
	Reset the emulated machine.
```

```text
emu.config.save <filename>
	Save the current configuration to <filename>.
```

```text
emu.cpu.model <model>
	Set the emulated CPU model. Valid models are "8086", "8088",
	"80186" and "80188".
```

```text
emu.cpu.speed <factor>
	Set the emulated CPU clock frequency to a multiple of 4.77 MHz.
```

```text
emu.cpu.speed.step <adjustment>
	Add <adjustment> to the CPU clock frequency multiplier.
```

```text
emu.disk.boot <bootdrive>
	Set the boot drive.
```

```text
emu.fdc.accurate "0" | "1"
	Disable or enable the FDC accurate mode.
```

```text
emu.fdc.verbose <level>
	Set the FDC verbosity level.
```

```text
emu.par1.file <filename>
	Set the output file for parallel port 1.
```

```text
emu.par2.file <filename>
	Set the output file for parallel port 2.
```

```text
emu.par3.file <filename>
	Set the output file for parallel port 3.
```

```text
emu.parport.driver <port>":"<driver>
	Attach a parallel port to a new character driver. The driver
	string has the same format as in the config file.
```

```text
emu.parport.file <port>":"<filename>
	This is equivalent to
	emu.parport.driver <port>:stdio:file=<filename>.
```

```text
emu.serport.driver <port>":"<driver>
	Attach a serial port to a new character driver. The driver
	string has the same format as in the config file.
```

```text
emu.serport.file <port>":"<filename>
	This is equivalent to
	emu.serport.driver <port>:stdio:file=<filename>.
```

```text
emu.video.blink <blink-rate>
	Set the cursor blink rate. The number specified is the number
	of screen refreshes for which the cursor is visible/invisible.
```

```text
emu.video.composite "0" | "1" | "auto"
	Set CGA composite mode. A value of "0" turns off composite mode
	in all cases. A value of "1" turns on composite mode in all graphics
	modes. A value of "auto" turns on composite mode in high resolution
	graphics mode if the color burst is enabled.
```

```text
emu.video.composite.cycle
	Cycle through the three possible values for CGA composite mode.
```

## PCE/macplus Messages

```text
emu.cpu.model <model>
	Set the emulated CPU model. Valid models are "68000" and "68010".
```

```text
emu.cpu.speed <speed>
	Set the emulated CPU clock frequency to a multiple of 7.8336MHz.
```

```text
emu.cpu.speed.step <step>
	Add <step> to the CPU clock frequency multiplier.
```

```text
emu.exit
	Terminate the emulator immediately.
```

```text
emu.iwm.ro <drive>
	Set the drive <drive> to read-only (locked). The first
	drive is 1, if <drive> is 0, set all drives to read-only.
```

```text
emu.iwm.rw <drive>
	Set the drive <drive> to read/write (unlocked). The first
	drive is 1, if <drive> is 0, set all drives to read/write.
```

```text
emu.iwm.status
	Print status information on all IWM drives.
```

```text
emu.mac.insert [<drive>]
	Simulate re-inserting a disk that has been dragged to the trash.
```

```text
emu.pause "0" | "1"
	Pause or resume the emulation.
```

```text
emu.pause.toggle
	Pause or resume the emulation.
```

```text
emu.reset
	Reset the emulated machine.
```

```text
emu.ser1.driver <driver>
	Attach the first serial port to a new character driver. The driver
	string has the same format as in the config file.
```

```text
emu.ser1.file <filename>
	This is equivalent to
	emu.ser1.driver "stdio:file=<filename>"
```

```text
emu.ser1.multi <count>
	Set the multi char count for the first serial port.
```

emu.ser2.driver `<driver>`
emu.ser2.file `<filename>`
emu.ser2.multi `<count>`

```text
emu.stop
	Fall back to the monitor.
```

```text
emu.video.blink <rate>
	Set the blink rate for the text mode cursor and blinking characters.
	Higher values cause slower blinking. A value of 0 turns blinking off.
	If <rate> is "off" or "on", turn blinking characters and the text
	mode cursor permanently off or on.
```

```text
emu.video.brightness <brightness>
	Set the video brightness in the range of 0 - 1000.
```

## Cassette messages

```text
cas.commit
	Write the cassette image back to disk.
```

```text
cas.create <filename>
	Create a new cassette and insert it for writing.
```

```text
cas.open <filename>
	Open a cassette image and insert it for writing. Also, remove the
	read image.
```

```text
cas.play
	Press play on the cassette player.
```

```text
cas.load <pos>
	Move the read position to <pos>.
```

```text
cas.read <filename>
	Open a cassette image and insert it for reading.
```

```text
cas.record
	Press play and record on the cassette player.
```

```text
cas.space <duration>
	Add <duration> seconds of silence to the end of the tape.
```

```text
cas.state
	Print the cassette state.
```

```text
cas.stop
	Press stop on the cassette player.
```

```text
cas.truncate <pos>
	Truncate the write tape at position <pos>.
```

```text
cas.write <filename>
	Open a cassette image and insert it for writing.
```

## Disk messages

```text
disk.commit [<id> | "all"]
	Commit changes to drives that have copy-on-write enabled.
```

```text
disk.eject [<id>]
	Eject the disk <id> and set the current disk id to <id>.
```

```text
disk.id <id>
	Set the current disk id to <id>.
```

```text
disk.insert <fname>
	Insert a new disk into the current drive. The disk image type
	is "auto". If a disk already inserted in the current drive it is
	ejected first.
```

```text
disk.ro <id>
	Set the read-only flag for the disk in drive <id>.
```

```text
disk.rw <id>
	Clear the read-only flag for the disk in drive <id>.
```

## Terminal messages

Terminal messages may not be abbreviated.

```text
term.escape <key>
	Set the terminal escape key.
```

```text
term.fullscreen "0" | "1"
	Leave or enter fullscreen mode.
```

```text
term.fullscreen.toggle
	Toggle fullscreen mode.
```

```text
term.grab
	Grab the mouse.
```

```text
term.release
	Release the mouse.
```

```text
term.screenshot [<filename>]
	Write a screen shot to <filename> in PNM format.
```

```text
term.title <title>
	Set the terminal window title.
```
