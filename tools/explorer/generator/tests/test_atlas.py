"""Unit tests for the atlas content (docs/atlas/): parsing, validation against the model, output."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.atlas import build_and_validate_atlas, write_atlas_shards

SOURCE = """// Ship.cpp
void CShip::Fire(int count)
{
    int shots = count;
    if (shots > 0)
        Launch(shots);
    Report(shots);
}
"""


def _symbols():
    def cls(name, derived=(), module="Common"):
        return {
            "id": name, "name": name, "qualifiedName": name, "kind": "class", "module": module,
            "declaration": {"file": "src/Ship.h", "line": 1, "col": 1},
            "derived": [{"symbolId": d, "name": d, "module": module} for d in derived],
        }

    return {
        "CObject": cls("CObject", ["CSimple"]),
        "CSimple": cls("CSimple", ["CShip"]),
        "CShip": cls("CShip"),
        "CLoose": cls("CLoose"),
        "CShip::Fire": {
            "id": "CShip::Fire", "name": "Fire", "qualifiedName": "CShip::Fire", "kind": "method",
            "module": "Common",
            "declaration": {"file": "src/Ship.cpp", "line": 2, "col": 1},
            "definition": {"file": "src/Ship.cpp", "line": 2, "col": 1},
            "body": [2, 8],
        },
    }


INI_INDEX = {"items": [{"id": "section:[ship]", "kind": "section", "name": "[Ship]"}]}

SUBJECT = """---
title: Ships
summary: Ships of the game.
icon: ship
order: 1
---
A ship is a [[CShip]].

## Start here
- [[CShip]]: the ship.
- [[CShip::Fire]]: firing.
- [[CSimple]]: the base.
- [[CObject]]: the root.
- [[src/Ship.cpp]]: the file.

## Where it lives
- Common: the [[CShip]] class.

## Data files
- DATA/SHIPS/shiparch.ini [Ship]: ship archetypes.
"""

TRAIL = """---
title: Firing
summary: A shot.
icon: gun
subjects: [ships]
---
Intro text.

## The count
The count is copied.

