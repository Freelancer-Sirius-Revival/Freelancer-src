"""The client's keys of the archetypes in src/Game/Common/INI/UnknownNames.cpp are those that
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
UNKNOWN_NAMES = SRC / "Game/Common/INI/UnknownNames.cpp"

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


def listed_keys() -> dict[str, set[str]]:
    source = read(UNKNOWN_NAMES)
    table = source[source.index("READ_ELSEWHERE = {"):]
    table = table[:table.index("\n    };")]
    rows = re.findall(r'\{(nullptr|"\w+"), \{([^}]*)\}\}', table)
    return {section.strip('"').lower().replace("nullptr", ""): {key.lower() for key in re.findall(r'"(\w+)"', keys)}
            for section, keys in rows}


class ClientArchetypeKeysTest(unittest.TestCase):
    def test_keys_match_the_client(self):
        expected = client_keys()
        listed = listed_keys()
        self.assertGreater(len(expected), 15)
        for section, keys in expected.items():
            with self.subTest(section=section or "every section"):
                self.assertEqual(listed.get(section), keys)


if __name__ == "__main__":
    unittest.main()
