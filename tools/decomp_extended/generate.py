r"""Write the files that follow from the decomp_extended.ini key tables.

The modules declare their keys in tables of DecompExtended::Float / Double / Int / Bool / Text /
Colour / Enum / Flags / IntList calls next to the code that reads them (src/include/Common/DecompExtended.h). This script reads those
declarations from src/ and writes:

  docs/ini/decomp_extended.md                    the reference, one table per section
  bin/decomp_extended.ini                        the template, every key commented out at its default
  src/Game/Common/Core/DecompExtendedNames.inc   the section and key names the loader accepts

  python -I tools/decomp_extended/generate.py           write the three files
  python -I tools/decomp_extended/generate.py --check   exit code 1 when a file is not up to date
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "src")
DOC_PATH = os.path.join(ROOT, "docs", "ini", "decomp_extended.md")
TEMPLATE_PATH = os.path.join(ROOT, "bin", "decomp_extended.ini")
NAMES_PATH = os.path.join(ROOT, "src", "Game", "Common", "Core", "DecompExtendedNames.inc")

CALL = re.compile(r"DecompExtended::(Float|Double|Int|Bool|Text|Colour|Enum|Flags|IntList)\s*\(")
TYPE_NAMES = {"Float": "float", "Double": "double", "Int": "int", "Bool": "bool", "Text": "text",
              "Colour": "colour", "Enum": "enum", "Flags": "flags", "IntList": "int list"}
TEXT_FORMS = {"FileName": "file name", "DataFile": "data file", "List": "list"}
SIDES = {
    "SIDE_CLIENT": "client",
    "SIDE_SERVER": "server",
    "SIDE_BOTH": "client and server",
    "SIDE_MUST_MATCH": "client and server, must match",
}
LIMITS = {"FLT_MAX": 3.402823466e38, "DBL_MAX": 1.7976931348623157e308,
          "INT_MAX": 2147483647.0, "INT_MIN": -2147483648.0}


class Key:
    pass


def source_files():
    for directory, subdirs, files in os.walk(SRC):
        subdirs[:] = [name for name in subdirs if name.lower() != "obj"]
        for name in files:
            if name.endswith((".cpp", ".h")):
                yield os.path.join(directory, name)


def strip_comments(text):
    # Comments become spaces of the same length, so offsets and line numbers stay; string
    # literals are kept.
    out = []
    index = 0
    while index < len(text):
        char = text[index]
        if char in "\"'":
            end = index + 1
            while text[end] != char:
                end += 2 if text[end] == "\\" else 1
            out.append(text[index:end + 1])
            index = end + 1
        elif text.startswith("//", index):
            end = text.find("\n", index)
            end = len(text) if end < 0 else end
            out.append(" " * (end - index))
            index = end
        elif text.startswith("/*", index):
            end = text.index("*/", index) + 2
            out.append(re.sub(r"[^\n]", " ", text[index:end]))
            index = end
        else:
            out.append(char)
            index += 1
    return "".join(out)


def call_arguments(text, start):
    """The top-level arguments of the call whose '(' is at start, and the offset after ')'."""
    arguments = []
    depth = 0
    current = []
    index = start
    while True:
        char = text[index]
        if char == '"':
            end = index + 1
            while text[end] != '"':
                end += 2 if text[end] == "\\" else 1
            current.append(text[index:end + 1])
            index = end + 1
            continue
        if char == "(":
            depth += 1
            if depth > 1:
                current.append(char)
        elif char == ")":
            depth -= 1
            if depth == 0:
                arguments.append("".join(current).strip())
                return arguments, index + 1
            current.append(char)
        elif char == "," and depth == 1:
            arguments.append("".join(current).strip())
            current = []
        else:
            current.append(char)
        index += 1


def string_value(argument):
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', argument)
    if not parts:
        raise ValueError("not a string literal: " + argument)
    return "".join(parts).replace("\\'", "'").replace('\\"', '"')


_HEADER_CACHE = {}


def _header_text(include_name, source_path):
    for base in (os.path.dirname(source_path), os.path.join(SRC, "include")):
        candidate = os.path.normpath(os.path.join(base, include_name))
        if os.path.isfile(candidate):
            if candidate not in _HEADER_CACHE:
                with open(candidate, encoding="utf-8", errors="replace") as handle:
                    _HEADER_CACHE[candidate] = strip_comments(handle.read())
            return _HEADER_CACHE[candidate], candidate
    return None, None


def _lookup_named_number(name, text, path):
    const_pat = r"\b(?:constexpr|const)\s+[\w:\s]+?\b" + re.escape(name) + r"\s*=\s*([^;]+);"
    enum_pat = r"(?:^|[,{])\s*" + re.escape(name) + r"\s*=\s*([^,}\n;]+)"
    define_pat = r"^\s*#\s*define\s+" + re.escape(name) + r"\s+([^\n]+)"
    for pat in (const_pat, enum_pat, define_pat):
        match = re.search(pat, text, re.M)
        if match:
            return match.group(1).strip(), text, path
    for inc in re.findall(r'^\s*#\s*include\s+"([^"]+)"', text, re.M):
        htext, hpath = _header_text(inc, path)
        if not htext:
            continue
        for pat in (const_pat, enum_pat, define_pat):
            match = re.search(pat, htext, re.M)
            if match:
                return match.group(1).strip(), htext, hpath
    return None


def number_value(argument, text, path):
    argument = argument.strip()
    if argument in LIMITS:
        return LIMITS[argument]
    if argument.startswith("-") and argument[1:].strip() in LIMITS:
        return -LIMITS[argument[1:].strip()]
    if argument in ("true", "false"):
        return 1.0 if argument == "true" else 0.0
    if argument.startswith("(") and argument.endswith(")"):
        return number_value(argument[1:-1], text, path)
    cast = re.fullmatch(r"\((?:double|float|int|unsigned int)\)\s*(.+)", argument)
    if cast:
        return number_value(cast.group(1), text, path)
    hexadecimal = re.fullmatch(r"[-+]?0[xX][0-9a-fA-F]+[uUlL]*", argument)
    if hexadecimal:
        return float(int(argument.rstrip("uUlL"), 16))
    literal = re.fullmatch(r"([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)[fF]?", argument)
    if literal:
        return float(literal.group(1))
    if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", argument):
        found = _lookup_named_number(argument, text, path)
        if found:
            return number_value(found[0], found[1], found[2])
    raise ValueError("%s: cannot read the number %s" % (path, argument))


def format_number(value, type_name):
    if type_name == "bool":
        return "true" if value else "false"
    if type_name == "int" or value == int(value) and abs(value) < 1e15:
        return "%d" % value
    return "%.9g" % value


def array_size(variable, text, path):
    """The element count in the definition of the array variable in text; None when not found."""
    name = variable.split("::")[-1].strip()
    match = re.search(r"\b" + re.escape(name) + r"\s*\[\s*([^\]]+?)\s*\]", text)
    if not match:
        return None
    try:
        return int(number_value(match.group(1), text, path))
    except ValueError:
        return None


def name_table(argument, text, path):
    """The (name, value expression) pairs of a DecompExtended::EnumName array defined in text."""
    match = re.search(r"\b" + re.escape(argument.strip()) + r"\s*\[[^\]]*\]\s*=\s*\{(.*?)\};",
                      text, re.S)
    if not match:
        raise ValueError("%s: cannot find the names %s" % (path, argument))
    return [(name, value.strip()) for name, value in
            re.findall(r'\{\s*"([^"]*)"\s*,\s*([^}]*?)\s*\}', match.group(1))]


def defined_expression(argument, text):
    named = re.search(r"\b(?:constexpr|const)\s+[\w:\s]+?\b" + re.escape(argument) +
                      r"\s*=\s*([^;]+);", text)
    return named.group(1).strip() if named else None


def enum_name(argument, table, text, path):
    """The name of the table entry whose value the expression argument is."""
    argument = argument.strip()
    for name, value in table:
        if value == argument:
            return name
    try:
        number = number_value(argument, text, path)
    except ValueError:
        number = None
    for name, value in table:
        try:
            if number is not None and number_value(value, text, path) == number:
                return name
        except ValueError:
            pass
    expression = defined_expression(argument, text)
    if expression is not None:
        return enum_name(expression, table, text, path)
    raise ValueError("%s: %s is none of the names' values" % (path, argument))


def flag_names(argument, table, text, path):
    """The names whose values the expression argument combines with '|'."""
    argument = argument.strip()
    try:
        if number_value(argument, text, path) == 0:
            return []
    except ValueError:
        pass
    names = []
    for part in argument.split("|"):
        part = part.strip().strip("()").strip()
        try:
            names.append(enum_name(part, table, text, path))
        except ValueError:
            expression = defined_expression(part, text)
            if expression is None:
                raise
            names.extend(flag_names(expression, table, text, path))
    return names


def colour_value(argument, text, path):
    """The components of a DecompExtended::Rgb / Rgba argument."""
    match = re.fullmatch(r"(?:DecompExtended::)?(Rgba?)\s*\((.*)\)", argument.strip(), re.S)
    if not match:
        raise ValueError("%s: not an Rgb or Rgba colour: %s" % (path, argument))
    components = [int(number_value(value, text, path)) for value in match.group(2).split(",")]
    if len(components) != (4 if match.group(1) == "Rgba" else 3):
        raise ValueError("%s: wrong number of components: %s" % (path, argument))
    return components


def read_arguments(key, arguments, text, path):
    """Default, side, unit and description of a declaration, by its type."""
    key.capacity = None
    key.default_text = None
    if key.type == "text":
        # Text(section, name, variable, "default", side, description)
        key.default_text = string_value(arguments[3])
        key.capacity = array_size(key.variable, text, path)
        side, unit, description = arguments[4], None, arguments[5]
    elif key.type == "colour":
        # Colour(section, name, &variable, Rgb(...) or Rgba(...), layout, side, description)
        key.default_text = ", ".join(str(value) for value in colour_value(arguments[3], text, path))
        key.alpha = key.default_text.count(",") == 3
        side, unit, description = arguments[5], None, arguments[6]
    elif key.type in ("enum", "flags"):
        # Enum / Flags(section, name, &variable, default, NAMES, side, description)
        key.names = [name for name, value in name_table(arguments[4], text, path)]
        table = name_table(arguments[4], text, path)
        if key.type == "enum":
            key.default_text = enum_name(arguments[3], table, text, path)
        else:
            key.default_text = ", ".join(flag_names(arguments[3], table, text, path))
        side, unit, description = arguments[5], None, arguments[6]
    elif key.type == "int list":
        # IntList(section, name, variable, count, "default", side, unit, description)
        key.default_text = ", ".join(value.strip() for value in
                                     string_value(arguments[4]).split(",") if value.strip())
        key.capacity = array_size(key.variable, text, path)
        key.counted = arguments[3].strip() not in ("nullptr", "NULL", "0")
        side, unit, description = arguments[5], arguments[6], arguments[7]
    elif key.type == "bool":
        side, unit, description = arguments[4], None, arguments[5]
    else:
        side, unit, description = arguments[4], arguments[5], arguments[6]
    if key.default_text is None:
        key.default = number_value(arguments[3], text, path)
    key.side = SIDES[side.split("::")[-1]]
    key.unit = string_value(unit) if unit is not None else ""
    key.description = string_value(description)


def read_keys():
    keys = []
    for path in source_files():
        with open(path, encoding="utf-8", errors="replace") as handle:
            raw = handle.read()
        if "DecompExtended::" not in raw:
            continue
        text = strip_comments(raw)
        for match in CALL.finditer(text):
            arguments, after = call_arguments(text, match.end() - 1)
            key = Key()
            key.type = TYPE_NAMES[match.group(1)]
            key.path = os.path.relpath(path, ROOT).replace("\\", "/")
            key.line = text.count("\n", 0, match.start()) + 1
            key.section = string_value(arguments[0])
            key.name = string_value(arguments[1])
            key.variable = arguments[2].lstrip("&").strip()
            read_arguments(key, arguments, text, path)
            key.min = key.max = None
            key.squared = False
            key.form = None
            while True:
                chained = re.match(r"\s*\.\s*(Range|AtLeast|Squared|FileName|DataFile|List)\s*\(",
                                   text[after:])
                if not chained:
                    break
                values, after = call_arguments(text, after + chained.end() - 1)
                if chained.group(1) == "Range":
                    key.min = number_value(values[0], text, path)
                    key.max = number_value(values[1], text, path)
                elif chained.group(1) == "AtLeast":
                    key.min = number_value(values[0], text, path)
                elif chained.group(1) == "Squared":
                    key.squared = True
                else:
                    key.form = TEXT_FORMS[chained.group(1)]
            keys.append(key)
    names = {}
    for key in keys:
        names.setdefault((key.section.lower(), key.name.lower()), []).append(key)
    for found in names.values():
        if len(found) > 1:
            raise ValueError("[%s] %s is declared more than once: %s" % (
                found[0].section, found[0].name,
                ", ".join("%s:%d" % (key.path, key.line) for key in found)))
    keys.sort(key=lambda key: (key.section.lower(), key.path, key.line))
    return keys


def default_display(key):
    """The default as the file writes it."""
    if key.default_text is not None:
        return key.default_text
    return format_number(key.default, key.type)


def number_range(key):
    if key.min is not None and key.max is not None:
        return "%s to %s" % (format_number(key.min, "int"), format_number(key.max, "int"))
    if key.min is not None:
        return "at least %s" % format_number(key.min, "int")
    return None


def range_text(key):
    if key.type == "bool":
        return "true, false"
    if key.type == "text":
        size = "" if key.capacity is None else ", up to %d characters" % (key.capacity - 1)
        kinds = {None: "any text", "file name": "a file or folder name, no path",
                 "data file": "path of an existing file, relative to the data folder",
                 "list": "names separated by commas"}
        return kinds[key.form] + size
    if key.type == "colour":
        return "r, g, b, a or r, g, b, each 0 to 255" if key.alpha else "r, g, b, each 0 to 255"
    if key.type == "enum":
        return "one of " + ", ".join(key.names)
    if key.type == "flags":
        return "any of " + ", ".join(key.names) + ", separated by commas, or nothing"
    if key.type == "int list":
        count = "" if key.capacity is None else "%d " % key.capacity
        values = ("up to %svalues" if key.counted else "%svalues") % count
        each = number_range(key)
        return values + (", each " + each if each else "")
    if key.min is not None and key.max is not None:
        return "%s to %s" % (format_number(key.min, key.type), format_number(key.max, key.type))
    if key.min is not None:
        return "at least %s" % format_number(key.min, key.type)
    return "any"


def sections(keys):
    order = []
    for key in keys:
        if key.section not in order:
            order.append(key.section)
    return [(section, [key for key in keys if key.section == section]) for section in order]


def doc_text(keys):
    grouped = sections(keys)
    toc_links = " · ".join(
        "[`[%s]`](#%s)" % (sec, sec.lower())
        for sec, _ in grouped
    )
    lines = [
        "# decomp_extended.ini",
        "",
        "`decomp_extended.ini` holds values that the original game keeps in its code: distances, "
        "speeds, times and limits that modders change by patching the binaries. Only the decomp "
        "reads it. Without the file or without a key every value is the default the tables below "
        "give. Most defaults are the original's values; [deviations.md](../deviations.md#defaults-that-differ-from-the-original) "
        "(along with `[Display] mode` and `[Lighting] object_light_count`) lists every key whose "
        "default differs from the original.",
        "",
        "*File location:* `decomp_extended.ini` in the data folder, beside the EXE "
        "(`freelancer.exe`, `FLServer.exe`), or both. When both exist both are read: the data "
        "folder's first, then the one beside the EXE, whose values take precedence for a key both "
        "set (a mod ships its values in the data folder, a player overrides them beside the EXE). "
        "A rejected value in the file beside the EXE leaves the data folder's value. Errors name "
        "the file they are in. The line `decomp_extended = <name or path>` in `[Data]` of "
        "`freelancer.ini` is optional: it names another file, a relative name looked for in the "
        "same two folders and read in the same order, an absolute path read alone; "
        "`decomp_extended = none` or an empty value reads no file. A log line at start names the "
        "files read (full paths), or says that none was found. "
        "The template [bin/decomp_extended.ini](../../bin/decomp_extended.ini) lists every key at its "
        "default, commented out; read as it is, it overrides nothing.",
        "",
        "*Value syntax and validation* (names are case-insensitive; repeated keys use the last line; "
        "out-of-range, wrong-type, or unknown entries are logged once via `FDUMP` and keep the default):",
        "",
        "- **Numbers** (`int`, `float`): plain numbers in the unit given below.",
        "- **`bool`**: `true` or `false`.",
        "- **`text`**: raw text without quotes.",
        "- **`colour`**: `r, g, b` or `r, g, b, a` (0–255 per channel; omitting alpha keeps the default alpha).",
        "- **`enum` / `flags`**: one name (or comma-separated names, or empty for `flags`) from the Range column.",
        "- **`int list`**: comma-separated whole numbers.",
        "- ***Read by* / *must match***: names which side reads the key; *must match* means client and server each read their own file and must agree.",
        "",
        "*When it is read:* once, at process start. "
        "`freelancer.exe` reads it right after `[Freelancer] data path`, before the error log, "
        "the spew log, the window, the engine DLLs and the performance options; `FLServer.exe` "
        "reads it once it has opened the data folder. A DLL that loads later takes the values "
        "when it loads. Its log lines reach the game's log once the log is set up "
        "(`[Error]` in `freelancer.ini`; on the server, when the server starts).",
        "",
        "This page, the template and `src/Game/Common/Core/DecompExtendedNames.inc` are written by "
        "`tools/decomp_extended/generate.py` from the key tables in the code "
        "([DecompExtended.h](../../src/include/Common/DecompExtended.h)).",
        "",
        "## Sections",
        "",
        toc_links,
        "",
    ]
    for section, section_keys in grouped:
        lines.append("## `[%s]`" % section)
        lines.append("")
        lines.append("| Key | Type | Default | Unit | Range | Read by | Description | Declared in |")
        lines.append("|---|---|---|---|---|---|---|---|")
        for key in section_keys:
            lines.append("| `%s` | %s | %s | %s | %s | %s | %s | [%s](../../%s) |" % (
                key.name, key.type, default_display(key), key.unit or "-",
                range_text(key), key.side, key.description.replace("|", "\\|"),
                os.path.basename(key.path), key.path))
        lines.append("")
    return "\n".join(lines)


def template_text(keys):
    lines = [
        "; decomp_extended.ini: the decomp's own settings for values the original keeps in its code.",
        "; Reference: docs\\ini\\decomp_extended.md. Read from the data folder and from beside the EXE;",
        "; when both exist, the values beside the EXE take precedence. [Data] decomp_extended in",
        "; freelancer.ini can name another file or switch it off (none). Every key below is commented",
        "; out at its default, so this file overrides nothing as it is; remove the ';' in front of a",
        "; key to change it.",
        "; Written by tools\\decomp_extended\\generate.py from the key tables in the code.",
    ]
    for section, section_keys in sections(keys):
        lines.append("")
        lines.append("[%s]" % section)
        for key in section_keys:
            notes = [key.unit] if key.unit else []
            notes.append(range_text(key))
            if key.side.endswith("must match"):
                notes.append("client and server must match")
            lines.append("; " + key.description)
            lines.append(";%s = %s\t\t; %s" % (key.name, default_display(key),
                                                 ", ".join(notes)))
    return "\n".join(lines) + "\n"


def names_text(keys):
    lines = ["// The section and key of every decomp_extended.ini key the modules declare. Written by",
             "// tools/decomp_extended/generate.py from the key tables; do not edit."]
    for key in keys:
        lines.append('{"%s", "%s"},' % (key.section, key.name))
    return "\n".join(lines) + "\n"


def write(path, text, check):
    old = None
    if os.path.exists(path):
        with open(path, encoding="utf-8", newline="") as handle:
            old = handle.read().replace("\r\n", "\n")
    if old == text:
        return True
    if check:
        print("not up to date: " + os.path.relpath(path, ROOT))
        return False
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(text)
    print("wrote " + os.path.relpath(path, ROOT))
    return True


def main():
    check = "--check" in sys.argv[1:]
    keys = read_keys()
    current = True
    current &= write(DOC_PATH, doc_text(keys), check)
    current &= write(TEMPLATE_PATH, template_text(keys), check)
    current &= write(NAMES_PATH, names_text(keys), check)
    print("%d keys in %d sections" % (len(keys), len(sections(keys))))
    return 0 if current else 1


if __name__ == "__main__":
    sys.exit(main())
