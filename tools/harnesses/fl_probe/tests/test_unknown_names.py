"""The tables of INIReader::WarnUnknownNames, in the headers <module>FileNames.h: no name is listed
twice, and the client's keys of the archetypes are those that
src/Freelancer/Client/Common/CliArch.cpp reads, section by section. FLServer has no client part and
would otherwise report them as unknown keys."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

SRC = Path(__file__).resolve().parents[4] / "src"
CLI_ARCH = SRC / "Freelancer/Client/Common/CliArch.cpp"
ARCH_LOD = SRC / "Freelancer/Client/Common/Graphics/ArchLod.cpp"
LOADER = SRC / "Game/Common/Archetypes/ArchetypeLoader.cpp"
COMMON_NAMES = SRC / "Game/Common/INI/CommonFileNames.h"

BASE_CLASS = "CCliObjArchetype"
SECTIONS = {"A_CLASS_SHIP": {"ship"}, "A_CLASS_SOLAR": {"solar"},
            "A_CLASS_ASTEROID": {"asteroid", "asteroidmine"}, "A_CLASS_DYNAMIC_ASTEROID": {"dynamicasteroid"}}
# Common reads these keys first.
READ_BY_COMMON = {("solar", "ids_info")}


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8-sig")


def client_keys() -> dict[str, set[str]]:
    """The keys of each section; "" has those that every companion reads."""
    source = read(CLI_ARCH)
    own: dict[str, set[str]] = {}
    base: dict[str, str] = {}
    for name, body in re.findall(r"bool (CCli\w+)::Read\(INIReader\* reader\)\n(    \{.*?\n    \})", source, re.S):
        own[name] = {key.lower() for key in re.findall(r'IsValue\("(\w+)"\)|\{ "(\w+)", &', body) for key in key if key}
        parent = re.search(r"(CCli\w+)::Read\(reader\)", body)
        if parent:
            base[name] = parent.group(1)
    lod_value = re.search(r"bool ReadLODValue\(.*?\n    \}", read(ARCH_LOD), re.S).group(0)
    own[BASE_CLASS] |= {key.lower() for key in re.findall(r'IsValue\("(\w+)"\)', lod_value)}

    sections = dict(SECTIONS)
    for section, class_id in re.findall(r'\{ "(\w+)", Archetype::(A_CLASS_\w+) \}', read(LOADER)):
        sections.setdefault(class_id, set()).add(section.lower())

    keys = {"": own[BASE_CLASS]}
    factory = source[source.index("CCliObjFactoryArchetype::Create"):]
    for cases, companion in re.findall(
            r"((?:case A_CLASS_\w+:\s*)+)\{\s*(?:NewCompanion<|CCli\w+\* \w+ = new )(CCli\w+)", factory):
        names: set[str] = set()
        while companion != BASE_CLASS:
            names |= own.get(companion, set())
            companion = base.get(companion, BASE_CLASS)
        for class_id in re.findall(r"A_CLASS_\w+", cases):
            for section in sections[class_id]:
                section_names = {name for name in names if (section, name) not in READ_BY_COMMON}
                if section_names:
                    keys[section] = section_names
    return keys


def tables(path: Path) -> dict[str, list[tuple[str, str, str]]]:
    """(reason, section, key) of each row by table; "" for EVERY_SECTION and WHOLE_SECTION."""
    found = {}
    for name, body in re.findall(r"constexpr UnreadName (\w+)\[\] = \{\n(.*?)\n\};", read(path), re.S):
        rows = [line.strip() for line in body.splitlines() if line.strip() and not line.strip().startswith("//")]
        found[name] = []
        for row in rows:
            match = re.fullmatch(
                r'\{(READ_ELSEWHERE|READ_NOWHERE), (?:EVERY_SECTION|"([^"]+)"), (?:WHOLE_SECTION|"([^"]+)")\},', row)
            if match is None:
                raise ValueError(f"{path.name}: {name}: {row}")
            found[name].append((match.group(1), (match.group(2) or "").lower(), (match.group(3) or "").lower()))
    return found


def listed_keys() -> dict[str, set[str]]:
    keys: dict[str, set[str]] = {}
    for reason, section, key in tables(COMMON_NAMES)["ARCHETYPE_NAMES"]:
        if reason == "READ_ELSEWHERE" and key:
            keys.setdefault(section, set()).add(key)
    return keys


class TablesTest(unittest.TestCase):
    def test_each_name_is_listed_once(self):
        headers = sorted(SRC.rglob("*FileNames.h"))
        self.assertIn(COMMON_NAMES, headers)
        for header in headers:
            for table, rows in tables(header).items():
                names = [(section, key) for _, section, key in rows]
                doubled = {name for name in names if names.count(name) > 1}
                with self.subTest(header=header.name, table=table):
                    self.assertTrue(rows)
                    self.assertFalse(doubled)


class ClientArchetypeKeysTest(unittest.TestCase):
    def test_keys_match_the_client(self):
        expected = client_keys()
        listed = listed_keys()
        self.assertGreater(len(expected), 15)
        for section, keys in expected.items():
            with self.subTest(section=section or "every section"):
                self.assertEqual(listed.get(section), keys)
        self.assertEqual(set(listed), set(expected))


if __name__ == "__main__":
    unittest.main()
