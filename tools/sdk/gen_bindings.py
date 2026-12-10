#!/usr/bin/env python3
"""Writes the Lua bindings of the plugin API.

It reads the API headers of src/plugins and writes src/plugins/runtime_lua_api.inc: one Lua function for each function of each
API table, plus the constants. A function whose shape the generator does not handle goes in tools/sdk/lua_manual.txt, and
src/plugins/runtime_lua_manual.inc holds its hand written code. tools/sdk/check_bindings.py fails when a function has neither.

The libraries that other plugins offer (src/plugins/lua_libraries) get a binding too. A Lua plugin reaches one with plugins.find
or plugins.borrow, and the generated functions call the table of the library with the owner of the Lua plugin. The headers there
are copies of the headers of the libraries. tools/sdk/check_bindings.py compares them with the originals when the Workshop is
next to this repository.

Usage: python -I tools/sdk/gen_bindings.py [--check] [--report]
"""
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
PLUGINS = os.path.join(ROOT, "src", "plugins")
OUTPUT = os.path.join(PLUGINS, "runtime_lua_api.inc")
MANUAL_LIST = os.path.join(ROOT, "tools", "sdk", "lua_manual.txt")
SKIP_LIST = os.path.join(ROOT, "tools", "sdk", "lua_skip.txt")
MANUAL_CODE = os.path.join(PLUGINS, "runtime_lua_manual.inc")

HEADERS = ["sv_plugin.h", "sv_game.h", "sv_game_read.h", "sv_game_write.h", "sv_game_storage.h", "sv_game_props.h",
           "sv_game_ai.h", "sv_game_economy.h", "sv_game_shop.h", "sv_game_mission.h", "sv_game_engine.h",
           "sv_game_settings.h", "sv_config.h", "sv_server.h", "sv_plugins_api.h"]

LIBRARY_DIR = os.path.join(PLUGINS, "lua_libraries")
LIBRARY_HEADERS = ["sv_patchouli.h", "sv_ayalog.h"]

INT_TYPES = {
    "SvResult": (-2147483648, 2147483647),
    "uint8_t": (0, 255), "uint16_t": (0, 65535), "uint32_t": (0, 4294967295),
    "int32_t": (-2147483648, 2147483647), "int16_t": (-32768, 32767), "int8_t": (-128, 127),
    "uint64_t": None, "SvEntity": None, "int64_t": None,
}
FLOAT_TYPES = {"float", "double"}
ARRAY_MAX = 4096


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


class Model:
    def __init__(self):
        self.defines = {}
        self.consts = {}      # name -> number
        self.structs = {}     # name -> {"fields": [(type, name, count|None)], "unsupported": reason|None}
        self.tables = []      # {"struct", "header", "api", "version", "functions": [...]}
        self.libraries = []   # the same, for the tables that plugins offer: "api" is the name of the service
        self.result_names = []

    def value(self, expr):
        """Evaluates a C constant expression, or returns None."""
        expr = expr.strip()
        expr = re.sub(r"\b(\d+)[uU][lL]*\b", r"\1", expr)
        expr = re.sub(r"\b(\d+\.\d*|\.\d+)[fF]\b", r"\1", expr)
        expr = re.sub(r"\b(0[xX][0-9a-fA-F]+)[uU]\b", r"\1", expr)
        expr = expr.replace("UINT32_MAX", "4294967295").replace("INT32_MAX", "2147483647")
        for _ in range(8):
            changed = False
            for name, val in self.consts.items():
                new = re.sub(r"\b%s\b" % re.escape(name), "(%r)" % (val,), expr)
                if new != expr:
                    expr, changed = new, True
            if not changed:
                break
        if re.search(r"[A-Za-z_]", re.sub(r"0[xX][0-9a-fA-F]+", "", expr)):
            return None
        try:
            return eval(expr, {"__builtins__": {}}, {})
        except Exception:
            return None


