"""Run the input override checks (N81) with two real native plugins."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

build = Path(sys.argv[1]).resolve()
plugins = {"test.ninput": build / "tests" / "n-input-fixture.dll", "test.ninputb": build / "tests" / "n-input-other.dll"}
modes = {
    "normal": ("read,write,ai,props,player_input", "N_INPUT_PASS"),
    "missing-player-input": ("read,write,ai,props", "N_INPUT_PLAYER_CAP_PASS"),
    "missing-ai": ("read,write,props,player_input", "N_INPUT_AI_CAP_PASS"),
    "missing-read": ("write,ai,props,player_input", "N_INPUT_READ_CAP_PASS"),
    "reset": ("read,write,ai,props,player_input", "N_INPUT_CLEANUP_PASS --reset"),
    "stop": ("read,write,ai,props,player_input", "N_INPUT_CLEANUP_PASS --stop"),
    "leave": ("read,write,ai,props,player_input", "N_INPUT_CLEANUP_PASS --leave"),
}
for mode, (capabilities, marker) in modes.items():
    with tempfile.TemporaryDirectory(prefix="n-input-", dir=build / "tests") as folder:
        root = Path(folder)
        approvals = "[native]\n"
        enabled = "[plugins]\n"
        for plugin_id, binary in plugins.items():
            module = root / "plugins" / plugin_id
            module.mkdir(parents=True)
            shutil.copyfile(binary, module / "input.dll")
            (module / "plugin.ini").write_text(
                f"[plugin]\nid={plugin_id}\nversion=0.1.0\nlibrary=input.dll\napi=1\n"
                f"capabilities={capabilities}\nlive=1\n", encoding="ascii")
            approvals += f"{plugin_id}={hashlib.sha256(binary.read_bytes()).hexdigest()}\n"
            # "enabled", not "required": the stop mode disables a plugin while the world goes on.
            enabled += f"{plugin_id}=enabled\n"
        (root / "plugins" / "plugins.ini").write_text(enabled, encoding="ascii")
        (root / "plugins" / "native-approvals.ini").write_text(approvals, encoding="ascii")
        arguments = [str(build / "tests" / "sv-n-input-test.exe")]
        if mode != "normal":
            arguments.append("--" + mode)
        result = subprocess.run(arguments, cwd=root, capture_output=True, text=True, timeout=60)
        print(result.stdout, end="")
        print(result.stderr, end="", file=sys.stderr)
        assert result.returncode == 0 and marker in result.stdout, mode
