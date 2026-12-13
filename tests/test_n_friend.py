"""Run the bot teammate mask checks (N83) with a real native plugin."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

build = Path(sys.argv[1]).resolve()
binary = build / "tests" / "n-friend-fixture.dll"
for mode in ("normal", "reuse", "reset"):
    with tempfile.TemporaryDirectory(prefix="n-friend-", dir=build / "tests") as folder:
        root = Path(folder)
        module = root / "plugins" / "test.nfriend"
        module.mkdir(parents=True)
        shutil.copyfile(binary, module / "friend.dll")
        (module / "plugin.ini").write_text(
            "[plugin]\nid=test.nfriend\nversion=0.1.0\nlibrary=friend.dll\napi=1\n"
            "capabilities=read,ai,props\nlive=1\n", encoding="ascii")
        # "enabled", not "required": the normal mode disables the plugin while the world goes on.
        (root / "plugins" / "plugins.ini").write_text("[plugins]\ntest.nfriend=enabled\n", encoding="ascii")
        (root / "plugins" / "native-approvals.ini").write_text(
            "[native]\ntest.nfriend=" + hashlib.sha256(binary.read_bytes()).hexdigest() + "\n", encoding="ascii")
        arguments = [str(build / "tests" / "sv-n-friend-test.exe")]
        if mode != "normal":
            arguments.append("--" + mode)
        result = subprocess.run(arguments, cwd=root,
                                capture_output=True, text=True, timeout=60)
        print(result.stdout, end="")
        print(result.stderr, end="", file=sys.stderr)
        marker = {"normal": "N_FRIEND_PASS", "reuse": "N_FRIEND_REUSE_PASS", "reset": "N_FRIEND_RESET_PASS"}[mode]
        assert result.returncode == 0 and marker in result.stdout
