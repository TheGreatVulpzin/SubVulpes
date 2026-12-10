"""The generator of the Lua bridge: the shapes it refuses, its limits and its check mode."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
GENERATOR = ROOT / "tools" / "sdk" / "gen_bridge.py"
INCLUDE = ROOT / "src" / "plugins"
GOOD = ROOT / "tests" / "genbridge" / "sv_genlib.h"


def run(header, output, *extra):
    result = subprocess.run([sys.executable, "-I", str(GENERATOR), str(header), "-I", str(INCLUDE), "-o", str(output), *extra],
                            capture_output=True, text=True, timeout=60)
    return result.returncode, result.stdout + result.stderr


def library(functions, name="test.shape", count=1):
    lines = ['#include "sv_game.h"', '#define SV_SHAPE_API "%s"' % name, "#define SV_SHAPE_VERSION 1u", "typedef struct {",
             "    uint32_t size, version;"]
    lines += functions
    lines += ["} SvShape;"]
    return "\n".join(lines) + "\n"


with tempfile.TemporaryDirectory(prefix="gen-bridge-") as folder:
    root = Path(folder)
    out = root / "out"

    # A good header gives two files, and the same text each time.
    code, text = run(GOOD, out)
    assert code == 0, text
    first = {name: (out / name).read_text(encoding="utf-8") for name in ("sv_genlib_lua.c", "sv_genlib_lua.h")}
    code, text = run(GOOD, out, "--check")
    assert code == 0, "A new file must pass --check.\n" + text
    (out / "sv_genlib_lua.c").write_text(first["sv_genlib_lua.c"] + "/* edited */\n", encoding="utf-8")
    code, text = run(GOOD, out, "--check")
    assert code == 1 and "is old" in text, "An edited file must fail --check.\n" + text
    code, text = run(GOOD, out)
    assert code == 0 and (out / "sv_genlib_lua.c").read_text(encoding="utf-8") == first["sv_genlib_lua.c"]
    assert "sv_genlib_lua_provide" in first["sv_genlib_lua.h"]
    assert '"test.genlib.lua"' in first["sv_genlib_lua.c"]
    assert "Do not edit" in first["sv_genlib_lua.c"]

    # A shape that the generator does not know stops it with the name of the function.
    refused = {
        "a byte buffer": "SvResult (SV_CALL *write)(SvOwner caller, const void *data, uint32_t size);",
        "an output buffer": "SvResult (SV_CALL *read)(SvOwner caller, char *out, uint32_t capacity);",
        "a callback": "SvResult (SV_CALL *each)(SvOwner caller, void (*callback)(int), int x);",
        "no owner": "SvResult (SV_CALL *bare)(int x);",
    }
    for label, line in refused.items():
        header = root / "shape.h"
        header.write_text(library([line]), encoding="ascii")
        code, text = run(header, root / "shape-out")
        name = line.split("*")[1].split(")")[0]
        assert code == 1, label + " must stop the generator.\n" + text
        assert name in text and "by hand" in text, label + ": the message must name the function.\n" + text
        assert not (root / "shape-out" / "shape_lua.c").exists(), label + ": no file must be written."

    # The limits of a bridge.
    header = root / "shape.h"
    header.write_text(library(["SvResult (SV_CALL *f%d)(SvOwner caller);" % i for i in range(65)]), encoding="ascii")
    code, text = run(header, root / "shape-out")
    assert code == 1 and "at most 64" in text, text
    header.write_text(library(["SvResult (SV_CALL *%s)(SvOwner caller);" % ("n" * 64)]), encoding="ascii")
    code, text = run(header, root / "shape-out")
    assert code == 1 and "longer than 63" in text, text
    header.write_text(library([]), encoding="ascii")
    code, text = run(header, root / "shape-out")
    assert code == 1, text
    # Nine results are more than a call can give.
    header.write_text(library(["SvResult (SV_CALL *many)(SvOwner caller, " + ", ".join(
        "int32_t *r%d" % i for i in range(9)) + ");"]), encoding="ascii")
    code, text = run(header, root / "shape-out")
    assert code == 1 and "9 results" in text, text
    # A header with no service name is not a library.
    header.write_text('#include "sv_game.h"\ntypedef struct { uint32_t size, version; SvResult (SV_CALL *f)(SvOwner caller); } SvX;\n',
                      encoding="ascii")
    code, text = run(header, root / "shape-out")
    assert code == 1, text
print("GEN_BRIDGE_PASS")
