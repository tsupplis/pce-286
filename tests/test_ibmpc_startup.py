"""Exercise startup, guest permissions, XT equipment switches, and CMOS through the real CLI."""
import os
from pathlib import Path
import struct
import signal
import subprocess
import sys
import tempfile

binary = Path(sys.argv[1]).resolve()
failures = []


def check(name, condition):
    print(("PASS " if condition else "FAIL ") + name)
    if not condition:
        failures.append(name)


def limit_output_file():
    import resource
    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (32, 32))


with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    rom = work / "test.rom"

    def boot(code, model, extra="", limit=None, loads="", system="", cfg=None, monitor=None,
             options=()):
        image = bytearray(65536)
        image[:len(code)] = code
        image[0xfff0:0xfff5] = bytes.fromhex("ea 00 00 00 f0")
        rom.write_bytes(image)
        cpu = "80286" if model == "5170" else "8088"
        cfg = cfg or work / "test.cfg"
        cfg.write_text(f'''# Startup configuration
system {{ model="{model}" patch_bios_init=0 patch_bios_int19=0 {system} }}
cpu {{ model="{cpu}" }}
ram {{ address=0 size=192K }}
rom {{ address=0xf0000 size=64K }}
load {{ address=0xf0000 file="{rom}" }}
{loads}
terminal {{ driver="null" }}
video {{ device="cga" }}
{extra}
''')
        args = [binary, "-c", cfg, *options]
        if monitor is None:
            args.append("-R")
        return subprocess.run(args, cwd=work, input=monitor,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              timeout=10, preexec_fn=limit)

    # Return BL as the guest exit code.
    finish = bytes.fromhex("b7 00 b8 01 01 d5 00 f4")
    def expect_al(value):
        # CMP AL,value / MOV BL,0 / JE done / INC BL. Exit 1 on mismatch.
        return bytes([0x3c, value]) + bytes.fromhex("b3 00 74 02 fe c3") + finish

    success = bytes.fromhex("b3 00") + finish
    missing = work / "missing-bios.rom"
    result = boot(success, "5170", loads=f'load {{ address=0xf0000 file="{missing}" }}')
    check("missing BIOS prevents guest execution and names the file",
          result.returncode == 1 and b"loading failed" in result.stdout
          and os.fsencode(missing) in result.stdout)

    for label, section in (
        ("XT option ROM", f'rom {{ address=0xc8000 size=8K file="{missing}" }}'),
        ("VGA ROM", f'video {{ device="vga" rom {{ address=0xc0000 size=24K file="{missing}" }} }}'),
        ("EGA load", f'video {{ device="ega" load {{ address=0xc0000 file="{missing}" }} }}'),
    ):
        result = boot(success, "5160", loads=section)
        check(f"missing {label} stops startup and names the file",
              result.returncode == 1 and os.fsencode(missing) in result.stdout
              and b"machine creation failed" in result.stdout)

    for label, model, options in (
        ("system", "5177", ()), ("CPU", "5160", ("-p", "8089")),
        ("video", "5170", ("-g", "vvga")), ("terminal", "5160", ("-t", "invalid")),
    ):
        result = boot(success, model, options=options)
        check(f"unknown {label} stops startup before reset",
              result.returncode == 1 and b"machine creation failed" in result.stdout
              and os.fsencode(options[-1] if options else model) in result.stdout
              and b"segmentation fault" not in result.stdout)

    # Read CMOS base memory through ports 70h/71h after video setup.
    read_base = bytes.fromhex("b0 15 e6 70 e4 71")
    result = boot(read_base + expect_al(192), "5170")
    check("AT CMOS reports configured 192 KiB base RAM", result.returncode == 0)

    result = boot(success, "5160", options=("-p", "v20", "-s", "24", "-t", "null"))
    check("valid XT command line overrides remain effective",
          result.returncode == 0 and b"model=v20 speed=24X" in result.stdout)

    for npx in ("none", "8087"):
        # Select the RAM switches via port B and return port C's low nibble.
        read_ram = bytes.fromhex("b0 04 e6 61 e4 62 24 0f")
        result = boot(read_ram + expect_al(4), "5150", f'npx {{ model="{npx}" }}')
        check(f"5150 192 KiB RAM switches with {npx}", result.returncode == 0)

    # Different first sectors expose both failed swaps and search-path fallback.
    files, media = work / "files", work / "media"
    files.mkdir()
    media.mkdir()
    for image, marker in ((work / "original.img", b"A"), (media / "other.img", b"B"),
                          (work / "other.img", b"C"), (files / "other.img", b"D")):
        image.write_bytes(marker.ljust(360 * 1024, b"\0"))
    storage = 'disk { drive=0 type="auto" file="original.img" }'
    share = f'privilege.path="{files}"'
    floppy = f'storage.path="{media}"'
    grants = share + "\n" + floppy
    source = Path(__file__).resolve().parent / "asm" / "tpriv.asm"
    program = work / "priv.bin"

    read_write = "privileged.read=true privileged.write=true"
    all_access = read_write + " privileged.mount=true privileged.control=true"

    def permissions(label, paths, *, access=all_access, control=True, save=False, insert=False,
                    writable=False, screen=False, cfg_dir=files, select=False, system="",
                    picture_name="guest.ppm",
                    names=("current.cfg", "legacy.cfg", "other.img")):
        cfg = cfg_dir / "test.cfg"
        subprocess.run(["nasm", "-f", "bin", "-Isrc/", "-Isrc/arch/ibmpc/",
                        f"-DCONTROL={int(control)}", f"-DSAVE={int(save)}", f"-DINSERT={int(insert)}",
                        f"-DWRITABLE={int(writable)}", f"-DSCREEN={int(screen)}",
                        f"-DSTORAGE={int(insert or select)}",
                        "-o", program, source], check=True)
        arguments = [os.fsencode(n) for n in (*names, picture_name)]
        assert all(len(n) < 256 for n in arguments)
        code = program.read_bytes() + b"".join(n.ljust(256, b"\0") for n in arguments)
        for model in ("5160", "5170"):
            outputs = [files / name for name in names[:2]]
            picture = files / picture_name
            image = media / "other.img"
            if insert and not writable:
                image = media / names[2]
            else:
                with image.open("r+b") as fp:
                    fp.seek(512)
                    fp.write(b"\0")
            for path in outputs + [picture]:
                path.write_bytes(b"untouched")
            result = boot(code, model, "\n".join((storage, paths, access)), system=system, cfg=cfg)
            check(f"{model} {label} guest controls and mounted media", result.returncode == 0)
            with image.open("rb") as fp:
                fp.seek(512)
                check(f"{model} {label} floppy write permission",
                      fp.read(1) == (b"W" if writable else b"\0"))
            for path in outputs:
                data = path.read_bytes()
                exported = b"system {" in data and b"# Startup configuration" not in data
                check(f"{model} {label} {path.name} guest save",
                      exported if save else data == b"untouched")
            data = picture.read_bytes()
            check(f"{model} {label} guest screenshot",
                  data.startswith(b"P6\n") if screen else data == b"untouched")
            check(f"{model} {label} no writes in working directory",
                  not any((work / f).exists() for f in ("current.cfg", "legacy.cfg", "guest.ppm")))

    permissions("default", grants, access="", control=False)
    permissions("obsolete flag", grants, access="", system="privileged=true", control=False)
    permissions("all off", grants, control=False,
                access="privileged.read=false privileged.write=false privileged.mount=false privileged.control=false")
    permissions("control only", grants, access="privileged.control=true")
    permissions("control and mount", grants, access="privileged.control=true privileged.mount=true",
                insert=True, writable=True)
    permissions("control disabled", grants, control=False,
                access=read_write + " privileged.mount=true privileged.control=false",
                save=True, screen=True, insert=True, writable=True)
    permissions("missing paths", "")
    permissions("empty paths", 'privilege.path="" storage.path=""')
    permissions("relative paths", 'privilege.path="files" storage.path="media"')
    permissions("unavailable roots",
                f'privilege.path="{work}/missing" storage.path="{work}/missing"')
    permissions("read only", grants, access="privileged.read=true", control=False)
    permissions("no mount", grants, access=read_write, control=False, save=True, screen=True)
    permissions("mount disabled", grants, access=read_write + " privileged.mount=false",
                control=False, save=True, screen=True)
    permissions("mount with old key", f'privileged.storage.path="{media}"',
                access="privileged.mount=true", control=False, insert=True, writable=True)
    permissions("storage explicitly empty", f'storage.path="" privileged.storage.path="{media}"',
                access="privileged.mount=true", control=False)
    permissions("mount only", floppy, access="privileged.mount=true",
                control=False, insert=True, writable=True)
    permissions("mount without read", grants, access="privileged.mount=true privileged.write=true",
                control=False, save=True, screen=True, insert=True, writable=True)
    permissions("mount without write", grants, access="privileged.read=true privileged.mount=true",
                control=False, insert=True, writable=True)
    permissions("mount without storage", share, access="privileged.mount=true", control=False)
    permissions("mount only with both roots", grants,
                access="privileged.read=false privileged.write=false privileged.mount=true",
                control=False, insert=True, writable=True)
    # Host filesystem protection still applies when mounting is permitted.
    protected = media / "locked.img"
    protected.write_bytes(b"B".ljust(360 * 1024, b"\0"))
    protected.chmod(0o444)
    if not os.access(protected, os.W_OK):
        permissions("host read-only image", floppy, access="privileged.mount=true",
                    control=False, insert=True, names=("current.cfg", "legacy.cfg", "locked.img"))
    protected.chmod(0o644)
    permissions("write only", grants, access="privileged.write=true", control=False, save=True, screen=True)
    permissions("files only", share, save=True, screen=True)
    permissions("save in place", share, access="privileged.write=true",
                control=False, save=True, screen=True, names=("test.cfg", "copy.cfg", "other.img"))
    permissions("media only", floppy, insert=True, writable=True)
    permissions("independent roots", grants, save=True, insert=True, writable=True, screen=True)
    permissions("alternate spelling",
                f'priviledge.path="{files}" priviledged.storage.path="{media}"',
                save=True, insert=True, writable=True, screen=True)
    (files / "sub").mkdir()
    (media / "sub").mkdir()
    (media / "sub/other.img").write_bytes((media / "other.img").read_bytes())
    permissions("nested filenames", grants, select=True, picture_name="sub/guest.ppm",
                names=("sub/a.cfg", "./b.cfg", "sub/other.img"))
    permissions("absolute filenames", grants, select=True, picture_name=files / "guest.ppm",
                names=(files / "a.cfg", files / "b.cfg", media / "other.img"))
    permissions("DOS paths", grants, select=True, picture_name=r"sub\guest.ppm",
                names=(r"sub\a.cfg", "A:b.cfg", r"sub\other.img"))
    # All three source configurations have the same basename.
    permissions("nested source", share, screen=True, cfg_dir=files / "sub")
    permissions("outside source", grants, insert=True, writable=True, screen=True, cfg_dir=work)
    permissions("outside destination", grants, screen=True, select=True,
                names=("../outside.cfg", work / "outside2.cfg", files / "other.img"))
    if os.name == "posix":
        (files / "link.cfg").symlink_to(work / "outside.cfg")
        (files / "link").symlink_to(work)
        (media / "link.img").symlink_to(work / "other.img")
        permissions("links", grants, screen=True, select=True,
                    names=("link.cfg", "link/out.cfg", "link.img"))

    # Host monitor input retains access independently of guest permissions.
    get_boot = bytes.fromhex("b8 03 07 d5 00")  # PCE_HOOK_GET_BOOT
    result = boot(get_boot + expect_al(1), "5160", monitor=b"m emu.disk.boot 1\ng\nq\n")
    check("host monitor can change the boot drive with guest control off", result.returncode == 0)
    # Use INT 13h to read the first sector of the monitor-selected disk.
    read_disk = bytes.fromhex("31 c0 8e c0 bb 00 06 b9 01 00 31 d2 b8 01 02 66 66 cd 13 26 8a 07")
    result = boot(read_disk + expect_al(ord("C")), "5160", storage, monitor=(
        b"m emu.config.save files/sub/monitor.cfg\nm disk.insert ./other.img\ng\nq\n"))
    saved = files / "sub/monitor.cfg"
    check("host monitor can save with default guest permissions",
          result.returncode == 0 and saved.is_file() and b"system {" in saved.read_bytes())
    check("host monitor can change media with default guest permissions",
          result.returncode == 0 and b"inserting disk 0" in result.stdout
          and b"failed to open image" not in result.stdout)

    nvram = work / "guest.nvr"
    cmos = f'cmos {{ file="{nvram}" sync_rtc_on_start=0 }}'
    # Write a sentinel to CMOS byte 38h then read it on the next launch.
    select = bytes.fromhex("b0 38 e6 70")
    result = boot(select + bytes.fromhex("b0 2a e6 71") + success, "5170", cmos)
    check("CMOS save succeeds", result.returncode == 0 and nvram.is_file() and nvram.stat().st_size == 64)
    result = boot(select + bytes.fromhex("e4 71") + expect_al(42), "5170", cmos)
    check("CMOS survives reopen", result.returncode == 0)

    if os.name == "posix":
        before = nvram.read_bytes()
        result = boot(select + bytes.fromhex("b0 55 e6 71") + success,
                      "5170", cmos, limit_output_file)
        check("failed CMOS write preserves previous bytes", nvram.read_bytes() == before)
        check("failed CMOS write diagnosed", os.fsencode(nvram) in result.stdout
              and b"save CMOS" in result.stdout)

        # BH tells the guest which WD1003 completion status to expect.
        program = work / "write.bin"
        source = Path(__file__).resolve().parent / "asm" / "twdflush.asm"
        subprocess.run(["nasm", "-f", "bin", "-o", program, source], check=True)
        disk = work / "raw.img"
        headers = {
            "image": b"",
            "dosemu": (b"DOSEMU\0" + struct.pack("<4I", 1, 2, 1, 128)).ljust(128, b"\0"),
            "pce": struct.pack(">8I", 0x50494d47, 0, 512, 2, 1, 1, 2, 512).ljust(512, b"\0"),
        }
        for fmt, header in headers.items():
            storage = f'disk {{ drive=128 type="{fmt}" file="{disk}" c=1 h=1 s=2 }}\nwd1003 {{ drive0=128 }}'
            for expected, limit in ((0, None), (1, limit_output_file)):
                disk.write_bytes(header + bytes(1024))
                result = boot(bytes([0xb7, expected]) + program.read_bytes(), "5170", storage, limit)
                data = header + bytes(512) + (bytes(512) if expected else bytes([0x55]) * 512)
                check(f"{fmt} WD1003 write reports ERR={expected} and image agrees",
                      result.returncode == 0 and disk.read_bytes() == data)

sys.exit(bool(failures))