:::excerpt CShip::Fire
from: int shots
to: if \\(shots
:::

## The launch
Shots launch.

:::excerpt CShip::Fire
from: Launch
:::

## The report
The shots are reported.

:::excerpt src/Ship.cpp
from: Report
to: Report
:::
"""

TREE = """---
title: Objects
summary: The object tree.
icon: class
root: CObject
subjects: [ships]
---
The tree.

## Classes
- [[CObject]]: the root.
- [[CSimple]] (physics): adds a body.
"""

MODULE = """---
module: Common
subjects: [ships]
---
The shared runtime.

## Entry points
- [[CShip]]: the ship.
"""


class TestAtlas(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        (self.root / "src").mkdir()
        (self.root / "src" / "Ship.cpp").write_text(SOURCE, encoding="utf-8")
        self.files = {"src/Ship.cpp": object(), "src/Ship.h": object()}
        self.atlas = self.root / "docs" / "atlas"
        for sub in ("subjects", "trails", "trees", "modules"):
            (self.atlas / sub).mkdir(parents=True)
        self.write("subjects/ships.md", SUBJECT)
        self.write("trails/firing.md", TRAIL)
        self.write("trees/objects.md", TREE)
        self.write("modules/Common.md", MODULE)

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, rel, text):
        (self.atlas / rel).write_text(text, encoding="utf-8")

    def build(self):
        return build_and_validate_atlas(
            repo_root=self.root,
            symbols=_symbols(),
            files=self.files,
            modules={"Common", "Server"},
            guide_titles={},
            icons={"ship", "gun", "class", "physics"},
            ini_index=INI_INDEX,
            atlas_dir=self.atlas,
        )

    def test_valid_content_builds(self):
        bundle, errors, warnings = self.build()
        self.assertEqual(errors, [], [e.format() for e in errors])
        subject = bundle["subjects"][0]
        self.assertEqual([e["name"] for e in subject["startHere"]][:2], ["CShip", "CShip::Fire"])
        self.assertIn("#/symbol/CShip", subject["intro"])
        self.assertEqual(subject["dataFiles"][0]["sections"][0]["id"], "section:[ship]")
        self.assertEqual(subject["trails"][0]["slug"], "firing")
        trail = bundle["trails"][0]
        self.assertEqual(len(trail["steps"]), 3)
        self.assertEqual(trail["steps"][0]["excerpt"]["startLine"], 4)
        self.assertEqual(trail["steps"][0]["excerpt"]["endLine"], 5)
        self.assertEqual(trail["steps"][2]["excerpt"]["file"], "src/Ship.cpp")
        tree = bundle["trees"][0]
        self.assertEqual(tree["nodeCount"], 3)
        ship = tree["root"]["children"][0]["children"][0]
        self.assertEqual(ship["name"], "CShip")
        self.assertEqual(ship["icon"], "physics")  # inherited from the annotated parent
        self.assertTrue(any("CShip" in w.message for w in warnings))  # no note for CShip
        self.assertEqual(bundle["symbolIcons"]["CSimple"], ["physics", "ships", ["ships"]])
        self.assertEqual(bundle["index"]["modules"], ["Common"])
        self.assertTrue(any("Server" in w.message for w in warnings))  # module without text

    def test_symbol_lists_every_subject(self):
        self.write("subjects/weapons.md", SUBJECT.replace("title: Ships", "title: Weapons"))
        bundle, errors, _ = self.build()
        self.assertEqual(errors, [], [e.format() for e in errors])
        self.assertEqual(bundle["symbolIcons"]["CSimple"], ["physics", "ships", ["ships", "weapons"]])
        self.assertEqual(bundle["symbolIcons"]["CShip"][2], ["ships", "weapons"])

    def test_unknown_symbol_names_file_and_line(self):
        self.write("subjects/ships.md", SUBJECT.replace("[[CSimple]]: the base.", "[[CGone]]: gone."))
        _, errors, _ = self.build()
        gone = [e for e in errors if "CGone" in e.message]
        self.assertEqual(len(gone), 1)
        self.assertEqual(gone[0].guide, "docs/atlas/subjects/ships.md")
        self.assertEqual(gone[0].line, 12)
        # The list is now one entry short of the five a subject needs.
        self.assertTrue(any("5 to 10" in e.message for e in errors))

    def test_excerpt_pattern_and_length(self):
        self.write("trails/firing.md", TRAIL.replace("from: Launch", "from: NoSuchLine"))
        _, errors, _ = self.build()
        self.assertTrue(any("NoSuchLine" in e.message for e in errors))
        import tools.explorer.generator.atlas as atlas_module

        saved = atlas_module.MAX_TRAIL_EXCERPT_LINES
        atlas_module.MAX_TRAIL_EXCERPT_LINES = 1
        try:
            self.write("trails/firing.md", TRAIL)
            _, errors, _ = self.build()
            self.assertTrue(any("at most 1" in e.message for e in errors))
        finally:
            atlas_module.MAX_TRAIL_EXCERPT_LINES = saved

    def test_step_needs_exactly_one_excerpt(self):
        self.write("trails/firing.md", TRAIL.replace(":::excerpt CShip::Fire\nfrom: Launch\n:::\n", ""))
        _, errors, _ = self.build()
        self.assertTrue(any("0 excerpts" in e.message for e in errors))

    def test_tree_note_outside_tree(self):
        self.write("trees/objects.md", TREE + "- [[CLoose]]: not derived.\n")
        _, errors, _ = self.build()
        self.assertTrue(any("not in the tree" in e.message for e in errors))

    def test_unknown_icon_section_module_and_subject(self):
        bad = (
            SUBJECT.replace("icon: ship", "icon: rocket")
            .replace("[Ship]", "[Nope]")
            .replace("- Common:", "- Nowhere:")
        )
        self.write("subjects/ships.md", bad)
        self.write("modules/Common.md", MODULE.replace("subjects: [ships]", "subjects: [ghosts]"))
        _, errors, _ = self.build()
        messages = " | ".join(e.message for e in errors)
        self.assertIn("unknown icon 'rocket'", messages)
        self.assertIn("[Nope]", messages)
        self.assertIn("unknown module 'Nowhere'", messages)
        self.assertIn("unknown subject 'ghosts'", messages)

    def test_write_shards(self):
        bundle, errors, _ = self.build()
        self.assertEqual(errors, [])
        out = self.root / "data"
        write_atlas_shards(out, bundle)
        for rel in (
            "atlas/index.json", "atlas/symbols.json", "atlas/subject/ships.json",
            "atlas/trail/firing.json", "atlas/tree/objects.json", "atlas/module/Common.json",
        ):
            self.assertTrue((out / rel).is_file(), rel)
        index = json.loads((out / "atlas/index.json").read_text(encoding="utf-8"))
        self.assertEqual(index["subjects"][0]["slug"], "ships")


if __name__ == "__main__":
    unittest.main()