def read_constants(model, texts):
    """Reads the defines and the enums of the headers (as text without comments) into model.consts. Two passes let a later define
    feed an earlier use."""
    for _ in range(2):
        for text in texts:
            for match in re.finditer(r"^[ \t]*#define[ \t]+(SV_\w+)[ \t]+([^\n]+)$", text, re.M):
                value = model.value(match.group(2))
                if isinstance(value, (int, float)) and not isinstance(value, bool):
                    model.consts[match.group(1)] = value
            for match in re.finditer(r"\benum\s*\{([^}]*)\}", text):
                next_value = 0
                for item in match.group(1).split(","):
                    item = item.strip()
                    if not item:
                        continue
                    if "=" in item:
                        key, expr = [part.strip() for part in item.split("=", 1)]
                        value = model.value(expr)
                        if value is None:
                            next_value = None
                            continue
                        next_value = int(value)
                    else:
                        key = item
                        if next_value is None:
                            continue
                    model.consts[key] = next_value
                    next_value += 1


def parse_headers():
    model = Model()
    texts = {}
    for name in HEADERS:
        with open(os.path.join(PLUGINS, name), encoding="utf-8") as handle:
            texts[name] = strip_comments(handle.read())
    for name in LIBRARY_HEADERS:
        with open(os.path.join(LIBRARY_DIR, name), encoding="utf-8") as handle:
            texts[name] = strip_comments(handle.read())
    read_constants(model, [texts[name] for name in HEADERS + LIBRARY_HEADERS])
    # Result names, from the first enum of sv_plugin.h.
    match = re.search(r"\benum\s*\{\s*(SV_OK[^}]*)\}", texts["sv_plugin.h"])
    model.result_names = [item.strip() for item in match.group(1).split(",") if item.strip()]
    for name in HEADERS[1:]:
        parse_structs(model, name, texts[name])
    for name in LIBRARY_HEADERS:
        parse_structs(model, name, texts[name], library=True)
    return model


def split_top(text, separator):
    parts, depth, current = [], 0, ""
    for char in text:
        if char in "({[":
            depth += 1
        elif char in ")}]":
            depth -= 1
        if char == separator and depth == 0:
            parts.append(current)
            current = ""
        else:
            current += char
    if current.strip():
        parts.append(current)
    return parts


def find_typedefs(text):
    """Yields (kind, body, name) for each typedef struct or union with a body."""
    for match in re.finditer(r"typedef\s+(struct|union)\s*\{", text):
        depth, i = 1, match.end()
        while i < len(text) and depth:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
        tail = re.match(r"\s*(\w+)\s*;", text[i:])
        if tail:
            yield match.group(1), text[match.end():i - 1], tail.group(1)


def parse_param(text):
    text = text.strip()
    if text == "void" or not text:
        return None
    match = re.match(r"^(const\s+)?([A-Za-z_]\w*(?:\s+[A-Za-z_]\w*)*?)\s*(\*{0,2})\s*([A-Za-z_]\w*)\s*(?:\[(.*)\])?$", text)
    if not match:
        return {"raw": text, "bad": True}
    return {"const": bool(match.group(1)), "type": match.group(2), "stars": len(match.group(3)),
            "name": match.group(4), "array": match.group(5), "raw": text}


