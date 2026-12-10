#!/usr/bin/env python3
"""Checks that the Lua bindings cover the whole plugin API.

It fails when:
  - a function of an API table is not generated, not in tools/sdk/lua_manual.txt and not in tools/sdk/lua_skip.txt;
  - a function of lua_manual.txt has no code in src/plugins/runtime_lua_manual.inc;
  - src/plugins/runtime_lua_api.inc is older than the headers (run gen_bindings.py).

Usage: python -I tools/sdk/check_bindings.py
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_bindings  # noqa: E402


def main():
    text, report = gen_bindings.generate()
    failures = list(report["problems"])
    with open(gen_bindings.MANUAL_CODE, encoding="utf-8") as handle:
        code = handle.read()
    for key in report["manual"]:
        namespace, name = key.split(".")
        if not re.search(r"^static int manual_%s_%s\(lua_State \*L\)\s*$" % (namespace, name), code, re.M):
            failures.append("%s: no function manual_%s_%s in runtime_lua_manual.inc" % (key, namespace, name))
    defined = set(re.findall(r"^static int (manual_\w+)\(lua_State \*L\)\s*$", code, re.M))
    listed = {"manual_" + key.replace(".", "_", 1) for key in report["manual"]}
    for name in sorted(defined):
        # A helper that a manual function shares has no registry entry, so only the names of the API are checked.
        if re.match(r"manual_(\w+?)_(\w+)$", name) and name not in listed:
            namespace_names = {t["namespace"] for t in report["model"].tables}
            head = name[len("manual_"):].split("_", 1)[0]
            if head in namespace_names and not name.startswith("manual_props_change"):
                failures.append("%s: code without an entry in lua_manual.txt" % name)
    current = ""
    if os.path.exists(gen_bindings.OUTPUT):
        with open(gen_bindings.OUTPUT, encoding="utf-8", newline="") as handle:
            current = handle.read().replace("\r\n", "\n")
    if current != text:
        failures.append("runtime_lua_api.inc is old: run python -I tools/sdk/gen_bindings.py")
    total = len(report["generated"]) + len(report["manual"]) + len(report["skipped"])
    if failures:
        for failure in failures:
            print("FAIL: " + failure)
        return 1
    print("bindings ok: %d functions (%d generated, %d by hand, %d not offered)" % (
        total, len(report["generated"]), len(report["manual"]), len(report["skipped"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
