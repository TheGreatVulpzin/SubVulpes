"""The limit tests of the Lua adapter: an endless loop, a memory bomb, a missing capability, an error in every callback and a
script that tries os.execute. Each call ends at once, with a reason in the log, and the host keeps its tick."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

BUILD = Path(sys.argv[1]).resolve()
SOURCE = Path(__file__).resolve().parent / "lua"
RUNNER = BUILD / "tests" / "sv-plugin-test.exe"
LIMIT_MS = 1000

cases = BUILD / "tests" / "cases"
cases.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="lua-limits-", dir=cases) as folder:
    root = Path(folder)
    plugins = root / "plugins"
    plugins.mkdir()
    for name in ("lua.test", "lua.sandbox", "lua.broken"):
        shutil.copytree(SOURCE / name, plugins / name)
    (plugins / "plugins.ini").write_text("[plugins]\nlua.test=enabled\nlua.sandbox=enabled\nlua.broken=enabled\n", encoding="ascii")
    run = subprocess.run([str(RUNNER), "lua-limits"], cwd=root, capture_output=True, timeout=120)
    output = run.stdout.decode(errors="replace") + run.stderr.decode(errors="replace")
    print(output)
    assert run.returncode == 0, "The host test failed."

    # Each limit ends its call in under one second.
    times = dict(re.findall(r"^TIME (\w+) (\d+)\s*$", output, re.M))
    assert len(times) == 12, times
    slow = {name: ms for name, ms in times.items() if int(ms) >= LIMIT_MS}
    assert not slow, f"Calls that took {LIMIT_MS} ms or more: {slow}"

    required = (
        # An error in a command is caught, and the log names the plugin.
        "[lua.test] main.lua:18: boom from lua",
        # A loop, a pattern, a memory bomb and the other budget breaks end with the work limit or the memory limit.
        "[lua.test] work limit",
        # The manifest has no write capability.
        "[lua.sandbox] capability: false",
        "this plugin has no access to sv.write (denied)",
        # The sandbox has no way out.
        "[lua.sandbox] sandbox 1: false",
        "[lua.sandbox] sandbox 11: false",
        # An error in every callback stops the plugin.
        "[lua.broken] Too many errors in one minute. The plugin stops",
        "BROKEN stops",
    )
    missing = [line for line in required if line not in output]
    assert not missing, "Missing lines:\n" + "\n".join(missing)
    # None of the escapes worked: no sandbox line reports success, and no program ran.
    assert not re.search(r"sandbox \d+: true", output), "A sandbox escape worked."
    assert "escaped" not in output, "A script ran a program or printed."
print("LUA_LIMITS_PASS")