def parse_structs(model, header, text, library=False):
    api_macros = re.findall(r"#define\s+(SV_API_\w+)\s+\d+", text)
    tables = []
    for kind, body, name in find_typedefs(text):
        fields, functions, unsupported = [], [], None
        for statement in split_top(body, ";"):
            statement = " ".join(statement.split())
            if not statement:
                continue
            pointer = re.match(r"^SvResult \(SV_CALL \*(\w+)\)\((.*)\)$", statement)
            if pointer:
                params = [parse_param(p) for p in split_top(pointer.group(2), ",")]
                functions.append({"name": pointer.group(1), "params": [p for p in params if p]})
                continue
            if "{" in statement:
                unsupported = "it has a nested union or struct"
                continue
            text_field = re.match(r"^(?:const\s+)?char\s*\*\s*(\w+)$", statement)
            if text_field:
                fields.append(("char*", text_field.group(1), None))
                continue
            match = re.match(r"^(?:const\s+)?([A-Za-z_]\w*)\s+(.+)$", statement)
            if not match:
                unsupported = "field not understood: " + statement
                continue
            for declarator in split_top(match.group(2), ","):
                declarator = declarator.strip()
                array = re.match(r"^(\w+)\s*\[(.*)\]$", declarator)
                if array:
                    count = model.value(array.group(2))
                    if count is None:
                        unsupported = "array size not understood: " + declarator
                        continue
                    fields.append((match.group(1), array.group(1), int(count)))
                elif re.match(r"^\w+$", declarator):
                    fields.append((match.group(1), declarator, None))
                else:
                    unsupported = "field not understood: " + declarator
        if kind == "union":
            unsupported = "it is a union"
        if functions:
            tables.append({"struct": name, "header": header, "functions": functions})
        else:
            model.structs[name] = {"fields": fields, "unsupported": unsupported, "kind": kind}
    if library:
        api = re.search(r'#define\s+(SV_\w+_API)\s+"([\w.]+)"', text)
        version = re.search(r"#define\s+(SV_\w+_VERSION)\s", text)
        for table in tables:
            if not api or not version:
                raise SystemExit("%s: no service name or no version constant" % header)
            table["api"] = api.group(2)
            table["version"] = version.group(1)
            table["namespace"] = api.group(2).split(".")[-1]
            model.libraries.append(table)
        return
    for index, table in enumerate(tables):
        if index >= len(api_macros):
            continue
        api = api_macros[index]
        stem = api[len("SV_API_"):]
        version = None
        for candidate in ("SV_%s_VERSION" % stem, "SV_GAME_%s_VERSION" % stem):
            if candidate in model.consts:
                version = candidate
        table["api"] = api
        table["version"] = version
        table["namespace"] = stem[len("GAME_"):].lower() if stem.startswith("GAME_") else stem.lower()
        model.tables.append(table)


# ------------------------------------------------------------------------------------------------ classification

class Shape:
    """How one Lua argument or result maps to the C parameters."""


def scalar_kind(model, type_name):
    if type_name in INT_TYPES:
        return "int"
    if type_name in FLOAT_TYPES:
        return "float"
    return None


def struct_supported(model, name, seen=None):
    seen = seen or set()
    info = model.structs.get(name)
    if name == "SvVector":
        return True
    if info is None or info["unsupported"] or name in seen:
        return False
    seen = seen | {name}
    for type_name, _, _ in info["fields"]:
        if scalar_kind(model, type_name) or type_name in ("char", "char*"):
            continue
        if not struct_supported(model, type_name, seen):
            return False
    return True


def element_ok(model, type_name):
    return scalar_kind(model, type_name) is not None or struct_supported(model, type_name)


def classify(model, table, function):
    """Returns (plan, reason). The plan is a list of steps for the C writer, or None when the function is manual."""
    params = function["params"]
    if not params or params[0].get("bad") or params[0].get("type") != "SvOwner":
        return None, "the first parameter is not the owner"
    params = params[1:]
    plan = []
    i = 0
    while i < len(params):
        p = params[i]
        if p.get("bad"):
            return None, "parameter not understood: " + p["raw"]
        nxt = params[i + 1] if i + 1 < len(params) else None
        nxt2 = params[i + 2] if i + 2 < len(params) else None
        type_name, stars, const, array = p["type"], p["stars"], p["const"], p["array"]
        if stars == 0 and array is None:
            if scalar_kind(model, type_name):
                plan.append(("in_scalar", p))
            elif type_name == "SvVector":
                plan.append(("in_vector", p))
            else:
                return None, "by value parameter of type " + type_name
        elif stars == 0 and array is not None:
            count = model.value(array)
            if count is None or not element_ok(model, type_name) or not const:
                return None, "array parameter not understood: " + p["raw"]
            plan.append(("in_fixed_array", p, int(count)))
        elif stars == 1 and const and type_name == "char":
            plan.append(("in_text", p))
        elif stars == 1 and const and type_name == "void" and nxt and nxt["name"] == "size" and nxt["stars"] == 0:
            return None, "a byte buffer"
        elif stars == 1 and const and nxt and nxt["name"] == "count" and nxt["stars"] == 0 and element_ok(model, type_name):
            plan.append(("in_list", p, nxt))
            i += 1
        elif stars == 1 and const and struct_supported(model, type_name):
            plan.append(("in_struct", p))
        elif stars == 1 and not const and nxt and nxt["name"] == "capacity":
            return None, "an output buffer with a capacity"
        elif stars == 1 and not const and scalar_kind(model, type_name):
            plan.append(("out_scalar", p))
        elif stars == 1 and not const and struct_supported(model, type_name) and type_name != "SvVector":
            plan.append(("out_struct", p))
        elif stars == 1 and not const and type_name == "SvVector":
            plan.append(("out_vector", p))
        else:
            return None, "parameter shape not handled: " + p["raw"]
        i += 1
    return plan, None


