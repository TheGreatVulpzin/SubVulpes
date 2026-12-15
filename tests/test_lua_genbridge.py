"""A Lua plugin calls a native library through the Lua bridge that tools/sdk/gen_bridge.py wrote from the header of the library."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

BUILD = Path(sys.argv[1]).resolve()
SOURCE = Path(__file__).resolve().parent / "lua"
RUNNER = BUILD / "tests" / "sv-plugin-test.exe"
NATIVE = BUILD / "tests" / "genlib-fixture.dll"

cases = BUILD / "tests" / "cases"
cases.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="lua-genbridge-", dir=cases) as folder:
    root = Path(folder)
    plugins = root / "plugins"
    plugins.mkdir()
    shutil.copytree(SOURCE / "lua.genlib", plugins / "lua.genlib")
    library = plugins / "test.genlib"
    library.mkdir()
    shutil.copyfile(NATIVE, library / "genlib.dll")
    (library / "plugin.ini").write_text(
        "[plugin]\nid=test.genlib\nversion=0.1.0\nlibrary=genlib.dll\napi=1\ncapabilities=plugins\nlive=1\n", encoding="ascii")
    (plugins / "plugins.ini").write_text("[plugins]\ntest.genlib=enabled\nlua.genlib=enabled\n", encoding="ascii")
    (plugins / "native-approvals.ini").write_text(
        "[native]\ntest.genlib=" + hashlib.sha256(NATIVE.read_bytes()).hexdigest() + "\n", encoding="ascii")
    run = subprocess.run([str(RUNNER), "lua-genbridge"], cwd=root, capture_output=True, timeout=60)
    output = run.stdout.decode(errors="replace") + run.stderr.decode(errors="replace")
    print(output)
    assert run.returncode == 0, "The host test failed."
    required = (
        "[lua.genlib] gen lib: table nil",
        "[lua.genlib] gen add: 42 integer",
        "[lua.genlib] gen add negative: -3",
        "[lua.genlib] gen add float integral: 42",
        "[lua.genlib] gen add bad: the argument a must be an integer",
        "[lua.genlib] gen add range: the argument a is out of range",
        "[lua.genlib] gen add missing: the call add needs 2 arguments",
        "[lua.genlib] gen add text: the argument a must be an integer",
        "[lua.genlib] gen move: 2.0 4.0 6.0",
        "[lua.genlib] gen move half: 1.0",
        "[lua.genlib] gen move bad: the argument from needs the fields x, y and z",
        "[lua.genlib] gen move huge: the argument factor is out of range",
        "[lua.genlib] hello lua from owner 2",
        "[lua.genlib] gen greet length: 3",
        "[lua.genlib] gen greet bad: the argument name must be a text",
        "[lua.genlib] gen store: true",
        "[lua.genlib] gen load: box -5 123456789012 1.5 hello",
        "[lua.genlib] gen load position: 1.0 2.0 3.0",
        "[lua.genlib] gen load weights: 3 0.5 1.5 2.5",
        "[lua.genlib] gen load part: 3 0.25 2 1 2.5",
        "[lua.genlib] gen store small: true",
        "[lua.genlib] gen load small: min 0 nil 3 0",
        "[lua.genlib] gen store bad label: the field label must be a text",
        "[lua.genlib] gen store long label: the field label is too long",
        "[lua.genlib] gen store weights: the field weights needs 3 values",
        "[lua.genlib] gen store level: the field level is out of range",
        "[lua.genlib] gen store inner: the field a must be an integer",
        "[lua.genlib] gen store not a table: the argument item must be a table",
        "[lua.genlib] gen store slot: nil invalid 1",
        "[lua.genlib] gen load missing: nil not_found 6",
        "[lua.genlib] gen sum list: 10",
        "[lua.genlib] gen sum empty: 0",
        "[lua.genlib] gen sum bad: the argument values must be an integer",
        "[lua.genlib] gen sum not a list: the argument values must be a table",
        "[lua.genlib] gen sum parts: 3.75",
        "[lua.genlib] gen triple: 6",
        "[lua.genlib] gen triple count: the argument values needs 3 values",
        "[lua.genlib] gen two: 7 0.5",
        "[lua.genlib] gen code: nil conflict 4",
        "[lua.genlib] gen nothing: true",
        "[lua.genlib] gen kept: a borrowed service works only in the callback that borrowed it",
    )
    missing = [line for line in required if line not in output]
    assert not missing, "Missing lines:\n" + "\n".join(missing)
print("LUA_GENBRIDGE_PASS")
