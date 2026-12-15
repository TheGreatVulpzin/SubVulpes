"""Lua plugins that offer and use services, and a Lua plugin that calls a native library through the generated binding."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

BUILD = Path(sys.argv[1]).resolve()
SOURCE = Path(__file__).resolve().parent / "lua"
RUNNER = BUILD / "tests" / "sv-plugin-test.exe"
NATIVE = BUILD / "tests" / "ayalog-fixture.dll"
BRIDGE = BUILD / "tests" / "bridge-fixture.dll"

cases = BUILD / "tests" / "cases"
cases.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="lua-services-", dir=cases) as folder:
    root = Path(folder)
    plugins = root / "plugins"
    plugins.mkdir()
    for name in ("svc.lib", "svc.user", "lua.aya", "lua.bridge"):
        shutil.copytree(SOURCE / name, plugins / name)
    native = plugins / "sv.ayalog"
    native.mkdir()
    shutil.copyfile(NATIVE, native / "ayalog.dll")
    (native / "plugin.ini").write_text(
        "[plugin]\nid=sv.ayalog\nversion=0.1.0\nlibrary=ayalog.dll\napi=1\ncapabilities=plugins\nlive=1\n", encoding="ascii")
    library = plugins / "test.bridge"
    library.mkdir()
    shutil.copyfile(BRIDGE, library / "bridge.dll")
    (library / "plugin.ini").write_text(
        "[plugin]\nid=test.bridge\nversion=0.1.0\nlibrary=bridge.dll\napi=1\ncapabilities=plugins\nlive=1\n", encoding="ascii")
    (plugins / "plugins.ini").write_text(
        "[plugins]\nsv.ayalog=enabled\ntest.bridge=enabled\nsvc.lib=enabled\nsvc.user=enabled\nlua.aya=enabled\nlua.bridge=enabled\n",
        encoding="ascii")
    (plugins / "native-approvals.ini").write_text(
        "[native]\nsv.ayalog=" + hashlib.sha256(NATIVE.read_bytes()).hexdigest() +
        "\ntest.bridge=" + hashlib.sha256(BRIDGE.read_bytes()).hexdigest() + "\n", encoding="ascii")
    run = subprocess.run([str(RUNNER), "lua-services"], cwd=root, capture_output=True, timeout=60)
    output = run.stdout.decode(errors="replace") + run.stderr.decode(errors="replace")
    print(output)
    assert run.returncode == 0, "The host test failed."
    required = (
        "[svc.lib] provide: true nil nil",
        "[svc.lib] provide again: nil conflict",
        "[svc.lib] provide other name: nil denied",
        "[svc.user] add: 42",
        "[svc.user] echo number 1.5 string text bool true",
        "[svc.user] table a=1 c=x b1=3 b2=4 t10=true",
        "[svc.user] many: 1,2,3",
        # The function of the service logs with the owner of the caller.
        "[svc.user] hello from the service: world",
        "[svc.user] boom: false main.lua:8: service boom",
        "[svc.user] func result: false a function cannot go to another plugin",
        "[svc.user] func argument: false a function cannot go to another plugin",
        "[svc.user] deep table: false a table for a service has at most 4 levels",
        "[svc.user] big table: false a table for a service has at most 1024 values",
        "[svc.user] cycle: false a table for a service has at most 4 levels",
        "[svc.user] cmd in service: main.lua:13: this call is not allowed inside a service call",
        # A provider that runs already cannot be called again.
        "[svc.user] relay: no user: state",
        "[svc.user] wrong version: incompatible",
        "[svc.user] unknown: not_found",
        "[svc.user] borrow add: 3",
        "[svc.user] kept borrow: false a borrowed service works only in the callback that borrowed it",
        # A loop in a service stops with the work limit of the caller, and the service works after it.
        "[svc.user] work limit",
        "[svc.user] count: 3",
        # The generated binding of a native library.
        "[lua.aya] RECORD kind=0 action=luatest actor=0 target=0 result=0 detail=from lua",
        "[lua.aya] record: true nil nil",
        "[lua.aya] bad record: nil invalid 1",
        # The bridge of a native library, with every part of the interface of the values.
        "[lua.bridge] add: 42 integer",
        "[lua.bridge] add float integral: 42",
        "[lua.bridge] add bad: add needs two integers",
        "[lua.bridge] echo: abc 7 3 10,30 2.5 true",
        "[lua.bridge] echo no list: nil",
        "[lua.bridge] echo bad: the field name must be a text",
        "[lua.bridge] echo function field: only nil, booleans, numbers, texts and tables can go to a library",
        "[lua.bridge] many parts: 1 two true",
        "[lua.bridge] code: nil conflict 4",
        "[lua.bridge] text bad: text needs a text",
        "[lua.bridge] text with zero byte: text needs a text",
        "[lua.bridge] pool: nil limit 3",
        "[lua.bridge] bridge owner 6",
        "[lua.bridge] nothing: nil",
        "[lua.bridge] bridge kept: a borrowed service works only in the callback that borrowed it",
        "[lua.aya] number action: false the field action must be a text",
    )
    missing = [line for line in required if line not in output]
    assert not missing, "Missing lines:\n" + "\n".join(missing)
print("LUA_SERVICES_PASS")
