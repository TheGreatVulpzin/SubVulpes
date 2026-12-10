#!/usr/bin/env python3
"""Writes the Lua bridge of a native library.

It reads the header of the library (a table of functions with SvOwner as the first parameter, a service name and a version) and
writes two files: NAME_lua.c and NAME_lua.h. The C file holds the code that reads the values of a Lua call, calls the real function
of the table, and gives the results back. The header declares one function, NAME_lua_provide. The library calls it in "enable",
after its own "provide", and the server then lets Lua plugins call the library. See docs/sdk-lua-bridge.md.

The shapes that the generator knows are the same as for the Lua API of the server: numbers, a text, a record (struct) by field
name, a SvVector, a fixed array, a list with its count, and an output value. A function with another shape (a byte buffer, a
buffer with a capacity, a callback, a void pointer) stops the generator with the name of the function. The author of the library
writes that function by hand.

Usage: python -I tools/sdk/gen_bridge.py HEADER [-I INCLUDE_DIR]... [-o OUTPUT_DIR] [--check]
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_bindings as gb  # noqa: E402  (the header reader is shared with the generator of the server)

FUNCTIONS_MAX = 64
NAME_MAX = 63
RESULTS_MAX = 8
LIST_MAX = 4096
FLOAT_LIMIT = "3.0e38"
DOUBLE_LIMIT = "1.7e308"


class GenError(Exception):
    pass


# ------------------------------------------------------------------------------------------------ reading the header

def collect(header, include_dirs):
    """Returns [(path, text)] for the header and for each header that it includes. An included header comes first."""
    order, seen = [], set()

    def visit(path):
        key = os.path.normcase(os.path.abspath(path))
        if key in seen:
            return
        seen.add(key)
        with open(path, encoding="utf-8") as handle:
            text = handle.read()
        for name in re.findall(r'^[ \t]*#[ \t]*include[ \t]+"([^"]+)"', text, re.M):
            for folder in [os.path.dirname(os.path.abspath(path))] + include_dirs:
                candidate = os.path.join(folder, name)
                if os.path.exists(candidate):
                    visit(candidate)
                    break
        order.append((path, text))

    visit(header)
    return order


def read_library(header, include_dirs):
    files = collect(header, include_dirs)
    model = gb.Model()
    texts = [(os.path.basename(path), gb.strip_comments(text), os.path.normcase(os.path.abspath(path))) for path, text in files]
    gb.read_constants(model, [text for _, text, _ in texts])
    main = os.path.normcase(os.path.abspath(header))
    for name, text, key in texts:
        gb.parse_structs(model, name, text, library=(key == main))
    if len(model.libraries) != 1:
        raise GenError("%s must have one table of functions with a service name and a version, and it has %d" % (
            os.path.basename(header), len(model.libraries)))
    return model, model.libraries[0]


# ------------------------------------------------------------------------------------------------ the fixed helpers of the C file

# Each helper comes after the helpers that it uses. The file gets only the helpers that the generated code calls.
HELPERS = [
    ("br_fail", """/* A bad argument or field. The call ends with a Lua error, and "call" returns at once. */
static SvResult br_fail(const SvLuaValues *v, const char *what, const char *name, const char *rule)
{
    char text[200];
    snprintf(text, sizeof text, "the %s %s %s", what, name, rule);
    v->fail(v, text);
    return SV_INVALID;
}"""),
    ("br_integer", """static SvResult br_integer(const SvLuaValues *v, uint32_t slot, int64_t low, int64_t high, const char *what, const char *name,
                          int64_t *out)
{
    int64_t value;
    if (v->to_integer(v, slot, &value) != SV_OK)
        return br_fail(v, what, name, "must be an integer");
    if (value < low || value > high)
        return br_fail(v, what, name, "is out of range");
    *out = value;
    return SV_OK;
}"""),
    ("br_number", """static SvResult br_number(const SvLuaValues *v, uint32_t slot, double limit, const char *what, const char *name, double *out)
{
    double value;
    if (v->to_number(v, slot, &value) != SV_OK)
        return br_fail(v, what, name, "must be a number");
    if (value > limit || value < -limit)
        return br_fail(v, what, name, "is out of range");
    *out = value;
    return SV_OK;
}"""),
    ("br_text", """static SvResult br_text(const SvLuaValues *v, uint32_t slot, const char *what, const char *name, const char **out)
{
    uint32_t length;
    if (v->kind(v, slot) != SV_LUA_TEXT || v->to_text(v, slot, out, &length) != SV_OK)
        return br_fail(v, what, name, "must be a text");
    return SV_OK;
}"""),
    ("br_chars", """static SvResult br_chars(const SvLuaValues *v, uint32_t slot, const char *what, const char *name, char *out, size_t size)
{
    const char *text;
    uint32_t length;
    if (v->kind(v, slot) != SV_LUA_TEXT || v->to_text(v, slot, &text, &length) != SV_OK)
        return br_fail(v, what, name, "must be a text");
    if (length >= size)
        return br_fail(v, what, name, "is too long");
    memset(out, 0, size);
    memcpy(out, text, length);
    return SV_OK;
}"""),
    ("br_table", """static SvResult br_table(const SvLuaValues *v, uint32_t slot, const char *what, const char *name)
{
    if (v->kind(v, slot) != SV_LUA_TABLE)
        return br_fail(v, what, name, "must be a table");
    return SV_OK;
}"""),
    ("br_array", """/* A list of exactly "count" values. */
