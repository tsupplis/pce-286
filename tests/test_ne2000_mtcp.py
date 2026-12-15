#!/usr/bin/env python3
"""Boot the AT mTCP fixture on a dedicated Linux TAP with DHCP for 192.0.2.2."""
from hashlib import sha256, shake_256
from http.server import BaseHTTPRequestHandler, HTTPServer
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
from threading import Thread

ROOT = Path(__file__).resolve().parents[1]
DISK = ROOT / 'images/tcp.img'
# Non-repeating binary data, including NULs. The large file wraps the RX ring
# several times and crosses the 64 KiB boundary in the DOS client.
FILES = {name: shake_256(name.encode()).digest(size)
         for name, size in [('small.bin', 257), ('large.bin', 131071)]}


class Handler(BaseHTTPRequestHandler):
    # Let the server stop even if the guest terminates mid-request.
    timeout = 10

    def do_GET(self):
        name = self.path[1:]
        if self.client_address[0] != '192.0.2.2' or name not in FILES:
            self.send_error(404)
            return
        data = FILES[name]
        self.send_response(200)
        self.send_header('Content-Type', 'application/octet-stream')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)
        self.server.transfers.append(name)


def read_file(disk, name):
    """Read a root file on this fixed 1.2 MB FAT12 fixture without mounting it."""
    # 512-byte sectors, one sector per cluster, 1 reserved, two 7-sector FATs,
    # 224 directory entries. Follow the FAT even for a fragmented download.
    if len(disk) != 1228800 or disk[11:24] != bytes.fromhex('0002 01 0100 02 e000 6009 f9 0700'):
        raise ValueError('unexpected tcp.img geometry')
    base, ext = name.upper().split('.')
    target = f'{base:8}{ext:3}'.encode()
    for pos in range(15 * 512, 29 * 512, 32):
        if disk[pos:pos+11] == target:
            cluster, size = struct.unpack_from('<HI', disk, pos + 26)
            break
    else:
        return None
    data = bytearray()
    while len(data) < size:
        if not 2 <= cluster < 2373 or len(data) >= len(disk):
            raise ValueError(f'invalid cluster chain for {name}')
        offset = (29 + cluster - 2) * 512
        data.extend(disk[offset:offset+512])
        word, = struct.unpack_from('<H', disk, 512 + cluster * 3 // 2)
        cluster = word >> 4 if cluster & 1 else word & 0xfff
    if size and cluster < 0xff8:
        raise ValueError(f'unterminated cluster chain for {name}')
    return bytes(data[:size])


def verify(disk, transfers):
    stage = (read_file(disk, 'stage.txt') or b'no boot marker').strip()
    if stage != b'DONE':
        for name in ('dosver.txt', 'driver.txt', 'dhcp.txt', 'mtcp.cfg', 'small.txt', 'large.txt'):
            print((read_file(disk, name) or b'').decode('cp437').strip())
        raise SystemExit(f'FAIL mTCP stopped at {stage!r}')
    version = (read_file(disk, 'dosver.txt') or b'').decode('cp437').strip()
    if version != 'MS-DOS Version 4.01N':
        raise SystemExit(f'FAIL unexpected DOS version {version!r}')
    print(f'PASS booted {version}')
    cfg = (read_file(disk, 'mtcp.cfg') or b'').decode('cp437')
    settings = dict(line.split(None, 1) for line in cfg.splitlines() if len(line.split()) >= 2)
    if (settings.get('IPADDR') != '192.0.2.2' or settings.get('NETMASK') != '255.255.255.252'
            or int(settings.get('LEASE_TIME', 0)) <= 0):
        raise SystemExit(f'FAIL expected DHCP lease, got {cfg}')
    print('PASS DHCP lease 192.0.2.2/30')
    if transfers != list(FILES):
        raise SystemExit(f'FAIL unexpected HTTP requests {transfers}')
    for name, expected in FILES.items():
        data = read_file(disk, name)
        if data != expected:
            raise SystemExit(f'FAIL {name} missing or corrupt')
        print(f'PASS HTTP {name} {len(data)} bytes SHA-256 {sha256(data).hexdigest()}')


def main(binary):
    if os.geteuid() == 0:
        raise SystemExit('Run as the unprivileged owner of pcetest0')
    for name in ('ibm-at-1985-11-15-02.rom', 'ibm-vga.rom'):
        if not (ROOT / 'testroms' / name).is_file():
            raise SystemExit(f'Missing testroms/{name}. See doc/testing.md.')
    source = DISK.read_bytes()
    if any(read_file(source, name) is not None for name in ('stage.txt', 'dosver.txt', *FILES)):
        raise SystemExit('FAIL tcp.img already contains results. Restore the clean fixture.')
    with tempfile.TemporaryDirectory(prefix='pce-mtcp-') as tmp:
        image = Path(tmp) / 'boot.img'
        image.write_bytes(source)
        cfg = Path(tmp) / 'boot.cfg'
        config = (ROOT / 'tests/at-5170.cfg').read_text()
        config, count = re.subn(r'(size\s*=\s*)15232K', r'\g<1>1024K', config)
        if count != 1:
            raise SystemExit('Expected one extended-RAM block in tests/at-5170.cfg')
        cfg.write_text(config + f'\ndisk {{ drive=0 type="auto" file="{image}" }}\n'
                       'ethernet { driver="tap:if=pcetest0" }\n')
        with HTTPServer(('192.0.2.1', 8080), Handler) as server:
            server.transfers = []
            worker = Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                subprocess.run([binary, '-R', '-t', 'null', '-c', cfg], cwd=ROOT,
                               stdin=subprocess.DEVNULL, check=True, timeout=150)
            finally:
                server.shutdown()
                worker.join()
            verify(image.read_bytes(), server.transfers)
    if DISK.read_bytes() != source:
        raise SystemExit('FAIL tcp.img was modified')


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
