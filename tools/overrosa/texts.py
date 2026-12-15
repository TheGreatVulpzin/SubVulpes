#!/usr/bin/env python3
"""Collects and applies the texts of the OverRosa feature.

Use:
    python -I tools/overrosa/texts.py collect [file]   # default build/overrosa-texts.txt
    python -I tools/overrosa/texts.py apply <file>

The collect step writes every user-facing text of the OverRosa feature, one per line, with an id.
The owner edits the right side and sends the file back. The apply step replaces each changed text in
the source. A fingerprint in the file refuses an old text file after the source changed.
"""
import hashlib
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUT = ROOT / 'build' / 'overrosa-texts.txt'

# Files whose human-readable strings all go into the file.
AUTO_FILES = [
    'src/server/overrosa_glue.c',
    'tools/launcher/LauncherOverRosa.cs',
]

# Files with a fixed list: only the OverRosa texts, not the rest of the launcher.
CURATED = {
    'tools/launcher/LauncherPlugins.cs': [
        'My Plugins',
        'Install Mod…',
        'Mod',
        'Category',
        'Required',
        'On',
        'Off',
        'This server',
        'Mod · v',
        'Id: ',
        'Folder: overrosa/mods/',
        'This mod brings map files, so it is always required.',
        'No map file.',
        'Download: ',
    ],
    'tools/launcher/LauncherSettings.cs': [
        'Plugins & Mods',
        'My Plugins & Mods',
        'My Plugins',
        'OverRosa Compatibility',
        'Show the Player List Publicly',
        'Allow Vanilla Clients',
        'If Not Allowed',
        'Holding Game Text',
        'Refusal Text',
        'Map',
        'Default',
        'Refuse',
        'Holding Game',
        ' (off)',
        'Cannot write the OverRosa files: ',
        'This server does not take this client.',
    ],
}

# A text that other screens share. It stays as it is.
SKIP = {'Restart required'}

LITERAL = re.compile(r'"((?:[^"\\]|\\.)*)"')


def unescape(text):
    out, i = [], 0
    simple = {'n': '\n', 'r': '\r', 't': '\t', '"': '"', '\\': '\\', '0': '\0'}
    while i < len(text):
        c = text[i]
        if c == '\\' and i + 1 < len(text):
            out.append(simple.get(text[i + 1], text[i + 1]))
            i += 2
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def escape(text):
    return (text.replace('\\', '\\\\').replace('"', '\\"')
            .replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t'))


def wanted(text):
    if not text or text in SKIP or '%' in text or '|' in text:
        return False
    if any(c in text for c in '\n\r\t'):
        return False
    if ' ' in text:
        return True
    return len(text) >= 2 and text[0].isupper()


def literals(text):
    """The string literals of a source with their spans and their decoded text."""
    found = []
    for match in LITERAL.finditer(text):
        found.append((match.start(), match.end(), unescape(match.group(1))))
    return found


def entries():
    """The list of (id, relative file, text) in a stable order."""
    result = []
    for name in AUTO_FILES:
        path = ROOT / name
        text = path.read_text(encoding='utf-8')
        seen = set()
        for _, _, value in literals(text):
            if not wanted(value) or value in seen:
                continue
            seen.add(value)
            result.append((name, value))
    for name, wanted_texts in CURATED.items():
        text = (ROOT / name).read_text(encoding='utf-8')
        present = {value for _, _, value in literals(text)}
        for value in wanted_texts:
            if value not in present:
                raise SystemExit(f'the text is not found in {name}: {value!r}')
            result.append((name, value))
    seen_ids = {}
    final = []
    for name, value in result:
        prefix = 'glue' if name.endswith('overrosa_glue.c') else (
            'ro' if name.endswith('LauncherOverRosa.cs') else 'ui')
        seen_ids[prefix] = seen_ids.get(prefix, 0) + 1
        final.append((f'{prefix}.{seen_ids[prefix]}', name, value))
    return final


def fingerprint():
    """A hash of the id, the file and the text of each entry. A code change does not break it."""
    digest = hashlib.sha256()
    for entry_id, name, value in entries():
        digest.update((entry_id + '\t' + name + '\t' + value + '\n').encode('utf-8'))
    return digest.hexdigest()


def collect(target):
    target.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        '# OverRosa texts',
        '# Edit only the text after " = ". Keep the id and the order.',
        '# Send this file back to reapply the texts.',
        '# The default holding text appears twice: in the server file (glue) and in the launcher file (ro).',
        '# Keep the two values the same.',
        f'# fingerprint: {fingerprint()}',
        '',
    ]
    current = None
    for entry_id, name, value in entries():
        if name != current:
            current = name
            lines.append(f'[{name}]')
        lines.append(f'{entry_id} = {value}')
    target.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print(f'{target} written')


def apply(path, force=False):
    content = Path(path).read_text(encoding='utf-8')
    match = re.search(r'^# fingerprint: ([0-9a-f]{64})$', content, re.MULTILINE)
    if match is None:
        raise SystemExit('the file has no fingerprint; collect it again')
    if match.group(1) != fingerprint() and not force:
        raise SystemExit('the sources changed since the collect; collect the texts again')
    current = {entry_id: (name, value) for entry_id, name, value in entries()}
    changed = {}
    for line in content.splitlines():
        if not line or line.startswith(('#', '[')) or ' = ' not in line:
            continue
        entry_id, new = line.split(' = ', 1)
        entry = current.get(entry_id)
        if entry is None:
            raise SystemExit(f'unknown id: {entry_id}')
        name, old = entry
        if new == old:
            continue
        if any(c in new for c in '\n\r'):
            raise SystemExit(f'{entry_id}: a text must stay on one line')
        changed.setdefault(name, []).append((old, new))
    for name, pairs in changed.items():
        path_in = ROOT / name
        text = path_in.read_text(encoding='utf-8')
        spans = literals(text)
        edits = []
        for old, new in pairs:
            hits = [span for span in spans if span[2] == old]
            if not hits:
                raise SystemExit(f'{name}: cannot find {old!r}')
            for start, end, _ in hits:
                edits.append((start, end, '"' + escape(new) + '"'))
        # Replace from the end, so that the earlier spans keep their positions.
        for start, end, replacement in sorted(edits, reverse=True):
            text = text[:start] + replacement + text[end:]
        path_in.write_text(text, encoding='utf-8', newline='')
        print(f'{name}: {len(edits)} text(s) written')
    if not changed:
        print('no change')


def main():
    force = '--force' in sys.argv
    args = [item for item in sys.argv[1:] if item != '--force']
    if not args or args[0] not in ('collect', 'apply'):
        raise SystemExit(__doc__)
    if args[0] == 'collect':
        collect(Path(args[1]) if len(args) > 1 else DEFAULT_OUT)
    else:
        if len(args) < 2:
            raise SystemExit('give the edited file: apply <file>')
        apply(args[1], force)


if __name__ == '__main__':
    main()
