"""Run the bot walk mode and walk scale checks (N80) with a real native plugin."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

build = Path(sys.argv[1]).resolve()
binary = build / "tests" / "n-run-fixture.dll"
for mode in ("normal", "reuse", "reset"):
    with tempfile.TemporaryDirectory(prefix="n-run-", dir=build / "tests") as folder:
        root = Path(folder)
        module = root / "plugins" / "test.nrun"
        module.mkdir(parents=True)
        shutil.copyfile(binary, module / "run.dll")
        (module / "plugin.ini").write_text(
            "[plugin]\nid=test.nrun\nversion=0.1.0\nlibrary=run.dll\napi=1\n"
            "capabilities=read,ai,props\nlive=1\n", encoding="ascii")
        # "enabled", not "required": the normal mode disables the plugin while the world goes on.
        (root / "plugins" / "plugins.ini").write_text("[plugins]\ntest.nrun=enabled\n", encoding="ascii")
        (root / "plugins" / "native-approvals.ini").write_text(
            "[native]\ntest.nrun=" + hashlib.sha256(binary.read_bytes()).hexdigest() + "\n", encoding="ascii")
        arguments = [str(build / "tests" / "sv-n-run-test.exe")]
        if mode != "normal":
            arguments.append("--" + mode)
        result = subprocess.run(arguments, cwd=root,
                                capture_output=True, text=True, timeout=60)
        print(result.stdout, end="")
        print(result.stderr, end="", file=sys.stderr)
        marker = {"normal": "N_RUN_PASS", "reuse": "N_RUN_REUSE_PASS", "reset": "N_RUN_RESET_PASS"}[mode]
        assert result.returncode == 0 and marker in result.stdout