static SvResult br_array(const SvLuaValues *v, uint32_t slot, uint32_t count, const char *what, const char *name)
{
    uint32_t length;
    char rule[40];
    BR_TRY(br_table(v, slot, what, name));
    if (v->length(v, slot, &length) != SV_OK || length != count) {
        snprintf(rule, sizeof rule, "needs %u values", (unsigned)count);
        return br_fail(v, what, name, rule);
    }
    return SV_OK;
}"""),
    ("br_length", """/* The length of a list of at most SV_LUA_LIST_MAX values. */
static SvResult br_length(const SvLuaValues *v, uint32_t slot, const char *what, const char *name, uint32_t *out)
{
    BR_TRY(br_table(v, slot, what, name));
    if (v->length(v, slot, out) != SV_OK || *out > SV_LUA_LIST_MAX)
        return br_fail(v, what, name, "has too many values");
    return SV_OK;
}"""),
    ("br_read_vector", """static SvResult br_read_vector(const SvLuaValues *v, uint32_t slot, const char *what, const char *name, SvVector *out)
{
    static const char *const axes[3] = { "x", "y", "z" };
    float *target[3];
    uint32_t item;
    double value;
    int i;
    target[0] = &out->x;
    target[1] = &out->y;
    target[2] = &out->z;
    BR_TRY(br_table(v, slot, what, name));
    for (i = 0; i < 3; ++i) {
        if (v->field(v, slot, axes[i], &item) != SV_OK)
            return br_fail(v, what, name, "needs the fields x, y and z");
        BR_TRY(br_number(v, item, 3.0e38, "field", axes[i], &value));
        *target[i] = (float)value;
    }
    return SV_OK;
}"""),
    ("br_push_vector", """static SvResult br_push_vector(const SvLuaValues *v, uint32_t table, const SvVector *value)
{
    BR_TRY(v->set_number(v, table, "x", (double)value->x));
    BR_TRY(v->set_number(v, table, "y", (double)value->y));
    return v->set_number(v, table, "z", (double)value->z);
}"""),
]


# ------------------------------------------------------------------------------------------------ writing the C code

class Emitter:
    def __init__(self, model):
        self.model = model
        self.readers = []
        self.pushers = []

    def need(self, kind, name):
        target = self.readers if kind == "read" else self.pushers
        if name == "SvVector" or name in target:
            return
        target.append(name)
        for type_name, _, _ in self.model.structs[name]["fields"]:
            if type_name in self.model.structs:
                self.need(kind, type_name)

    # -- one value
    def read_value(self, type_name, slot, what, name, target, macro):
        """Lines that read the Lua value in the slot into the C lvalue target."""
        quoted = '"%s"' % name
        if type_name == "char*":
            return ["{", "    const char *text_;", "    %s(br_text(v, %s, %s, %s, &text_));" % (macro, slot, what, quoted),
                    "    %s = text_;" % target, "}"]
        if type_name == "SvVector":
            return ["%s(br_read_vector(v, %s, %s, %s, &%s));" % (macro, slot, what, quoted, target)]
        if type_name in self.model.structs:
            return ["%s(br_read_%s(v, %s, %s, %s, &%s));" % (macro, type_name, slot, what, quoted, target)]
        if type_name in gb.FLOAT_TYPES:
            limit = FLOAT_LIMIT if type_name == "float" else DOUBLE_LIMIT
            return ["{", "    double number_;", "    %s(br_number(v, %s, %s, %s, %s, &number_));" % (macro, slot, limit, what, quoted),
                    "    %s = (%s)number_;" % (target, type_name), "}"]
        range_ = gb.INT_TYPES[type_name]
        low, high = ("INT64_MIN", "INT64_MAX") if range_ is None else ("%dLL" % range_[0], "%dLL" % range_[1])
        return ["{", "    int64_t integer_;",
                "    %s(br_integer(v, %s, %s, %s, %s, %s, &integer_));" % (macro, slot, low, high, what, quoted),
                "    %s = (%s)integer_;" % (target, type_name), "}"]

    def push_value(self, type_name, value, table, name, macro, element=False):
        """Lines that write the C value into a field of the result table, or into a list when element is true."""
        quoted = '"%s", ' % name
        head = "v->append_" if element else "v->set_"
        field = "" if element else quoted
        if type_name == "char*":
            return ["if (%s)" % value, "    %s(%s%s(v, %s, %s%s));" % (macro, head, "text", table, field, value)]
        if type_name == "SvVector" or type_name in self.model.structs:
            helper = "br_push_vector" if type_name == "SvVector" else "br_push_" + type_name
            return ["{", "    uint32_t child_;", "    %s(%s%s(v, %s, %s&child_));" % (macro, head, "table", table, field),
                    "    %s(%s(v, child_, &%s));" % (macro, helper, value), "}"]
        if type_name in gb.FLOAT_TYPES:
            return ["%s(%s%s(v, %s, %s(double)%s));" % (macro, head, "number", table, field, value)]
        return ["%s(%s%s(v, %s, %s(int64_t)%s));" % (macro, head, "integer", table, field, value)]

    # -- structs
    def struct_reader(self, name):
        fields = [f for f in self.model.structs[name]["fields"] if f[1] != "size" and not f[1].startswith("reserved")]
        out = ["static SvResult br_read_%s(const SvLuaValues *v, uint32_t slot, const char *what, const char *name, %s *value)" % (name, name),
               "{"]
        if fields:
            out += ["    uint32_t item;", "    SvResult r;"]
        out += ["    BR_TRY(br_table(v, slot, what, name));"]
        if not fields:
            out += ["    (void)value;"]
        for type_name, field, count in fields:
            out.append('    r = v->field(v, slot, "%s", &item);' % field)
            out.append("    if (r == SV_OK) {")
            if count is None:
                lines = self.read_value(type_name, "item", '"field"', field, "value->" + field, "BR_TRY")
            elif type_name == "char":
                lines = ['BR_TRY(br_chars(v, item, "field", "%s", value->%s, sizeof value->%s));' % (field, field, field)]
            else:
                lines = ["{", "    uint32_t at, element;",
                         '    BR_TRY(br_array(v, item, %d, "field", "%s"));' % (count, field),
                         "    for (at = 0; at < %d; ++at) {" % count,
                         "        BR_TRY(v->element(v, item, at + 1, &element));"]
                lines += ["        " + line for line in self.read_value(
                    type_name, "element", '"field"', field, "value->%s[at]" % field, "BR_TRY")]
                lines += ["    }", "}"]
            if len(lines) > 2 and lines[0] == "{" and lines[-1] == "}":
                lines = [line[4:] if line.startswith("    ") else line for line in lines[1:-1]]
            out += ["        " + line for line in lines]
            out += ["    } else if (r != SV_NOT_FOUND)", "        return r;"]
        out += ["    return SV_OK;", "}"]
        return "\n".join(out)

    def struct_pusher(self, name):
        fields = [f for f in self.model.structs[name]["fields"] if f[1] != "size" and not f[1].startswith("reserved")]
        out = ["static SvResult br_push_%s(const SvLuaValues *v, uint32_t table, const %s *value)" % (name, name), "{"]
        if not fields:
            out += ["    (void)v;", "    (void)table;", "    (void)value;"]
        for type_name, field, count in fields:
            if count is None:
                lines = self.push_value(type_name, "value->" + field, "table", field, "BR_TRY")
            elif type_name == "char":
                lines = ["{", "    char text_[sizeof value->%s + 1];" % field,
                         "    memcpy(text_, value->%s, sizeof value->%s);" % (field, field),
                         "    text_[sizeof value->%s] = 0;" % field,
                         '    BR_TRY(v->set_text(v, table, "%s", text_));' % field, "}"]
            else:
                lines = ["{", "    uint32_t list_, at;", '    BR_TRY(v->set_table(v, table, "%s", &list_));' % field,
                         "    for (at = 0; at < %d; ++at) {" % count]
                lines += ["        " + line for line in self.push_value(
                    type_name, "value->%s[at]" % field, "list_", field, "BR_TRY", element=True)]
                lines += ["    }", "}"]
            out += ["    " + line for line in lines]
        out += ["    return SV_OK;", "}"]
        return "\n".join(out)

    # -- functions
    def function(self, table, function, plan):
        """Returns the code of one case of the bridge: a static function br_NAME(caller, v)."""
        name = function["name"]
        decls, reads, call, after, cleanup = [], [], [], [], []
        arguments, results = 0, 0
        for step in plan:
            kind, p = step[0], step[1]
            var, type_name, pname = "a_" + p["name"], p["type"], p["name"]
            if kind in ("in_scalar", "in_vector", "in_text", "in_struct", "in_fixed_array", "in_list"):
                slot = str(arguments)
                arguments += 1
            if kind == "in_scalar":
                decls.append("%s %s = 0;" % (type_name, var))
                reads += self.read_value(type_name, slot, '"argument"', pname, var, "BR")
                call.append(var)
            elif kind == "in_vector":
                decls.append("SvVector %s;" % var)
                reads.append("memset(&%s, 0, sizeof %s);" % (var, var))
                reads += self.read_value("SvVector", slot, '"argument"', pname, var, "BR")
                call.append("&" + var if p["stars"] else var)
            elif kind == "in_text":
                decls.append("const char *%s = NULL;" % var)
                reads.append('BR(br_text(v, %s, "argument", "%s", &%s));' % (slot, pname, var))
                call.append(var)
            elif kind == "in_struct":
                self.need("read", type_name)
                fields = self.model.structs[type_name]["fields"]
                decls.append("%s %s;" % (type_name, var))
                reads.append("memset(&%s, 0, sizeof %s);" % (var, var))
                reads.append('BR(br_read_%s(v, %s, "argument", "%s", &%s));' % (type_name, slot, pname, var))
                if fields and fields[0][1] == "size":
                    reads.append("%s.size = sizeof %s;" % (var, var))
                call.append("&" + var)
            elif kind == "in_fixed_array":
                count = step[2]
                if type_name in self.model.structs:
                    self.need("read", type_name)
                decls.append("%s %s[%d];" % (type_name, var, count))
                reads.append("memset(%s, 0, sizeof %s);" % (var, var))
                reads.append('BR(br_array(v, %s, %d, "argument", "%s"));' % (slot, count, pname))
                reads.append("for (at_ = 0; at_ < %d; ++at_) {" % count)
                reads.append("    uint32_t element_;")
                reads.append("    BR(v->element(v, %s, at_ + 1, &element_));" % slot)
                reads += ["    " + line for line in self.read_value(type_name, "element_", '"argument"', pname, "%s[at_]" % var, "BR")]
                reads.append("}")
                call.append(var)
            elif kind == "in_list":
                count_param = step[2]
                if type_name in self.model.structs:
                    self.need("read", type_name)
                n = "n_" + pname
                decls.append("uint32_t %s = 0;" % n)
                decls.append("%s *%s = NULL;" % (type_name, var))
                cleanup.append("free(%s);" % var)
                reads.append('BR(br_length(v, %s, "argument", "%s", &%s));' % (slot, pname, n))
                reads.append("%s = (%s *)calloc(%s ? %s : 1, sizeof *%s);" % (var, type_name, n, n, var))
                reads.append("if (!%s) {" % var)
                reads.append("    result = SV_LIMIT;")
                reads.append("    goto done;")
                reads.append("}")
                reads.append("for (at_ = 0; at_ < %s; ++at_) {" % n)
                reads.append("    uint32_t element_;")
                reads.append("    BR(v->element(v, %s, at_ + 1, &element_));" % slot)
                reads += ["    " + line for line in self.read_value(type_name, "element_", '"argument"', pname, "%s[at_]" % var, "BR")]
                reads.append("}")
                call += [var, n]
            elif kind == "out_scalar":
                decls.append("%s %s = 0;" % (type_name, var))
                call.append("&" + var)
                results += 1
                if type_name in gb.FLOAT_TYPES:
                    after.append("BR(v->return_number(v, (double)%s));" % var)
                else:
                    after.append("BR(v->return_integer(v, (int64_t)%s));" % var)
            elif kind in ("out_vector", "out_struct"):
                decls.append("%s %s;" % (type_name, var))
                reads.append("memset(&%s, 0, sizeof %s);" % (var, var))
                if kind == "out_struct":
                    self.need("push", type_name)
                    fields = self.model.structs[type_name]["fields"]
                    if fields and fields[0][1] == "size":
                        reads.append("%s.size = sizeof %s;" % (var, var))
                call.append("&" + var)
                results += 1
                helper = "br_push_vector" if kind == "out_vector" else "br_push_" + type_name
                after += ["{", "    uint32_t table_;", "    BR(v->new_table(v, &table_));", "    BR(%s(v, table_, &%s));" % (helper, var),
                          "    BR(v->return_table(v, table_));", "}"]
        if results > RESULTS_MAX:
            raise GenError("%s: %d results, and a call has at most %d" % (name, results, RESULTS_MAX))
        needs_at = any(s[0] in ("in_fixed_array", "in_list") for s in plan)
        out = ["static SvResult br_call_%s(SvOwner caller, const SvLuaValues *v)" % name, "{",
               "    const %s *api = br_library;" % table["struct"], "    SvResult result = SV_OK;"]
        out += ["    " + d for d in decls]
        if needs_at:
            out.append("    uint32_t at_;")
        if not arguments and not results:
            out.append("    (void)v;")
        out.append("    if (!api || !api->%s)" % name)
        out.append("        return SV_INCOMPATIBLE;")
        if arguments:
            out.append("    if (v->argc < %d)" % arguments)
            out.append('        return br_fail(v, "call", "%s", "needs %d argument%s");' % (name, arguments, "" if arguments == 1 else "s"))
        out += ["    " + line for line in reads]
        out.append("    result = api->%s(%s);" % (name, ", ".join(["caller"] + call)))
        out.append("    if (result != SV_OK)")
        out.append("        goto done;")
        out += ["    " + line for line in after]
        out.append("done:")
        out += ["    " + line for line in cleanup]
        out.append("    return result;")
        out.append("}")
        return "\n".join(out)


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


def generate(header, include_dirs):
    """Returns {file name: text} for the C file and the header."""
    model, table = read_library(header, include_dirs)
    stem = os.path.splitext(os.path.basename(header))[0]
    functions = table["functions"]
    if not functions:
        raise GenError("the table %s has no function" % table["struct"])
    if len(functions) > FUNCTIONS_MAX:
        raise GenError("the table %s has %d functions, and a bridge has at most %d" % (table["struct"], len(functions), FUNCTIONS_MAX))
    emitter = Emitter(model)
    bodies, names = [], []
    for function in functions:
        if len(function["name"]) > NAME_MAX:
            raise GenError("%s: the name is longer than %d bytes" % (function["name"], NAME_MAX))
        plan, reason = gb.classify(model, table, function)
        if plan is None:
            raise GenError("%s.%s: %s. Write this function by hand." % (table["api"], function["name"], reason))
        bodies.append(emitter.function(table, function, plan))
        names.append(function["name"])
    structs = [emitter.struct_pusher(n) for n in dependency_order(model, emitter.pushers)]
    structs += [emitter.struct_reader(n) for n in dependency_order(model, emitter.readers)]
    # The readers and pushers of a struct use the helpers too, so the helpers are chosen from all the code together.
    code = "\n".join(structs + bodies)
    chosen, used = [], code
    for helper_name, text in reversed(HELPERS):
        if helper_name + "(" in used:
            chosen.append(text)
            used += "\n" + text
    chosen.reverse()
    chosen = ["\n\n".join(chosen)] if chosen else []
    guard = re.sub(r"[^A-Z0-9]", "_", (stem + "_lua_h").upper())
    provide = stem + "_lua_provide"
    out = ["/* Generated by tools/sdk/gen_bridge.py from %s. Do not edit. */" % os.path.basename(header),
           "#include <stdint.h>", "#include <stdio.h>", "#include <stdlib.h>", "#include <string.h>",
           "#include \"sv_plugins_api.h\"", "#include \"sv_lua_bridge.h\"", "#include \"%s\"" % os.path.basename(header),
           "#include \"%s_lua.h\"" % stem, "",
           "#define SV_LUA_LIST_MAX %du" % LIST_MAX,
           "/* Returns from the function when a call gives a result other than SV_OK. */",
           "#define BR_TRY(call) do { SvResult br_result_ = (call); if (br_result_ != SV_OK) return br_result_; } while (0)",
           "/* The same inside a function of the bridge: the code at \"done\" frees what the call took. */",
           "#define BR(call) do { result = (call); if (result != SV_OK) goto done; } while (0)", "",
           "static const %s *br_library;" % table["struct"], ""]
    out += chosen
    out.append("")
    out += ["\n\n".join(structs)] if structs else []
    out.append("")
    out.append("\n\n".join(bodies))
    out.append("")
    out.append("static const char *const br_names[] = {")
    out += ['    "%s",' % n for n in names]
    out.append("};")
    out.append("")
    out.append("static SvResult SV_CALL br_call(SvOwner caller, uint32_t index, const SvLuaValues *values)")
    out.append("{")
    out.append("    switch (index) {")
    for i, n in enumerate(names):
        out.append("    case %d: return br_call_%s(caller, values);" % (i, n))
    out.append("    default: return SV_NOT_FOUND;")
    out.append("    }")
    out.append("}")
    out.append("")
    out.append("static const SvLuaBridge br_bridge = { sizeof br_bridge, SV_LUA_BRIDGE_VERSION, %d, br_names, br_call };" % len(names))
    out.append("")
    out.append("SvResult %s(const SvPlugins *plugins, SvOwner owner, const %s *table)" % (provide, table["struct"]))
    out.append("{")
    out.append("    if (!plugins || !table)")
    out.append("        return SV_INVALID;")
    out.append("    br_library = table;")
    out.append("    return plugins->provide(owner, \"%s.lua\", SV_LUA_BRIDGE_VERSION, &br_bridge);" % table["api"])
    out.append("}")
    out.append("")
    c_text = "\n".join(out)
    h_text = "\n".join([
        "/* Generated by tools/sdk/gen_bridge.py from %s. Do not edit. */" % os.path.basename(header),
        "#ifndef " + guard, "#define " + guard, "",
        "#include \"sv_plugins_api.h\"", "#include \"%s\"" % os.path.basename(header), "",
        "/* Call this in \"enable\", after the \"provide\" of %s. It offers the API %s.lua, so Lua plugins can call the library.\n"
        " * The table must stay valid while the plugin is active. */" % (table["api"], table["api"]),
        "#ifdef __cplusplus", 'extern "C" {', "#endif",
        "SvResult %s(const SvPlugins *plugins, SvOwner owner, const %s *table);" % (provide, table["struct"]),
        "#ifdef __cplusplus", "}", "#endif", "", "#endif", ""])
    return {stem + "_lua.c": c_text, stem + "_lua.h": h_text}


def main(argv):
    header, includes, output, check = None, [], ".", False
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg == "-I" and i + 1 < len(argv):
            includes.append(argv[i + 1])
            i += 1
        elif arg == "-o" and i + 1 < len(argv):
            output = argv[i + 1]
            i += 1
        elif arg == "--check":
            check = True
        elif arg.startswith("-"):
            print("unknown option " + arg)
            return 2
        else:
            header = arg
        i += 1
    if not header:
        print(__doc__)
        return 2
    includes = includes + [os.path.dirname(os.path.abspath(header))]
    try:
        files = generate(header, includes)
    except GenError as error:
        print("gen_bridge: " + str(error))
        return 1
    except (OSError, SystemExit) as error:
        print("gen_bridge: " + str(error))
        return 1
    status = 0
    for name, text in files.items():
        path = os.path.join(output, name)
        if check:
            current = open(path, encoding="utf-8", newline="").read().replace("\r\n", "\n") if os.path.exists(path) else ""
            if current != text:
                print("%s is old. Run gen_bridge.py." % path)
                status = 1
            continue
        os.makedirs(output, exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        print("wrote " + path)
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
