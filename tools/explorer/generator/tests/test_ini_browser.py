"""Unit tests of the INI browser: key tables of the reference, data files, readers and differences."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.ini_browser import (
    CATALOGUE,
    DIFFERENCES,
    Readers,
    build_catalogue,
    file_json,
    index_json,
    join_readers,
    load_json,
    update_search,
)
from tools.explorer.generator.ini_reference import expand_keys, load_reference, parse_page
from tools.explorer.generator.projects import FileRecord

REPO_ROOT = Path(__file__).resolve().parents[4]

PAGE = """# Ships

Text.

## 1. `[Ship]`

Read by `Ship::Read` ([Ship.cpp](../../src/Ship.cpp)).

| Key | Type | Default | Meaning |
|---|---|---|---|
| `nickname` | id | none | Name of the ship. |
| `mass`, `drag` | float | 1.0 | Values of the ship, see `[Engine]`. |
| `screen_1..3` | string | - | Picture. |
| `old` | int | 0 | Not used. |
| `spin` | float | 0 | Turns the ship. `spinn` is the same key. |

## 2. Other sections

| Section | Key | Type | Default | Meaning |
|---|---|---|---|---|
| `[Engine]` | `power` | int | 0 | Power \\| thrust. |
| | `sound` | id | none | Decomp only. Sound. |

`[Light]` (repeated):

| Key | Type | Default | Meaning |
|---|---|---|---|
| `color` | rgb | white | Colour. |

### Set in the original's files

| Section | Key | Example |
|---|---|---|
| `[Ship]` | `ghost` | 1 |

## Shared keys

