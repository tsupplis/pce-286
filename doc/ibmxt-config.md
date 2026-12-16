# IBM XT quick configuration

Save as `ibmxt.cfg` alongside a bootable DOS hard-disk image. Put the named ROMs in `rom/` or adjust the search path. Start from this directory with `pce-ibmpc -c ibmxt.cfg -r`.

```ini
path = "."
path = "rom"
system {
    model = "5160"
    boot = 128
    patch_bios_init = 1
    patch_bios_int19 = 1
}
cpu { model = "8088" speed = 24 }
ram { address = 0 size = 640K }

rom { address = 0xf0000 size = 64K default = 0xff }
load { format = "binary" address = 0xf0000 file = "ibm-xt-1986-05-09.rom" }
rom { address = 0xc8000 size = 8K default = 0xff }
load { format = "binary" address = 0xc8000 file = "ibmpc-pcex.rom" }

terminal { driver = "sdl" }
video {
    device = "vga"
    rom { address = 0xc0000 size = 24K file = "ibm-vga.rom" }
}
disk { drive = 128 type = "auto" file = "hd0-ibmxt.img" }
```

| Option | Config delta | Guest setup |
|---|---|---|
| Software EMS | Add `ems { size = 16M segment = 0xe000 }` | DOS: load `PCEEMM.SYS` |
| CDOS XM banked memory | Change base RAM to 256K, add `eems {}` | Enable **Internal EEMS** in SETUP and save. Use the internal driver alone. |
| DOS with EEMS board | Change base RAM to 256K, add `eems { dos_frame = 1 }` | Load `PCEEEMM.SYS`. Reserve E0000h–EFFFFh for the frame. |
| Numeric coprocessor | Add `npx { model = "8087" }` with 8088/8086 | BIOS reports coprocessor presence |
| [286 accelerator](numeric-coprocessors.md#xt-with-a-286-accelerator) | Keep model `5160`, select CPU `80286` and add `npx { model = "80287" }` | XT equipment switches and NMI error delivery |
| NEC V20 | Change CPU model to `"v20"`, omit NPX | Enables NEC native and 8080 emulation modes |

Choose one EMS row. The EEMS board supplies 384 KiB of conventional RAM above the motherboard’s 256 KiB. PCEX in this profile supplies assisted boot and disk access. The speed setting is a multiplier.

[Full template](../src/arch/ibmpc/pce-ibmpc.cfg.in) · [Headless operation](host-debugging.md) · [Disk creation](disk-creation.md) · [Memory](ibmpc-memory.md)

### Experimental µPD9002 CPU

Set `model = "upd9002"` in the XT configuration’s `cpu` block to run native NEC code and Z80-mode programs on the PC platform. To check a DOS 2+ guest, build `make tests/asm/tupd9002.com`, copy the resulting file to the guest, and run `TUPD9002`. It prints `UPD9002 PASS` and returns exit code 0 after testing separate code and data segments, indexed Z80 memory access and a native interrupt callback.

On this model, both `BRKEM` (0F FF nn) and the VA firmware’s `BRKEM2` (0F FE nn, also called `BRKFEM`) enter Z80 mode through vector nn. PCE uses the same native stack frame for both. Any chip-specific differences between the entries remain unverified. The four V30 instructions omitted by the µPD9002 (INS, EXT, INM and OUTM in NEC notation) use PCE’s undefined-opcode handling. See [PC-88VA Technical Manual, §1.5](https://archive.org/details/PC88VA) and [VA firmware and hardware evidence, §2.2](https://github.com/nakatamaho/vaeg/blob/main/docs/modernization/upd9002-upd70008-mode.md).

The CPU option `upd9002_undocumented = 1` (default for `upd9002`) enables the measured native page-zero loads (ED 00–3F, 74, 75, 77) and indexed DD CB / FD CB register forms. It also enables the NEC ED return alias, two-byte-memory nibble rotations, single and repeated word transfers, and measured no-effect instruction lengths. Set it to 0 in the same `cpu` block for the previous Z80 decoding. This switch applies to compatible mode only. Data and flags follow the [PC-88VA2 captures, rules R12–R19](https://github.com/nakatamaho/vaeg/blob/main/docs/modernization/uPD9002-zex-results.md); cycle counts are estimates. Repeated word transfers starting with BC=0 use the LDIR wraparound convention. For ED BC–EC, the captures exercised operand CF only. Both are limits of the hardware evidence.

For longer Z80 regressions, build `make tests/asm/zexrun.com` and copy
`ZEXRUN.COM` and the two CP/M exercisers to DOS. Run `ZEXRUN ZEXDOC.COM`
(documented flags) and `ZEXRUN ZEXALL.COM` (includes undocumented flags).
The launcher implements the console calls used by these diagnostics. Inspect
their CRC reports for failures. A normal return to DOS means the guest finished.

For a headless run, use `make check-upd9002-zex ZEX_DIR=/path/to/ZEXALL`.
Requires the usual XT test ROMs, `images/dos.img`, NASM and mtools. Each
suite boots from a disposable floppy. Reports go in
`tests/memory-validation/zex/`. Diagnostic binaries and source:
[Frank Cringle’s Z80 instruction exercisers](https://github.com/agn453/ZEXALL/tree/8f71d418bae69a476a5a0e5c6e122c8801b8d9f4).

Verified on the emulated 5160 with DOS and `upd9002`: ZEXDOC 67/67 and ZEXALL 67/67. These checks cover the exercised Z80 instruction results and flags. Chip timing and full µPD9002 hardware equivalence remain unverified.
