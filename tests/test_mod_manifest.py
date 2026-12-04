"""The rules for a mod (kind=mod) seen from outside: the command --mod-validate-folder.

A mod is client data. It has no code, so every plugin key is refused, and the folder must stay data only.
"""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

BUILD = Path(sys.argv[1]).resolve()
SERVER = BUILD / 'subvulpes_server.exe'
CASES = BUILD / 'tests/cases'
CASES.mkdir(parents=True, exist_ok=True)
BASE = 'kind=mod\nside=client\nid=test.mod\nversion=0.1.0\nname=Test Mod\n'
checked = 0


def mod_folder(extra='', manifest=None, files=None, listing=None, folders=()):
    """Make a mod folder. "files" maps a path to bytes. "listing" is the text of files.txt, or None for a list that fits."""
    folder = Path(tempfile.mkdtemp(prefix='mod-', dir=CASES)).resolve()
    (folder / 'plugin.ini').write_text('[plugin]\n' + (manifest if manifest is not None else BASE) + extra, encoding='ascii')
    files = {'texture/desert.png': b'png-bytes'} if files is None else files
    for name, data in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for name in folders:
        (folder / name).mkdir(parents=True, exist_ok=True)
    if listing is None:
        listing = ''.join('%s %d %s\n' % (hashlib.sha256(data).hexdigest(), len(data), name) for name, data in files.items())
    if listing:
        (folder / 'files.txt').write_text(listing, encoding='ascii')
    return folder


def run(command, folder):
    result = subprocess.run([str(SERVER), command, str(folder)], capture_output=True, text=True, timeout=30)
    return result.returncode, result.stdout + result.stderr


def accept(*needles, **kwargs):
    global checked
    code, output = run('--mod-validate-folder', mod_folder(**kwargs))
    assert code == 0 and output.startswith('MOD\t') and all(n in output for n in needles), (kwargs, code, output)
    checked += 1
    return output


def refuse(key, **kwargs):
    global checked
    code, output = run('--mod-validate-folder', mod_folder(**kwargs))
    assert code == 1 and f'INVALID\t{key}\t' in output and 'MOD\t' not in output, (kwargs, code, output)
    checked += 1
    return output


# A good mod. The line starts with the id, the version, the name, the file count and the byte count.
accept('test.mod\t0.1.0\tTest Mod\t1\t9')
accept('test.mod', extra='min_api=3\nauthor=Someone\nlicense=MIT\ndescription=A texture.\nhomepage=https://example.com\ntags=texture,desert\n')
# A mod must say kind=mod. Without it the manifest is a plugin manifest.
refuse('api', manifest='id=test.mod\nversion=1\nname=Default Kind\n')
accept(files={}, listing='')
accept('	5	', files={'data/city.sbc': b'c', 'data/building/b1.sbb': b'b', 'data/block/k.sbl': b'k', 'sound/s.wav': b'w', 'model/m.csm': b'm'})

# A bad id, and the keys of a plugin.
refuse('id', manifest=BASE.replace('test.mod', 'Bad Id'))
refuse('id', manifest=BASE.replace('test.mod', '..'))
refuse('id', manifest=BASE.replace('test.mod', 'a..b'))
refuse('id', manifest=BASE.replace('test.mod', 'con'))
refuse('id', manifest=BASE.replace('id=test.mod\n', ''))
refuse('version', manifest=BASE.replace('0.1.0', 'bad version!'))
refuse('name', manifest=BASE.replace('name=Test Mod\n', ''))
for key in ('library=x.dll', 'api=1', 'live=1', 'runtime=native', 'capabilities=read', 'role=plugin', 'dependencies=other.mod',
            'conflicts=other.mod', 'unsafe_events=1', 'entry=main.lua', 'server_min=0.1.1'):
    refuse(key.split('=')[0], extra=key + '\n')
refuse('settings', extra='[setting.volume]\ntype=int\n')
refuse('side', manifest=BASE.replace('side=client', 'side=server'))
refuse('side', manifest=BASE.replace('side=client', 'side=both'))
refuse('kind', manifest=BASE.replace('kind=mod', 'kind=bundle'))
refuse('api', manifest=BASE.replace('kind=mod', 'kind=plugin'))
for value in ('0', '1001', 'x', '-1', '', '1.5', '99999'):
    refuse('min_api', extra='min_api=%s\n' % value)