| Key | Type | Default | Meaning |
|---|---|---|---|
| `hit_pts` | float | 1 | Hit points. |
"""

SOURCE = """void Ship::Read(INIReader& reader)
{
    // "color" is not read here
    if (reader.IsValue("mass")) {}
    static Name const NAMES[] = {{"drag", 1}, {"power", 2}};
    sprintf(name, "screen_%d", index);
    writer->WriteString("hit_pts", 1);
}
"""

CATALOGUE_SAMPLE = {
    "topics": [
        {
            "title": "Ships",
            "files": [
                {
                    "id": "ships",
                    "name": "ships.ini",
                    "path": "DATA\\ships.ini",
                    "title": "Ships",
                    "tables": ["ships.md#", {"heading": "ships.md#shared-keys", "sections": ["Ship", "Engine"]}],
                    "links": {"Ship/nickname": "ships/Engine"},
                }
            ],
        }
    ]
}


def key_item(name: str, *occurrences: tuple[str | None, str, int]) -> dict:
    return {
        "id": f"key:{name.lower()}",
        "kind": "key",
        "name": name,
        "sections": [section for section, _, _ in occurrences],
        "parsers": ["INIReader"],
        "occurrences": [
            {"section": section, "file": path, "line": line, "functionName": "Ship::Read", "functionId": "Ship::Read"}
            for section, path, line in occurrences
        ],
    }


def no_exceptions() -> dict:
    return {"not_described": [], "no_reader": []}


class ReferenceTest(unittest.TestCase):
    def rows(self) -> dict[str, tuple]:
        found = {}
        for heading in parse_page("ships.md", PAGE):
            for row in heading.rows:
                for key in row.keys:
                    found[key] = (heading, row)
        return found

    def test_sections_come_from_heading_column_or_paragraph(self):
        rows = self.rows()
        self.assertEqual(rows["mass"][1].sections, ["Ship"])
        self.assertEqual(rows["power"][1].sections, ["Engine"])
        self.assertEqual(rows["sound"][1].sections, ["Engine"])
        self.assertEqual(rows["color"][1].sections, ["Light"])
        self.assertEqual(rows["hit_pts"][1].sections, [])
        self.assertEqual(rows["mass"][0].ref, "ships.md#1-ship")

    def test_names_ranges_and_escaped_bars(self):
        self.assertEqual(expand_keys("`a`, `b` or `c`"), (["a", "b", "c"], []))
        self.assertEqual(expand_keys("`x_01..03`"), (["x_01", "x_02", "x_03"], []))
        self.assertEqual(expand_keys("`s1` ... `s4`"), (["s1", "s2", "s3", "s4"], []))
        self.assertEqual(expand_keys("`[Voice]` `nickname`"), (["nickname"], ["Voice"]))
        self.assertEqual(expand_keys("`archetype` (in `[Loot]`)"), (["archetype"], ["Loot"]))
        self.assertEqual(expand_keys("*any other key*"), ([], []))
        self.assertEqual(self.rows()["power"][1].meaning, "Power | thrust.")

    def test_marks(self):
        rows = self.rows()
        self.assertTrue(rows["old"][1].no_effect)
        self.assertTrue(rows["ghost"][1].no_effect)
        self.assertFalse(rows["mass"][1].no_effect)
        self.assertTrue(rows["sound"][1].decomp_only)

    def test_bracket_in_a_heading_names_another_section(self):
        headings = parse_page("p.md", "# P\n\n## `[Group]` (after `[Ship]`)\n\n## Sounds (`[Sound]`)\n")
        self.assertEqual([h.sections for h in headings], [[], ["Group"], ["Sound"]])


class JoinTest(unittest.TestCase):
    def join(self, items: list[dict], exceptions: dict | None = None, catalogue: dict = CATALOGUE_SAMPLE):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "src").mkdir()
            (root / "src" / "Ship.cpp").write_text(SOURCE, encoding="utf-8")
            files = {"src/Ship.cpp": FileRecord("src/Ship.cpp", "Common", "", 8, 0, False, False)}
            symbols = {
                "Ship::Read": {
                    "definition": {"file": "src/Ship.cpp", "line": 1},
                    "body": [1, 8],
                    "qualifiedName": "Ship::Read",
                }
            }
            headings = {h.ref: h for h in parse_page("ships.md", PAGE)}
            browser = build_catalogue(catalogue, headings)
            self.assertEqual(browser.errors, [])
            join_readers(browser, Readers(root, files, symbols, {"items": items}), exceptions or no_exceptions(), headings)
            return browser, headings, files

    def test_reader_from_the_index_and_from_a_name_table(self):
        browser, headings, _ = self.join([key_item("mass", ("Ship", "src/Ship.cpp", 4), ("Rock", "src/Rock.cpp", 9))])
        data = file_json(browser.files["ships"], browser, headings)
        row = next(r for g in data["groups"] for r in g["rows"] if r["keys"] == ["mass", "drag"])
        self.assertEqual([r[:3] for r in row["readers"]], [["src/Ship.cpp", 4, "Ship::Read"], ["src/Ship.cpp", 5, "Ship::Read"]])
        screens = next(r for g in data["groups"] for r in g["rows"] if r["keys"][0] == "screen_1")
        self.assertEqual(screens["readers"][0][1], 6)
        self.assertIn("[`[Engine]`](#/ini/ships?section=Engine)", row["meaning"])
        nickname = next(r for g in data["groups"] for r in g["rows"] if r["keys"] == ["nickname"])
        self.assertEqual(nickname["links"], [["ships", "Engine"]])

    def test_differences_in_both_directions(self):
        browser, _, _ = self.join([key_item("mass", ("Ship", "src/Ship.cpp", 4)), key_item("new", ("Ship", "src/Ship.cpp", 5))])
        self.assertEqual([p["key"] for p in browser.not_described], ["new"])
        # `old` and `ghost` have no effect, so the code need not read them. A comment and a writer are no readers.
        missing = [item["key"] for item in browser.no_reader]
        self.assertEqual(missing, ["nickname", "spin", "sound", "color", "hit_pts"])

    def test_explained_and_stale_differences(self):
        exceptions = {
            "not_described": [{"section": "Ship", "key": "new", "reason": "r"}],
            "no_reader": [{"file": "ships", "section": "Light", "key": "color", "reason": "r"},
                          {"file": "ships", "section": "Light", "key": "gone", "reason": "r"}],
        }
        browser, _, _ = self.join([key_item("new", ("Ship", "src/Ship.cpp", 5))], exceptions)
        self.assertEqual(browser.not_described, [])
        self.assertNotIn("color", [item["key"] for item in browser.no_reader])
        self.assertEqual(browser.explained, 2)
        self.assertEqual(browser.stale, ["ships [Light] gone"])

    def test_second_name_in_the_text(self):
        browser, headings, _ = self.join([key_item("spinn", ("Ship", "src/Ship.cpp", 5))])
        self.assertEqual(browser.not_described, [])
        data = file_json(browser.files["ships"], browser, headings)
        self.assertEqual([r["also"] for g in data["groups"] for r in g["rows"] if "also" in r], [["spinn"]])

    def test_index_and_shared_table(self):
        browser, _, _ = self.join([])
        entry = index_json(browser)["topics"][0]["files"][0]
        sections = {name: groups for name, groups, *_ in entry["sections"]}
        shared = entry["groups"].index(["hit_pts"])
        self.assertIn(shared, sections["Ship"])
        self.assertIn(shared, sections["Engine"])
        self.assertNotIn(shared, sections["Light"])

    def test_search_items(self):
        browser, _, files = self.join([key_item("mass", ("Ship", "src/Ship.cpp", 4))])
        items = [{"id": "ini:key:mass", "kind": "ini_key", "name": "mass", "module": "Common", "sub": "x", "target": "key:mass"}]
        update_search(items, browser, files)
        self.assertEqual(items[0]["sub"], "ships.ini [Ship]")
        hit_pts = next(i for i in items if i["name"] == "hit_pts")
        self.assertEqual((items[0]["iniPage"], hit_pts["iniPage"]), ("ships/Ship", 1))
        self.assertEqual((hit_pts["target"], hit_pts["sub"]), ("key:hit_pts", "ships.ini [Ship], ships.ini [Engine]"))

    def test_errors_of_the_catalogue(self):
        headings = {h.ref: h for h in parse_page("ships.md", PAGE)}
        info = {**CATALOGUE_SAMPLE["topics"][0]["files"][0], "tables": ["ships.md#1-ship", "ships.md#gone"],
                "links": {"Ship/colour": "ships/Ship"}}
        errors = "\n".join(build_catalogue({"topics": [{"title": "T", "files": [info]}]}, headings).errors)
        self.assertIn("no heading ships.md#gone", errors)
        self.assertIn("docs/ini/ships.md#shared-keys has keys and belongs to no file", errors)
        self.assertIn("link Ship/colour", errors)


class RepositoryTest(unittest.TestCase):
    def test_every_key_table_belongs_to_a_file(self):
        browser = build_catalogue(load_json(CATALOGUE), load_reference(REPO_ROOT))
        self.assertEqual(browser.errors, [])

    def test_every_difference_has_a_reason(self):
        differences = load_json(DIFFERENCES)
        for entry in (*differences["not_described"], *differences["no_reader"]):
            self.assertTrue(entry["reason"], entry)


if __name__ == "__main__":
    unittest.main()
