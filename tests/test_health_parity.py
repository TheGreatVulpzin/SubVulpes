"""The health commands exist in C and in Lua. One scenario passes for both, and the two runs write the same log."""
from pathlib import Path
import subprocess
import sys

BUILD = Path(sys.argv[1]).resolve()
ROOT = Path(__file__).resolve().parent.parent
SERVER = BUILD / 'subvulpes_server.exe'
RUNNER = BUILD / 'subvulpes_plugin_test.exe'
PROBE = BUILD / 'plugins/sv.probe'
SCRIPT = ROOT / 'tools/sdk/run_plugin_test.ps1'
SCENARIO = ROOT / 'examples/health/health.svtest'
CASES = BUILD / 'tests/cases'
CASES.mkdir(parents=True, exist_ok=True)
POWERSHELL = ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File']


def run(plugin, scenario):
    result = subprocess.run([*POWERSHELL, str(SCRIPT), '-Plugin', str(plugin), '-Scenario', str(scenario), '-Runner', str(RUNNER),
                             '-Probe', str(PROBE), '-ServerExe', str(SERVER), '-WorkDir', str(CASES)], capture_output=True, text=True, timeout=120)
    return result.returncode, result.stdout + result.stderr


outputs = {}
for name, plugin in (('C', BUILD / 'plugins/example.health'), ('Lua', ROOT / 'examples/health/lua')):
    code, output = run(plugin, SCENARIO)
    assert code == 0 and 'PASS health.svtest' in output, f'{name} plugin:\n{output}'
    outputs[name] = output

# The log lines of the two plugins are the same, apart from the line that names the runtime.
def commands(output):
    return [line for line in output.splitlines() if 'Healed' in line or 'Killed' in line or 'immortal' in line or 'No player' in line]

assert commands(outputs['C']) == commands(outputs['Lua']) and len(commands(outputs['C'])) >= 8, (outputs['C'], outputs['Lua'])

print('HEALTH_PARITY_PASS')
