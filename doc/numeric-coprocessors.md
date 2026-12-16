# 8087 and 80287

| Machine | CPU | Configuration | Error signal |
|---|---|---|---|
| PC/XT (5150, 5160) | 8088, 8086, V20, V30 or µPD9002 (native mode) | `npx { model = "8087" }` | NMI, enabled by port A0h bit 7 |
| Accelerated XT (5160) | 80286 | `npx { model = "80287" }` | XT NMI, enabled by port A0h bit 7 |
| AT (5170) | 80286 | `npx { model = "80287" }` | IRQ13 |

Omit `npx` to disable the coprocessor (default). No guest driver required. On an AT with saved CMOS, update the equipment setting when adding the 80287.

## XT with a 286 accelerator

Keep the XT BIOS and change the CPU and coprocessor in the existing configuration.
The [Orchid TinyTurbo 286 manual](https://www.minuszerodegrees.net/manuals/Orchid/Orchid%20-%20TinyTurbo%20286%20-%20User%27s%20Manual.pdf#page=3)
documents an optional 5 or 8 MHz 80287 on the accelerator.

```ini
system { model = "5160" }
cpu { model = "80286" speed = 32 }
npx { model = "80287" }
```

PCE reports the chip through the XT equipment switches. It uses XT NMI for
unmasked errors, without an AT slave interrupt controller or F0h/F1h ports.
This models the CPU and coprocessor pairing. The exact error wiring of the
Orchid card remains unverified. Keep the 80286 selected while the 80287 is attached.

Run `python3 tests/test_npx_guest.py --machine xt286` to check DOS detection,
the 287 status word in AX, arithmetic and recovery from division by zero.

## Timing

- **8087** defaults to functional execution. Set `timing = 1` for register add, subtract, multiply, divide and square-root timing.
- **80287** defaults to timed arithmetic. Integer instructions can run while the NPX is busy. WAIT synchronizes completion. Set `timing = 0` for functional execution.
- **80287 clock** follows the CPU by default. Set `clock_hz = 4000000` for a fixed 4 MHz clock. Fixed-clock durations round up to a PIT tick.
- **AT reset** preserves NPX state across CPU-only reset. Port F0h acknowledges the board error latch. Port F1h or a full machine reset resets the NPX.

## Limits and diagnostics

Transcendental results are approximations. Original-chip rounding, selected overflow and stack-error cases, and operand-dependent timing remain open. Unsupported cases stop the CPU and log CS:IP, opcode, control word, status and tags.

| Command | Coverage |
|---|---|
| `make check-npx-unit` | Arithmetic, conversions, transcendental vectors and board wiring |
| `make check-npx-guest` | DOS detection, arithmetic and exception recovery on XT and AT |
| `make npx-trans-probe` | Build the DOS hardware capture utility |

[Guest test prerequisites](testing.md) · [Hardware capture procedure](npx-overflow-probe.md)

Binary distributions must retain the [SoftFloat notice](../src/cpu/e8087/softfloat/LICENSE.md). `make install` places it in `share/pce/licenses/softfloat/`.
