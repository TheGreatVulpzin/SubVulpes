"""Test of the .svmod reader (docs/svmod.md).

It builds .svmod files in memory, runs the server executable with --mod-unpack in a fresh folder, and
checks the exit code and the files. Run after a normal build:

    python -I tests/svmod_test.py
"""
from pathlib import Path
import hashlib
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/server"
EXE = BUILD / "subvulpes_server.exe"
MAGIC = b"SVMD"
failures = 0


def check(name, ok, detail=""):
    global failures
    print(("PASS " if ok else "FAIL ") + name + ((" " + detail) if detail and not ok else ""), flush=True)
    if not ok:
        failures += 1


def build(entries, magic=MAGIC, version=1, count=None, reserved=0):
    """entries: a list of (name, bytes)."""
    if count is None:
        count = len(entries)
    header = magic + struct.pack("<III", version, count, reserved)
    table = b""
    blob = b""
    for name, data in entries:
        raw = name.encode()
        table += struct.pack("<I", len(raw)) + raw + struct.pack("<I", len(data)) + hashlib.sha256(data).digest()
        blob += data
    return header + table + blob


def good_entries():
    return [
        ("mod.ini", b"id=demo.gun\nname=Demo Gun\nversion=1.0\nmin_api=1\n"),
        ("texture/desert01.png", b"\x89PNG\r\n\x1a\nfake"),
    ]


def flip_last(data):
    return data[:-1] + bytes([data[-1] ^ 1])


def run(folder, svmod):
    result = subprocess.run([str(EXE), "--mod-unpack", str(svmod)], cwd=folder,
                            capture_output=True, text=True, timeout=60)
    return result.returncode, result.stdout + result.stderr


def unpack(folder, svmod):
    (folder / "work").mkdir(parents=True, exist_ok=True)
    target = folder / "work" / "mod.svmod"
    target.write_bytes(svmod)
    return run(folder / "work", target)


def main():
    if not EXE.is_file():
        print(f"build {EXE} first", file=sys.stderr)
        return 1

    base = ROOT / "build/svmod_test"
    if base.exists():
        shutil.rmtree(base)
    base.mkdir(parents=True)

    # A good mod unpacks.
    folder = base / "good"
    folder.mkdir()
    code, out = unpack(folder, build(good_entries()))
    check("a good mod unpacks", code == 0, out[-300:])
    check("the mod folder has the files",
          (folder / "work/overrosa/mods/demo.gun/mod.ini").is_file() and
          (folder / "work/overrosa/mods/demo.gun/texture/desert01.png").is_file())

    # An existing mod folder is not replaced.
    code, out = unpack(folder, build(good_entries()))
    check("an existing mod is not replaced", code != 0 and "already exists" in out, out[-300:])

    cases = [
        ("bad magic", build(good_entries(), magic=b"XXXX")),
        ("bad version", build(good_entries(), version=2)),
        ("reserved not zero", build(good_entries(), reserved=1)),
        ("zero entries", build(good_entries(), count=0)),
        ("dot-dot name", build(good_entries() + [("../evil.txt", b"x")])),
        ("backslash name", build([("mod.ini", b"id=demo.gun\n"), ("a\\b.txt", b"x")])),
        ("absolute name", build([("mod.ini", b"id=demo.gun\n"), ("/etc/passwd", b"x")])),
        ("drive letter", build([("mod.ini", b"id=demo.gun\n"), ("c:file.txt", b"x")])),
        ("bad hash", flip_last(build(good_entries()))),
        ("no mod.ini", build([("texture/desert01.png", b"x")])),
        ("duplicate name", build(good_entries() + [("texture/desert01.png", b"y")])),
        ("bad id", build([("mod.ini", b"id=Bad ID!\n"), ("a.txt", b"x")])),
        ("empty name", build([("", b"x")])),
        ("name too long", build([("mod.ini", b"id=demo.gun\n"), ("a" * 600 + ".txt", b"x")])),
        ("device name", build([("mod.ini", b"id=demo.gun\n"), ("sound/NUL.wav", b"x")])),
        ("device name COM1", build([("mod.ini", b"id=demo.gun\n"), ("com1", b"x")])),
        ("trailing dot", build([("mod.ini", b"id=demo.gun\n"), ("a.txt.", b"x")])),
        ("trailing space", build([("mod.ini", b"id=demo.gun\n"), ("a.txt ", b"x")])),
        ("same name in another case", build(good_entries() + [("Texture/Desert01.png", b"y")])),
        ("mod.ini in another case twice", build(good_entries() + [("MOD.INI", b"id=other.mod\n")])),
    ]
    for name, svmod in cases:
        folder = base / name.replace(" ", "_")
        folder.mkdir()
        code, out = unpack(folder, svmod)
        check(name, code != 0, out[-200:])
        check(name + " writes nothing", not (folder / "work/overrosa/mods").exists())

    # A link at the staging path is removed and not followed: the files behind it stay.
    folder = base / "junction"
    (folder / "work/overrosa/mods").mkdir(parents=True)
    outside = folder / "outside"
    outside.mkdir()
    (outside / "keep.txt").write_bytes(b"keep")
    link = folder / "work/overrosa/mods/svmod-staging"
    made = subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(outside)], capture_output=True, text=True)
    if made.returncode == 0:
        code, out = unpack(folder, build(good_entries()))
        check("a junction at the staging path is not followed", (outside / "keep.txt").is_file(), out[-200:])
        check("the mod unpacks after the junction", code == 0, out[-200:])
    else:
        print("SKIP the junction test (mklink failed)")

    print(f"{failures} checks failed" if failures else "svmod test passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
