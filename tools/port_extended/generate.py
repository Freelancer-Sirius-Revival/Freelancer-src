r"""Write the files that follow from the port_extended.ini key tables.

The modules declare their keys in tables of PortExtended::Float / Double / Int / Bool calls next
to the code that reads them (src/include/Common/PortExtended.h). This script reads those
declarations from src/ and writes:

  docs/ini/port_extended.md                    the reference, one table per section
  bin/port_extended.ini                        the template, every key commented out at its default
  src/Game/Common/Core/PortExtendedNames.inc   the section and key names the loader accepts

  python -I tools/port_extended/generate.py           write the three files
  python -I tools/port_extended/generate.py --check   exit code 1 when a file is not up to date
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "src")
DOC_PATH = os.path.join(ROOT, "docs", "ini", "port_extended.md")
TEMPLATE_PATH = os.path.join(ROOT, "bin", "port_extended.ini")
NAMES_PATH = os.path.join(ROOT, "src", "Game", "Common", "Core", "PortExtendedNames.inc")

CALL = re.compile(r"PortExtended::(Float|Double|Int|Bool)\s*\(")
TYPE_NAMES = {"Float": "float", "Double": "double", "Int": "int", "Bool": "bool"}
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


def number_value(argument, text, path):
    argument = argument.strip()
    if argument in LIMITS:
        return LIMITS[argument]
    if argument.startswith("-") and argument[1:].strip() in LIMITS:
        return -LIMITS[argument[1:].strip()]
    if argument in ("true", "false"):
        return 1.0 if argument == "true" else 0.0
    literal = re.fullmatch(r"([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)[fF]?", argument)
    if literal:
        return float(literal.group(1))
    named = re.search(r"\b(?:constexpr|const)\s+[\w:]+\s+" + re.escape(argument) + r"\s*=\s*([^;]+);",
                      text)
    if named:
        return number_value(named.group(1), text, path)
    raise ValueError("%s: cannot read the number %s" % (path, argument))


def format_number(value, type_name):
    if type_name == "bool":
        return "true" if value else "false"
    if type_name == "int" or value == int(value) and abs(value) < 1e15:
        return "%d" % value
    return "%.9g" % value


def read_keys():
    keys = []
    for path in source_files():
        with open(path, encoding="utf-8", errors="replace") as handle:
            raw = handle.read()
        if "PortExtended::" not in raw:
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
            key.default = number_value(arguments[3], text, path)
            key.side = SIDES[arguments[4].split("::")[-1]]
            if key.type == "bool":
                key.unit = ""
                key.description = string_value(arguments[5])
            else:
                key.unit = string_value(arguments[5])
                key.description = string_value(arguments[6])
            key.min = key.max = None
            key.squared = False
            while True:
                chained = re.match(r"\s*\.\s*(Range|AtLeast|Squared)\s*\(", text[after:])
                if not chained:
                    break
                values, after = call_arguments(text, after + chained.end() - 1)
                if chained.group(1) == "Range":
                    key.min = number_value(values[0], text, path)
                    key.max = number_value(values[1], text, path)
                elif chained.group(1) == "AtLeast":
                    key.min = number_value(values[0], text, path)
                else:
                    key.squared = True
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


def range_text(key):
    if key.type == "bool":
        return "true, false"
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
    lines = [
        "# port_extended.ini",
        "",
        "`port_extended.ini` holds values that the original game keeps in its code: distances, "
        "speeds, times and limits that modders change by patching the binaries. Only the port "
        "reads it. `freelancer.ini` names it in `[Data]` like the other data files, "
        "`port_extended = port_extended.ini`, relative to the data folder; without that line or "
        "without a key every value is the original one.",
        "",
        "*File location:* any path relative to the data folder, as `freelancer.ini` names it. "
        "The template [bin/port_extended.ini](../../bin/port_extended.ini) lists every key at its "
        "default, commented out.",
        "",
        "Values are plain numbers in the unit given below; `bool` takes `true` or `false`. A "
        "value outside its range, of the wrong type, or under an unknown section or key is logged "
        "once through FDUMP as an error (file, section, key, value and what is allowed) and the "
        "default stays. A key given twice takes the last line. *Read by* names the side that "
        "uses the value; *must match* means client and server each read their own file and have "
        "to hold the same value for the game to stay in step. The client reads the file at "
        "start-up; Server.dll and Content.dll take the values when they load.",
        "",
        "This page, the template and `src/Game/Common/Core/PortExtendedNames.inc` are written by "
        "`tools/port_extended/generate.py` from the key tables in the code "
        "([PortExtended.h](../../src/include/Common/PortExtended.h)).",
        "",
    ]
    for section, section_keys in sections(keys):
        lines.append("## `[%s]`" % section)
        lines.append("")
        lines.append("| Key | Type | Default | Unit | Range | Read by | Description | Declared in |")
        lines.append("|---|---|---|---|---|---|---|---|")
        for key in section_keys:
            lines.append("| `%s` | %s | %s | %s | %s | %s | %s | [%s](../../%s) |" % (
                key.name, key.type, format_number(key.default, key.type), key.unit or "-",
                range_text(key), key.side, key.description.replace("|", "\\|"),
                os.path.basename(key.path), key.path))
        lines.append("")
    return "\n".join(lines)


def template_text(keys):
    lines = [
        "; port_extended.ini: the port's own settings for values the original keeps in its code.",
        "; Reference: docs\\ini\\port_extended.md. Copy this file into the data folder and name it in",
        "; freelancer.ini: [Data] port_extended = port_extended.ini. Every key below is commented",
        "; out at its default; remove the ';' in front of a key to change it.",
        "; Written by tools\\port_extended\\generate.py from the key tables in the code.",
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
            lines.append(";%s = %s\t\t; %s" % (key.name, format_number(key.default, key.type),
                                                 ", ".join(notes)))
    return "\n".join(lines) + "\n"


def names_text(keys):
    lines = ["// The section and key of every port_extended.ini key the modules declare. Written by",
             "// tools/port_extended/generate.py from the key tables; do not edit."]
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
