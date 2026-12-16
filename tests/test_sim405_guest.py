"""Exercise the sim405 pceutils ABI through the production CPU and monitor."""

from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile


# Same register arguments and instruction as sim405/pceutils/pce.S.
def hook(number, **args):
    words = [0x38000000 | int(reg[1:]) << 21 | value for reg, value in args.items()]
    return words + [0x38600000 | number, 0x44CE0002]  # li r3,number / hook


def request(data, number):
    words = hook(0x100)  # reset the string buffer
    for byte in data:
        words += hook(0x101, r4=byte)
    return words + hook(number)


def run(binary, work, settings, words):
    (work / "test.cfg").write_text(
        'sim405 {\n ram { address=0 size=64K file="program.bin" }\n'
        ' serial {}\n' + settings + '\n}\n')
    (work / "program.bin").write_bytes(struct.pack(f">{len(words)}I", *words))
    result = subprocess.run(
        [binary, "-c", "test.cfg"], cwd=work, capture_output=True, text=True,
        input=f"m emu.ser.clock 0:7\nr pc 0\nt {len(words):x}\nq\n", timeout=5, check=True)
    state = result.stdout.split("--PPC405")[-1]
    if (f"PC={4 * len(words):08X}" not in state or
            "serial port 0 clock multiplier to 7" not in result.stderr):
        raise RuntimeError(f"monitor or guest did not complete\n{result.stderr}\n{state}")
    return {k: int(v, 16) for k, v in re.findall(r'(R0[34])=([0-9A-F]{8})', state)}


def main(binary):
    failed = passed = 0
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        share = work / "files"
        share.mkdir()
        (work / "in").write_bytes(b"cwd")
        (share / "in").write_bytes(b"AB")
        root = f'privilege.path="{share}"'
        read = "privileged.read=true "
        write = "privileged.write=true "
        control = "privileged.control=true "
        mount = "privileged.mount=true "
        denied = 0xffffffff
        get = request(b"in", 0x500)
        put = request(b"out", 0x600)
        clock = request(b"emu.ser.clock\0" b"0:3", 0x300)
        cases = [
            ("default read", "", get, denied),
            ("default write", "", put, denied),
            ("default control", "", clock, denied),
            ("directory alone", root, get, denied),
            ("missing directory", write, put, denied),
            ("relative directory", read + 'privilege.path="files"', get, denied),
            ("read bytes", read + root, get + hook(0x502), 2),
            ("read only", read + root, put, denied),
            ("write only", write + root, get, denied),
            ("filename only", read + root, request(b"./in", 0x500), denied),
            ("mount only", mount + root, get, denied),
            ("control only", control + root, put, denied),
            ("files without control", read + write + root, clock, denied),
            ("serial control", control, clock, 0),
            ("host-only commit", control + mount, request(b"commit\0all", 0x300), denied),
            ("write bytes", write + root, put + hook(0x602, r4=0x4142, r8=4), 4),
        ]
        for label, settings, words, expected in cases:
            regs = run(binary, work, settings, words)
            ok = regs["R03"] == expected and not (work / "out").exists()
            if label == "read bytes":
                ok &= regs["R04"] == 0x41420000
            output = share / "out"
            if label == "write bytes":
                ok &= output.is_file() and output.read_bytes() == b"\0\0AB"
            else:
                ok &= not output.exists()
            if ok:
                passed += 1
            else:
                failed += 1
                print(f"FAIL sim405 {label} {regs}")
            for path in (work / "out", output):
                if path.exists():
                    path.unlink()
    print(f"sim405 guest permissions: {passed} passed, {failed} failed")
    return int(failed != 0)


if __name__ == "__main__":
    sys.exit(main(Path(sys.argv[1]).resolve()))