# ------------------------------------------------------------------------------------------------ writing C

class Writer:
    def __init__(self, model):
        self.model = model
        self.readers = []     # struct names that need a reader
        self.pushers = []

    def need(self, kind, name):
        target = self.readers if kind == "read" else self.pushers
        if name == "SvVector" or name in target:
            return
        target.append(name)
        for type_name, _, _ in self.model.structs[name]["fields"]:
            if type_name in self.model.structs:
                self.need(kind, type_name)

    # -- field code
    def scalar_read(self, type_name, source):
        if type_name in FLOAT_TYPES:
            return "(%s)arg_float(L, %s)" % (type_name, source)
        range_ = INT_TYPES[type_name]
        if range_ is None:
            return "(%s)arg_integer(L, %s, INT64_MIN, INT64_MAX)" % (type_name, source)
        return "(%s)arg_integer(L, %s, %dLL, %dLL)" % (type_name, source, range_[0], range_[1])

    def scalar_push(self, type_name, value):
        if type_name in FLOAT_TYPES:
            return "lua_pushnumber(L, (lua_Number)%s);" % value
        return "lua_pushinteger(L, (lua_Integer)%s);" % value

    def element_read(self, type_name, source, target):
        if type_name == "char*":
            # The table that holds the text keeps it alive for the whole call, and only a real string is taken.
            return "%s = field_text(L, %s, \"%s\");" % (target, source, target.split("->")[-1].split("[")[0])
        if type_name == "SvVector":
            return "read_vector(L, %s, &%s);" % (source, target)
        if type_name in self.model.structs:
            return "read_%s(L, %s, &%s);" % (type_name, source, target)
        return "%s = %s;" % (target, self.scalar_read(type_name, source))

    def element_push(self, type_name, value):
        if type_name == "char*":
            return "if (%s) lua_pushstring(L, %s); else lua_pushnil(L);" % (value, value)
        if type_name == "SvVector":
            return "push_vector(L, &%s);" % value
        if type_name in self.model.structs:
            return "push_%s(L, &%s);" % (type_name, value)
        return self.scalar_push(type_name, value)

    def struct_reader(self, name):
        out = ["static void read_%s(lua_State *L, int index, %s *value)" % (name, name), "{",
               "    index = lua_absindex(L, index);", "    luaL_checktype(L, index, LUA_TTABLE);"]
        for type_name, field, count in self.model.structs[name]["fields"]:
            if field == "size" or field.startswith("reserved"):
                continue
            out.append("    lua_getfield(L, index, \"%s\");" % field)
            out.append("    if (!lua_isnil(L, -1)) {")
            if count is None:
                out.append("        " + self.element_read(type_name, "-1", "value->" + field))
            elif type_name == "char":
                out.append("        arg_text(L, -1, value->%s, sizeof value->%s);" % (field, field))
            else:
                out.append("        read_array(L, -1, %d, \"%s\");" % (count, field))
                out.append("        {")
                out.append("            int at;")
                out.append("            for (at = 0; at < %d; ++at) {" % count)
                out.append("                lua_rawgeti(L, -1, at + 1);")
                out.append("                " + self.element_read(type_name, "-1", "value->%s[at]" % field))
                out.append("                lua_pop(L, 1);")
                out.append("            }")
                out.append("        }")
            out.append("    }")
            out.append("    lua_pop(L, 1);")
        out.append("}")
        return "\n".join(out)

    def struct_pusher(self, name):
        out = ["static void push_%s(lua_State *L, const %s *value)" % (name, name), "{",
               "    lua_createtable(L, 0, %d);" % len(self.model.structs[name]["fields"])]
        for type_name, field, count in self.model.structs[name]["fields"]:
            if field == "size" or field.startswith("reserved"):
                continue
            if count is None:
                out.append("    " + self.element_push(type_name, "value->" + field))
            elif type_name == "char":
                out.append("    lua_pushlstring(L, value->%s, strnlen(value->%s, sizeof value->%s));" % (field, field, field))
            else:
                out.append("    lua_createtable(L, %d, 0);" % count)
                out.append("    {")
                out.append("        int at;")
                out.append("        for (at = 0; at < %d; ++at) {" % count)
                out.append("            " + self.element_push(type_name, "value->%s[at]" % field))
                out.append("            lua_rawseti(L, -2, at + 1);")
                out.append("        }")
                out.append("    }")
            out.append("    lua_setfield(L, -2, \"%s\");" % field)
        out.append("}")
        return "\n".join(out)

    # -- function code
    def function(self, table, function, plan, library=False):
        ns = table["namespace"]
        if library:
            cname = "lib_%s_%s" % (ns, function["name"])
            lines = ["static int %s(lua_State *L)" % cname, "{",
                     "    const %s *api = library_table(L, offsetof(%s, %s) + sizeof api->%s);" % (
                         table["struct"], table["struct"], function["name"], function["name"]),
                     "    LuaPlugin *plugin = self(L);", "    SvResult result;"]
        else:
            cname = "api_%s_%s" % (ns, function["name"])
            lines = ["static int %s(lua_State *L)" % cname, "{",
                     "    const %s *api = api_table(L, %d, %s, %s, \"%s\");" % (
                         table["struct"], self.slot(table), table["api"], table["version"], ns),
                     "    LuaPlugin *plugin = self(L);", "    SvResult result;"]
        call, results, lua_index = [], [], 0
        post = []
        for step in plan:
            kind, p = step[0], step[1]
            name, type_name = "a_" + p["name"], p["type"]
            if kind == "in_scalar":
                lua_index += 1
                lines.append("    %s %s = %s;" % (type_name, name, self.scalar_read(type_name, str(lua_index))))
                call.append(name)
            elif kind == "in_vector":
                lua_index += 1
                lines.append("    SvVector %s;" % name)
                lines.append("    read_vector(L, %d, &%s);" % (lua_index, name))
                call.append(name)
            elif kind == "in_text":
                lua_index += 1
                lines.append("    const char *%s = arg_string(L, %d);" % (name, lua_index))
                call.append(name)
            elif kind == "in_struct":
                lua_index += 1
                self.need("read", type_name)
                lines.append("    %s %s;" % (type_name, name))
                lines.append("    memset(&%s, 0, sizeof %s);" % (name, name))
                lines.append("    read_%s(L, %d, &%s);" % (type_name, lua_index, name))
                if self.model.structs[type_name]["fields"] and self.model.structs[type_name]["fields"][0][1] == "size":
                    lines.append("    %s.size = sizeof %s;" % (name, name))
                call.append("&" + name)
            elif kind == "in_fixed_array":
                lua_index += 1
                count = step[2]
                lines.append("    %s %s[%d];" % (type_name, name, count))
                lines.append("    read_array(L, %d, %d, \"%s\");" % (lua_index, count, p["name"]))
                lines.append("    {")
                lines.append("        int at;")
                lines.append("        for (at = 0; at < %d; ++at) {" % count)
                lines.append("            lua_rawgeti(L, %d, at + 1);" % lua_index)
                lines.append("            " + self.element_read(type_name, "-1", "%s[at]" % name))
                lines.append("            lua_pop(L, 1);")
                lines.append("        }")
                lines.append("    }")
                call.append(name)
            elif kind == "in_list":
                lua_index += 1
                count_param = step[2]
                if type_name in self.model.structs:
                    self.need("read", type_name)
                lines.append("    uint32_t n_%s = list_length(L, %d);" % (p["name"], lua_index))
                lines.append("    %s *%s = lua_newuserdatauv(L, (n_%s ? n_%s : 1) * sizeof(%s), 0);" % (
                    type_name, name, p["name"], p["name"], type_name))
                lines.append("    memset(%s, 0, (n_%s ? n_%s : 1) * sizeof(%s));" % (name, p["name"], p["name"], type_name))
                lines.append("    {")
                lines.append("        uint32_t at;")
                lines.append("        for (at = 0; at < n_%s; ++at) {" % p["name"])
                lines.append("            lua_rawgeti(L, %d, (lua_Integer)at + 1);" % lua_index)
                lines.append("            " + self.element_read(type_name, "-1", "%s[at]" % name))
                lines.append("            lua_pop(L, 1);")
                lines.append("        }")
                lines.append("    }")
                call.append(name)
                call.append("n_" + p["name"])
            elif kind == "out_scalar":
                lines.append("    %s %s = 0;" % (type_name, name))
                call.append("&" + name)
                results.append(self.scalar_push(type_name, name))
            elif kind == "out_vector":
                lines.append("    SvVector %s;" % name)
                lines.append("    memset(&%s, 0, sizeof %s);" % (name, name))
                call.append("&" + name)
                results.append("push_vector(L, &%s);" % name)
            elif kind == "out_struct":
                self.need("push", type_name)
                fields = self.model.structs[type_name]["fields"]
                lines.append("    %s %s;" % (type_name, name))
                lines.append("    memset(&%s, 0, sizeof %s);" % (name, name))
                if fields and fields[0][1] == "size":
                    lines.append("    %s.size = sizeof %s;" % (name, name))
                call.append("&" + name)
                results.append("push_%s(L, &%s);" % (type_name, name))
        if library:
            lines.append("    if (!api->%s)" % function["name"])
            lines.append("        return fail(L, SV_INCOMPATIBLE);")
        lines.append("    result = api->%s(%s);" % (function["name"], ", ".join(["plugin->host_owner"] + call)))
        lines.append("    if (result != SV_OK)")
        lines.append("        return fail(L, result);")
        for item in results:
            lines.append("    " + item)
        lines.append("    if (!%d)" % len(results))
        lines.append("        lua_pushboolean(L, 1);")
        lines.append("    return %s;" % (str(len(results)) if results else "1"))
        lines.append("}")
        return cname, "\n".join(lines)

    def slot(self, table):
        return self.model.tables.index(table)


