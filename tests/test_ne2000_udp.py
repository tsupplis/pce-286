#!/usr/bin/env python3
"""Opt-in NE2000 datagram regression. Only ephemeral loopback ports are used."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

host = "127.0.0.1"
binary = Path(sys.argv[1]).resolve()
source = Path(__file__).resolve().parent / "asm" / "tneudp.asm"
frame = bytes.fromhex("ff ff ff ff ff ff 02 50 43 45 00 01 88 b5")
frame += bytes(i & 255 for i in range(14, 1514))


def endpoint(port=0):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((host, port))
    sock.settimeout(8)
    return sock


with tempfile.TemporaryDirectory(prefix="ne2000-") as directory:
    work = Path(directory)
    rom = work / "test.rom"
    config = work / "test.cfg"
    subprocess.run(["nasm", "-f", "bin", "-o", rom, source], check=True, timeout=10)
    command = [binary, "-R", "-t", "null", "-c", config]
    with endpoint() as reserved, endpoint() as peer:
        guest = reserved.getsockname()
        remote = peer.getsockname()[1]
        config.write_text(f'''system {{ model="5160" patch_bios_init=0 patch_bios_int19=0 }}
cpu {{ model="8088" speed=1 }}
ram {{ address=0 size=640K }}
rom {{ address=0xf0000 size=64K }}
load {{ address=0xf0000 file="{rom}" }}
terminal {{ driver="null" }}
video {{ device="cga" }}
ethernet {{ driver="udp:local={guest[1]}:remote={remote}" }}
''')
        result = subprocess.run(command, cwd=work, capture_output=True, timeout=10)
        output = result.stdout + result.stderr
        if result.returncode != 1 or b"Ethernet UDP bind" not in output:
            sys.stderr.buffer.write(output)
            raise SystemExit("FAIL Ethernet UDP bind conflict")
        print("PASS occupied UDP port rejected")
        reserved.close()
        with subprocess.Popen(command, cwd=work) as running:
            try:
                request, sender = peer.recvfrom(2048)
                if sender != guest or request != frame[:301]:
                    raise SystemExit("FAIL UDP source or 301-byte frame")
                print("PASS guest transmitted exact 301-byte broadcast")
                # Only the last packet may reach the guest's first RX slot.
                # All have acceptable Ethernet addresses. Truncating the
                # oversize packet would leave a wrong payload in that slot.
                wrong = frame[:14] + bytes(1500)
                with endpoint() as other:
                    other.sendto(wrong, guest)
                peer.sendto(frame[:59], guest)
                peer.sendto(wrong + bytes(64), guest)
                peer.close()
                with endpoint(remote) as restarted:
                    restarted.sendto(frame, guest)
                    rc = running.wait(timeout=8)
                if rc:
                    raise SystemExit(f"FAIL guest receive, exit {rc} (length or payload mismatch)")
                print("PASS peer isolation, frame sizes and 1514-byte reply after restart")
            finally:
                if running.poll() is None:
                    running.kill()
    with endpoint(guest[1]):
        print("PASS port reusable after guest exit")
