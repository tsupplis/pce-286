#!/usr/bin/env python3
"""Opt-in test on a dedicated, user-owned pcetest0 TAP at 192.0.2.1/30."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
source = Path(__file__).resolve().parent / "asm" / "tnetap.asm"
if os.geteuid() == 0:
    raise SystemExit("Run this test as the unprivileged owner of pcetest0")

with tempfile.TemporaryDirectory(prefix="ne2000-") as directory:
    work = Path(directory)
    subprocess.run(["nasm", "-f", "bin", "-o", "test.rom", source],
                   cwd=work, check=True, timeout=10)
    (work / "test.cfg").write_text('''system { model="5160" patch_bios_init=0 patch_bios_int19=0 }
cpu { model="8088" speed=1 }
ram { address=0 size=640K }
rom { address=0xf0000 size=64K }
load { address=0xf0000 file="test.rom" }
terminal { driver="null" }
video { device="cga" }
ethernet { driver="tap:if=pcetest0" }
''')
    command = [binary, "-R", "-t", "null", "-c", "test.cfg"]
    try:
        result = subprocess.run(command, cwd=work, timeout=10)
    except subprocess.TimeoutExpired:
        raise SystemExit("FAIL no ARP reply within 10s. Check pcetest0 is up at 192.0.2.1/30.")
    if result.returncode:
        raise SystemExit(f"FAIL TAP guest exit {result.returncode} during startup or ARP exchange")
    print("PASS 8088 received the host's unicast ARP reply via NE2000 and TAP")
