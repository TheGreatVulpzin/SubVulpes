"""Check that the vendored OverRosa host files match the pin.

Run with python -I tools/ci/check_overrosa_pin.py from the repository root.
The pin is src/overrosa/PIN.txt: a "commit <sha>" line, then one
"<sha256>  <relative path>" line for each vendored file. A file whose hash
differs, a missing file, or a file that the pin does not list fails.
"""
import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / 'src' / 'overrosa'
PIN = TARGET / 'PIN.txt'


def problems():
    """Return the list of pin problems, empty when the module is not vendored yet."""
    if not TARGET.is_dir():
        return []
    bad = []
    if not PIN.is_file():
        return ['src/overrosa/PIN.txt: missing']
    lines = PIN.read_text(encoding='ascii').splitlines()
    if not lines or not lines[0].startswith('commit '):
        bad.append('src/overrosa/PIN.txt: the first line is not "commit <sha>"')
        return bad
    pinned = {}
    for line in lines[1:]:
        if not line.strip():
            continue
        parts = line.split('  ', 1)
        if len(parts) != 2:
            bad.append(f'src/overrosa/PIN.txt: bad line {line!r}')
            continue
        pinned[parts[1]] = parts[0]
    for rel, want in pinned.items():
        path = TARGET / rel
        if not path.is_file():
            bad.append(f'src/overrosa/{rel}: missing')
            continue
        got = hashlib.sha256(path.read_bytes()).hexdigest()
        if got != want:
            bad.append(f'src/overrosa/{rel}: the hash differs from the pin')
    for path in sorted(TARGET.rglob('*')):
        if path.is_file() and path.name != 'PIN.txt':
            rel = path.relative_to(TARGET).as_posix()
            if rel not in pinned:
                bad.append(f'src/overrosa/{rel}: not in the pin')
    return bad


def main():
    bad = problems()
    for name in bad:
        print(name)
    print(f'{len(bad)} pin problem(s)')
    return bool(bad)


if __name__ == '__main__':
    raise SystemExit(main())