# The mods that a mod needs: an id, then an optional lowest version, separated by commas.
accept('test.mod', extra='requires=base.pack\n')
accept('test.mod', extra='requires=base.pack 1.2.0, other.pack 0.1\n')
for value in ('Bad Id', 'test.mod', 'a 1.0, a 2.0', 'a x.y', 'a 1.', '', ',', 'a,,b', 'a 1 2',
              ','.join('m%d' % n for n in range(9))):
    refuse('requires', extra='requires=%s\n' % value)
accept('test.mod', extra='requires=%s\n' % ','.join('m%d' % n for n in range(8)))
code, output = run('--plugin-validate-folder', mod_folder(extra='requires=a\n', manifest='id=t.p\nversion=1\nlibrary=x.dll\napi=1\nlive=1\n'))
assert code == 1 and 'INVALID\trequires\t' in output, (code, output)
checked += 1

# A path with "..", and other paths that leave the folder. The list is data from outside, so each line is checked.
digest = hashlib.sha256(b'x').hexdigest()
for path in ('../x.png', 'texture/../x.png', 'a/../../x.png', '/x.png', 'C:/x.png', 'texture\\x.png', 'texture//x.png',
             'texture/.hidden.png', 'texture/x.png.', '.', 'a/b/c/d/e/f.png'):
    refuse('path', listing='%s 1 %s\n' % (digest, path), files={})
refuse('scripts', listing='%s 1 scripts/run.lua\n' % digest, files={})
refuse('files.txt', listing='nothex 1 x.png\n', files={})
refuse('files.txt', listing='%s x x.png\n' % digest, files={})
refuse('files.txt', listing='%s 1\n' % digest, files={})
refuse('files.txt', listing='%s 1 texture/missing.png\n' % digest, files={'texture/other.png': b'x'})
refuse('files.txt', listing='%s 5 texture/a.png\n' % digest, files={'texture/a.png': b'x'})
refuse('files.txt', listing='%s 1 texture/a.png\n' % digest.upper(), files={'texture/a.png': b'x'})

# A scripts folder, in any case, and a file of code.
refuse('scripts', folders=['scripts'])
refuse('scripts', files={'Scripts/run.lua': b'print(1)'}, listing='')
refuse('scripts', folders=['texture/scripts'])
refuse('file', files={'texture/a.png': b'x', 'tool.exe': b'MZ'}, listing='')
refuse('file', files={'plugin.dll': b'MZ'}, listing='')
refuse('file', files={'data/x.lua': b'x'}, listing='')
refuse('file', files={'pack.zip': b'PK'}, listing='')
refuse('path', files={'texture/bad name!.png': b'x'}, listing='')
refuse('path', files={'a/b/c/d/e/f.png': b'x'}, listing='')

# A link in the folder (a junction) is refused.
target = Path(tempfile.mkdtemp(prefix='target-', dir=CASES)).resolve()
folder = mod_folder(files={}, listing='')
subprocess.run(['cmd', '/c', 'mklink', '/J', str(folder / 'texture'), str(target)], capture_output=True, check=True)
code, output = run('--mod-validate-folder', folder)
assert code == 1 and 'INVALID\tlink\t' in output, (code, output)
checked += 1

# A mod is not a plugin, and a plugin is not a mod. The plugin check never loads a mod.
code, output = run('--plugin-validate-folder', mod_folder())
assert code == 1 and 'INVALID\tkind\t' in output, (code, output)
checked += 1
plugin = Path(tempfile.mkdtemp(prefix='plugin-', dir=CASES)).resolve()
(plugin / 'plugin.ini').write_text('[plugin]\nid=test.plugin\nversion=0.1.0\nlibrary=fixture.dll\napi=1\nlive=1\n', encoding='ascii')
code, output = run('--mod-validate-folder', plugin)
assert code == 1 and 'INVALID\tkind\t' in output, (code, output)
checked += 1

# The report names the key and never repeats a value.
output = refuse('library', extra='library=secretvalue.dll\n')
assert 'secretvalue' not in output, 'The report repeated a value.'
output = refuse('path', listing='%s 1 ../leakxyz.png\n' % digest, files={})
assert 'leakxyz' not in output, 'The report repeated a path.'

print(f'MOD_MANIFEST_PASS {checked}')