def dependency_order(model, names):
    ordered = []

    def visit(name):
        if name in ordered or name not in names:
            return
        for type_name, _, _ in model.structs[name]["fields"]:
            if type_name in model.structs:
                visit(type_name)
        ordered.append(name)

    for name in names:
        visit(name)
    return ordered


def read_list(path):
    """A list file has one function a line: "namespace.function", then optional "read:Struct" and "push:Struct" words for the
    struct code that the hand written function uses. A # starts a comment."""
    entries = {}
    if os.path.exists(path):
        with open(path, encoding="utf-8") as handle:
            for line in handle:
                words = line.split("#", 1)[0].split()
                if words:
                    entries[words[0]] = {"read": [w[5:] for w in words[1:] if w.startswith("read:")],
                                         "push": [w[5:] for w in words[1:] if w.startswith("push:")]}
    return entries


def read_manual(model):
    return read_list(MANUAL_LIST)


def generate():
    """Returns (text, report). report has the generated names, the manual names, and the problems."""
    model = parse_headers()
    manual = read_manual(model)
    skipped = read_list(SKIP_LIST)
    writer = Writer(model)
    bodies, registry, generated, manual_found, problems = [], {}, [], [], []
    skip_found = []
    for table in model.tables:
        ns = table["namespace"]
        if table.get("version") is None:
            problems.append("%s: no version constant" % table["struct"])
            continue
        registry[ns] = []
        for function in table["functions"]:
            key = "%s.%s" % (ns, function["name"])
            plan, reason = classify(model, table, function)
            if key in skipped:
                skip_found.append(key)
                continue
            if key in manual:
                manual_found.append(key)
                for struct in manual[key]["read"]:
                    writer.need("read", struct)
                for struct in manual[key]["push"]:
                    writer.need("push", struct)
                registry[ns].append((function["name"], "manual_%s_%s" % (ns, function["name"])))
                continue
            if plan is None:
                problems.append("%s: %s" % (key, reason))
                continue
            cname, code = writer.function(table, function, plan)
            bodies.append(code)
            registry[ns].append((function["name"], cname))
            generated.append(key)
    library_registry = []
    for table in model.libraries:
        entries = []
        for function in table["functions"]:
            plan, reason = classify(model, table, function)
            if plan is None:
                problems.append("%s.%s: %s" % (table["api"], function["name"], reason))
                continue
            cname, code = writer.function(table, function, plan, library=True)
            bodies.append(code)
            entries.append((function["name"], cname))
        library_registry.append((table, entries))
    for key in manual:
        if key not in manual_found:
            problems.append("%s: in lua_manual.txt but the API has no such function" % key)
    for key in skipped:
        if key not in skip_found:
            problems.append("%s: in lua_skip.txt but the API has no such function" % key)
    out = ["/* Generated by tools/sdk/gen_bindings.py from the API headers. Do not edit. */", ""]
    for name in LIBRARY_HEADERS:
        out.append("#include \"lua_libraries/%s\"" % name)
    out.append("")
    out.append("#define SV_LUA_API_COUNT %d" % len(model.tables))
    out.append("typedef char lua_api_count_check[SV_LUA_API_COUNT <= SV_LUA_API_MAX ? 1 : -1];")
    for table in model.tables:
        if table.get("version"):
            out.append("#define LUA_API_%s(L) ((const %s *)api_table(L, %d, %s, %s, \"%s\"))" % (
                table["namespace"], table["struct"], model.tables.index(table), table["api"], table["version"],
                table["namespace"]))
    out.append("")
    # A struct may use another struct, so each list goes with the used structs first.
    pushers = [writer.struct_pusher(n) for n in dependency_order(model, writer.pushers)]
    readers = [writer.struct_reader(n) for n in dependency_order(model, writer.readers)]
    out.extend(pushers)
    out.extend(readers)
    out.append("")
    for key in manual_found:
        ns, name = key.split(".")
        out.append("static int manual_%s_%s(lua_State *L);" % (ns, name))
    out.append("")
    out.extend(bodies)
    out.append("")
    for ns, entries in registry.items():
        out.append("static const luaL_Reg api_%s_functions[] = {" % ns)
        for name, cname in entries:
            out.append("    { \"%s\", %s }," % (name, cname))
        out.append("    { NULL, NULL },")
        out.append("};")
    out.append("")
    for table, entries in library_registry:
        out.append("static const luaL_Reg lib_%s_functions[] = {" % table["namespace"])
        for name, cname in entries:
            out.append("    { \"%s\", %s }," % (name, cname))
        out.append("    { NULL, NULL },")
        out.append("};")
    out.append("")
    out.append("/* The services of native libraries that a Lua plugin can use. */")
    out.append("static const struct { const char *name; uint32_t version; const luaL_Reg *functions; } lua_libraries[] = {")
    for table, entries in library_registry:
        out.append("    { \"%s\", %s, lib_%s_functions }," % (table["api"], table["version"], table["namespace"]))
    out.append("};")
    out.append("")
    out.append("static const struct { const char *name; const luaL_Reg *functions; } api_namespaces[] = {")
    for ns in registry:
        out.append("    { \"%s\", api_%s_functions }," % (ns, ns))
    out.append("};")
    out.append("")
    out.append("static const struct { const char *name; double value; } api_constants[] = {")
    for name, value in sorted(model.consts.items()):
        if name.endswith("_VERSION") or name.startswith("SV_API_"):
            continue
        out.append("    { \"%s\", %r }," % (name[3:], float(value)))
    out.append("};")
    out.append("")
    out.append("static const char *const api_result_names[] = {")
    for item in model.result_names:
        out.append("    \"%s\"," % item[3:].lower())
    out.append("};")
    out.append("")
    text = "\n".join(out)
    return text, {"generated": generated, "manual": manual_found, "skipped": skip_found, "problems": problems,
                  "model": model}


def main():
    text, report = generate()
    if "--report" in sys.argv:
        print("generated %d, manual %d, skipped %d" % (len(report["generated"]), len(report["manual"]),
                                                       len(report["skipped"])))
        for problem in report["problems"]:
            print("  needs manual: " + problem)
        return 0
    if "--check" in sys.argv:
        current = open(OUTPUT, encoding="utf-8", newline="").read() if os.path.exists(OUTPUT) else ""
        if current.replace("\r\n", "\n") != text:
            print("runtime_lua_api.inc is old. Run gen_bindings.py.")
            return 1
        return 0
    if report["problems"]:
        for problem in report["problems"]:
            print("problem: " + problem)
        return 1
    with open(OUTPUT, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    print("wrote %s: %d generated, %d manual, %d skipped" % (
        OUTPUT, len(report["generated"]), len(report["manual"]), len(report["skipped"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
