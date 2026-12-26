"""Unit tests for the Freelancer Code Explorer generator, anchor resolver, retail lookup, and INI extractor."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.external_calls import add_external_spans
from tools.explorer.generator.guides import (
    AnchorResolver,
    build_and_validate_guides,
    parse_and_validate_guide,
)
from tools.explorer.generator.ini_extract import _inline_section_names, build_ini_index, extract_ini_keys_from_text
from tools.explorer.generator.model_builder import (
    _sanitize_type_spelling,
    assemble_model,
    compact_search_items,
    extract_file_header_doc,
    extract_symbol_doc_comment,
    symbol_bucket,
    type_note,
    write_model_shards,
)
from tools.explorer.generator.projects import FileRecord, ModuleSpec, TranslationUnitSpec
from tools.explorer.generator.retail_extract import extract_retail_address_above, resolve_retail_query


def _sample_symbols():
    return {
        "CShip": {
            "id": "CShip",
            "name": "CShip",
            "qualifiedName": "CShip",
            "kind": "class",
            "module": "Common",
            "declaration": {"file": "src/include/Common/Ship.h", "line": 58, "col": 7},
            "definition": {"file": "src/include/Common/Ship.h", "line": 58, "col": 7},
            "body": [58, 120],
            "displayName": "",
        },
        "CShip::SetTarget": {
            "id": "CShip::SetTarget",
            "name": "SetTarget",
            "qualifiedName": "CShip::SetTarget",
            "kind": "method",
            "module": "Common",
            "declaration": {"file": "src/include/Common/Ship.h", "line": 90, "col": 10},
            "definition": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 10, "col": 14},
            "body": [10, 16],
            "displayName": "SetTarget(unsigned int)",
        },
        "Server::DllMain": {
            "id": "Server::DllMain",
            "name": "DllMain",
            "qualifiedName": "DllMain",
            "kind": "function",
            "module": "Server",
            "declaration": {"file": "src/Game/Server/DllMain.cpp", "line": 5, "col": 1},
            "definition": {"file": "src/Game/Server/DllMain.cpp", "line": 5, "col": 1},
            "body": [5, 12],
            "displayName": "DllMain(void*, unsigned long, void*)",
        },
        "Common::DllMain": {
            "id": "Common::DllMain",
            "name": "DllMain",
            "qualifiedName": "DllMain",
            "kind": "function",
            "module": "Common",
            "declaration": {"file": "src/Game/Common/Core/DllMain.cpp", "line": 5, "col": 1},
            "definition": {"file": "src/Game/Common/Core/DllMain.cpp", "line": 5, "col": 1},
            "body": [5, 12],
            "displayName": "DllMain(void*, unsigned long, void*)",
        },
    }


def _symbol_shard(out_dir: Path, symbol_id: str) -> dict:
    """The written symbol shard that holds symbol_id."""
    return json.loads((out_dir / "symbols" / f"{symbol_bucket(symbol_id)}.json").read_text(encoding="utf-8"))


def _method_decl(key: str, where: str, definition: bool, parent_loc: str) -> dict:
    return {
        "key": key,
        "name": key.rsplit("@", 1)[-1].split("#")[0],
        "kind": "method",
        "where": where,
        "definition": definition,
        "parent": "IServerImpl",
        "parentKind": "class",
        "parentUsr": "c:@S@IServerImpl",
        "parentLoc": parent_loc,
        "displayName": "FireWeapon(unsigned int)",
    }


def _sample_files():
    return {
        "src/include/Common/Ship.h": object(),
        "src/Game/Common/Objects/Ship.cpp": object(),
    }


class DocumentationRefreshTests(unittest.TestCase):
    def test_newer_guide_and_media(self):
        import os
        from tools.explorer.generator.cli import _docs_changed

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            docs = root / "docs/architecture"
            docs.mkdir(parents=True)
            guide = docs / "test.md"
            image = docs / "capture.png"
            guide.touch()
            image.touch()
            self.assertTrue(_docs_changed(root, root))
            overview = root / "overview.json"
            overview.touch()
            stamp = overview.stat().st_mtime + 10
            os.utime(overview, (stamp, stamp))
            self.assertFalse(_docs_changed(root, root))
            for path in (guide, image, docs):
                os.utime(path, (stamp + 1, stamp + 1))
                self.assertTrue(_docs_changed(root, root))
                os.utime(path, (stamp - 1, stamp - 1))


class TestAnchorResolver(unittest.TestCase):
    def setUp(self):
        self.resolver = AnchorResolver(_sample_symbols(), _sample_files())

    def test_exact_symbol(self):
        kind, target, err = self.resolver.resolve("CShip::SetTarget")
        self.assertIsNone(err)
        self.assertEqual(kind, "symbol")
        self.assertEqual(target, "CShip::SetTarget")

    def test_file_path(self):
        kind, target, err = self.resolver.resolve("src/Game/Common/Objects/Ship.cpp")
        self.assertIsNone(err)
        self.assertEqual(kind, "file")
        self.assertEqual(target, "src/Game/Common/Objects/Ship.cpp")

    def test_ambiguous_across_modules_rejected(self):
        kind, target, err = self.resolver.resolve("DllMain")
        self.assertIsNone(target)
        self.assertIn("ambiguous", err or "")

    def test_module_qualified_disambiguates(self):
        kind, target, err = self.resolver.resolve("Server::DllMain")
        self.assertIsNone(err)
        self.assertEqual(kind, "symbol")
        self.assertEqual(target, "Server::DllMain")

    def test_unresolved_anchor(self):
        kind, target, err = self.resolver.resolve("NonExistent::Method")
        self.assertIsNone(target)
        self.assertIn("unresolved", err or "")


class TestGuideValidation(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        ship_cpp = self.root / "src/Game/Common/Objects/Ship.cpp"
        ship_cpp.parent.mkdir(parents=True, exist_ok=True)
        ship_cpp.write_text(
            "\n".join(
                [
                    "// header",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "",
                    "// Retail: 0x06295c40",
                    "void CShip::SetTarget(unsigned int id)",
                    "{",
                    "    m_TargetID = id;",
                    "    NotifyTargetChanged();",
                    "    // done",
                    "    return;",
                    "}",
                ]
            ),
            encoding="utf-8",
        )
        self.resolver = AnchorResolver(_sample_symbols(), _sample_files())

    def tearDown(self):
        self.tmp.cleanup()

    def test_valid_guide_resolves_excerpts_inline_and_mermaid(self):
        guide_p = self.root / "docs/architecture/test-ok.md"
        guide_p.parent.mkdir(parents=True, exist_ok=True)
        guide_p.write_text(
            """---
title: Test Guide
summary: Summary text
tags: [Ships, Equipment]
audience:
  - contributors
symbols:
  - CShip
  - CShip::SetTarget
pipeline_test: true
---

See [[CShip]] and [[CShip::SetTarget|SetTarget]] in [[src/Game/Common/Objects/Ship.cpp]].

```mermaid
flowchart LR
  A["CShip"] --> B["SetTarget"]
  %% anchor A -> CShip
  %% anchor B -> CShip::SetTarget
```

:::excerpt CShip::SetTarget
from: m_TargetID
to: NotifyTargetChanged
caption: Target update
:::
""",
            encoding="utf-8",
        )
        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertEqual(errors, [])
        self.assertIsNotNone(guide)
        assert guide is not None
        self.assertTrue(guide["pipelineTest"])
        excerpts = [b for b in guide["blocks"] if b["type"] == "excerpt"]
        self.assertEqual(len(excerpts), 1)
        self.assertEqual(excerpts[0]["startLine"], 12)
        self.assertEqual(excerpts[0]["endLine"], 13)
        self.assertIn("m_TargetID = id;", excerpts[0]["code"])
        mermaids = [b for b in guide["blocks"] if b["type"] == "mermaid"]
        self.assertEqual(len(mermaids), 1)
        self.assertIn("A", mermaids[0]["anchors"])
        self.assertNotIn("%% anchor", mermaids[0]["code"])
        self.assertIn("src/Game/Common/Objects/Ship.cpp", guide["linkedFiles"])
        self.assertIn(excerpts[0]["file"], guide["linkedFiles"])

    def test_excerpt_of_a_data_file_outside_the_projects(self):
        guide_p = self.root / "docs/architecture/test-data.md"
        guide_p.parent.mkdir(parents=True, exist_ok=True)
        data_p = self.root / "tools/example/equip.ini"
        data_p.parent.mkdir(parents=True, exist_ok=True)
        data_p.write_text("; comment\n\n[Gun]\nnickname = mod_gun\nids_name = 1\n\n[Munition]\n", encoding="utf-8")
        front = "---\ntitle: T\nsummary: S\ntags: [Ships]\naudience: [modders]\nsymbols: [CShip]\n---\n\n"
        block = ":::excerpt {}\nfrom: ^\\[Gun\\]\nto: ^ids_name\n:::\n"
        guide_p.write_text(front + block.format("tools/example/equip.ini"), encoding="utf-8")
        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertEqual(errors, [])
        assert guide is not None
        excerpt = guide["blocks"][0]
        self.assertEqual((excerpt["startLine"], excerpt["endLine"]), (3, 5))
        self.assertTrue(excerpt["noPage"])
        self.assertEqual(guide["linkedFiles"], [])
        for wrong in ("tools/example/missing.ini", "../outside.ini"):
            with self.subTest(anchor=wrong):
                guide_p.write_text(front + block.format(wrong), encoding="utf-8")
                self.assertEqual(len(parse_and_validate_guide(self.root, guide_p, self.resolver)[1]), 1)

    def test_bug_note_names_a_listed_bug(self):
        guide_p = self.root / "docs/architecture/test-bug.md"
        guide_p.parent.mkdir(parents=True, exist_ok=True)
        (self.root / "docs/retail_bugs_fixed.md").write_text(
            '| <span id="ga-001">GA-001</span> | a | b | c |\n| <span id="ga-002">GA-002</span> | a | b | c |\n',
            encoding="utf-8",
        )
        front = "---\ntitle: T\nsummary: S\ntags: [Ships]\naudience:\n  - contributors\nsymbols:\n  - CShip\n---\n\n"
        label = "> **Original bug, fixed in the decomp:** "
        link = "[{}](../retail_bugs_fixed.md#{})".format
        cases = {
            label + link("GA-001", "ga-001"): 0,
            label.replace("bug,", "bugs,") + link("GA-001", "ga-001") + ", " + link("GA-002", "ga-002"): 0,
            label + link("GA-001", "ga-001") + ", " + link("GA-002", "ga-002"): 1,
            label + "[GA-001](#/doc/docs/retail_bugs_fixed.md?section=ga-001)": 0,
            label + link("GA-001", "ga-002"): 1,
            label + link("GA-003", "ga-003"): 1,
            label.replace("bug,", "bugs,") + "[crash offsets](../crash_offsets.md)": 0,
            "> **Original bug** GA-001": 1,
        }
        for head, count in cases.items():
            with self.subTest(head=head):
                guide_p.write_text(f"{front}{head}\n>\n> The [[CShip]] stops.\n", encoding="utf-8")
                _, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
                self.assertEqual(len(errors), count, [str(e) for e in errors])

    def test_guide_tags_must_be_a_nonempty_list_of_distinct_topics(self):
        path = self.root / "docs/architecture/tags.md"
        path.parent.mkdir(parents=True, exist_ok=True)
        for tags in ("", "tags: []", "tags: Ships", "tags: [Ships, ships]", "tags: [Ships, '']"):
            with self.subTest(tags=tags):
                path.write_text(f"""---
title: Test
summary: Test
{tags}
audience: [contributors]
symbols: [CShip]
---
Test.
""", encoding="utf-8")
                guide, errors = parse_and_validate_guide(self.root, path, self.resolver)
                self.assertIsNone(guide)
                self.assertTrue(any("tag" in e.format() for e in errors))

    def test_mission_branch_uses_ini_values_and_checks_trigger_links(self):
        guide_p = self.root / "docs/architecture/mission.md"
        guide_p.parent.mkdir(parents=True, exist_ok=True)
        source = """---
title: Trigger branch
summary: Compare two states
tags: [Ships, Equipment]
audience: [modders]
symbols: [CShip]
---
Before
```mission-branch
[Trigger]
nickname = near
Cnd_DistShip = inside, Player, Ring, 1500
Act_SetNNObj = stop
Act_ActTrig = early
Act_ActTrig = late

[Trigger]
nickname = early
Cnd_WatchTrigger = line, ON
Act_DeactTrig = late
; outcome = Skip the next line.

[Trigger]
nickname = late
Cnd_WatchTrigger = line, OFF
Act_DeactTrig = early
; outcome = Continue.
```
After
"""
        guide_p.write_text(source, encoding="utf-8")
        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertEqual(errors, [])
        before, graph, after = guide["blocks"]
        self.assertEqual((before["content"], after["content"]), ("Before", "After"))
        self.assertEqual(graph["type"], "mission-branch")
        self.assertEqual((graph["radius"], graph["watched"], graph["objective"]), (1500, "line", "stop"))
        self.assertEqual(graph["branches"][0], {"name": "early", "state": "ON", "caption": "Skip the next line."})
        for key in ("line, OFF", "Act_ActTrig = early", "Act_DeactTrig = late", "1500", "```\nAfter"):
            with self.subTest(key=key):
                guide_p.write_text(source.replace(key, "invalid"), encoding="utf-8")
                guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
                self.assertIsNone(guide)
                self.assertIn("mission-branch", str(errors[0]))

    def test_broken_excerpt_inline_and_mermaid_fail_with_diagnostics(self):
        guide_p = self.root / "docs/architecture/test-bad.md"
        guide_p.parent.mkdir(parents=True, exist_ok=True)
        guide_p.write_text(
            """---
title: Broken Guide
summary: Summary
tags: [Ships, Equipment]
audience: [contributors]
symbols: [MissingClass]
---

Broken inline [[DoesNotExist]].

```mermaid
flowchart LR
  X["Bad"]
  %% anchor X -> GhostSymbol
```

:::excerpt CShip::SetTarget
from: PatternThatDoesNotExist
:::
""",
            encoding="utf-8",
        )
        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertIsNone(guide)
        formatted = "\n".join(e.format() for e in errors)
        self.assertIn("MissingClass", formatted)
        self.assertIn("DoesNotExist", formatted)
        self.assertIn("GhostSymbol", formatted)
        self.assertIn("PatternThatDoesNotExist", formatted)

    def test_valid_media_blocks_image_video_and_inline_prose_images(self):
        arch_dir = self.root / "docs/architecture"
        media_dir = arch_dir / "media"
        media_dir.mkdir(parents=True, exist_ok=True)
        (media_dir / "ship_hp.png").write_bytes(b"\x89PNG\r\n\x1a\nPNG")
        (media_dir / "cruise_loop.webm").write_bytes(b"\x1a\x45\xdf\xa3WEBM")

        recipe_p = self.root / "tools/captures/ship_hp.py"
        recipe_p.parent.mkdir(parents=True, exist_ok=True)
        recipe_p.write_text("# capture script\n", encoding="utf-8")

        guide_p = arch_dir / "media-ok.md"
        guide_p.write_text(
            """---
title: Media Guide
summary: Exercises image, video, and inline prose media handling.
tags: [Ships, Equipment]
audience: [contributors, modders]
symbols: [CShip]
---

Inline figure: ![Hardpoint layout](media/ship_hp.png) and literal `![ignored](missing.png)`.

:::media media/ship_hp.png
caption: Mounted hardpoints on CShip
alt: CShip hardpoint diagram
recipe: tools/captures/ship_hp.py
symbols: [CShip, CShip::SetTarget]
:::

:::media media/cruise_loop.webm
caption: Cruise loop sequence
symbols:
  - CShip::SetTarget
:::
""",
            encoding="utf-8",
        )

        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertEqual(errors, [])
        self.assertIsNotNone(guide)
        assert guide is not None

        self.assertEqual(guide["mediaFiles"], ["media/cruise_loop.webm", "media/ship_hp.png"])
        self.assertEqual(guide["linkedSymbols"], ["CShip", "CShip::SetTarget"])

        md_blocks = [b for b in guide["blocks"] if b["type"] == "markdown"]
        self.assertEqual(len(md_blocks), 1)
        self.assertIn("![Hardpoint layout](./data/guides/media/ship_hp.png)", md_blocks[0]["content"])
        self.assertIn("`![ignored](missing.png)`", md_blocks[0]["content"])

        media_blocks = [b for b in guide["blocks"] if b["type"] == "media"]
        self.assertEqual(len(media_blocks), 2)

        img_blk = media_blocks[0]
        self.assertEqual(img_blk["mediaKind"], "image")
        self.assertEqual(img_blk["src"], "media/ship_hp.png")
        self.assertEqual(img_blk["alt"], "CShip hardpoint diagram")
        self.assertEqual(img_blk["caption"], "Mounted hardpoints on CShip")
        self.assertEqual(img_blk["recipe"], "tools/captures/ship_hp.py")
        self.assertEqual([s["symbolId"] for s in img_blk["symbols"]], ["CShip", "CShip::SetTarget"])

        vid_blk = media_blocks[1]
        self.assertEqual(vid_blk["mediaKind"], "video")
        self.assertEqual(vid_blk["src"], "media/cruise_loop.webm")
        self.assertEqual(vid_blk["alt"], "Cruise loop sequence")
        self.assertEqual(vid_blk["caption"], "Cruise loop sequence")
        self.assertNotIn("recipe", vid_blk)
        self.assertEqual([s["symbolId"] for s in vid_blk["symbols"]], ["CShip::SetTarget"])

    def test_media_validation_failures_with_diagnostics(self):
        arch_dir = self.root / "docs/architecture"
        media_dir = arch_dir / "media"
        media_dir.mkdir(parents=True, exist_ok=True)
        (media_dir / "valid.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        (media_dir / "clip.avi").write_bytes(b"RIFFAVI ")
        (self.root / "docs/outside.png").write_bytes(b"\x89PNG\r\n\x1a\n")

        guide_p = arch_dir / "media-bad.md"
        guide_p.write_text(
            """---
title: Broken Media Guide
summary: Exercises media validation diagnostics.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
---

Inline external image: ![Remote](https://example.com/inline_remote.png)

:::media media/missing.png
caption: Missing file on disk
:::

:::media ../outside.png
caption: Escapes docs/architecture
:::

:::media media/clip.avi
caption: Unsupported format
:::

:::media https://example.com/remote.png
caption: External URL
:::

:::media media/valid.png
recipe: tools/captures/missing_recipe.py
symbols: [NoSuchMediaSymbol]
:::
""",
            encoding="utf-8",
        )

        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertIsNone(guide)
        formatted = "\n".join(e.format() for e in errors)
        self.assertIn("media/missing.png", formatted)
        self.assertIn("not found on disk", formatted)
        self.assertIn("escapes docs/architecture/", formatted)
        self.assertIn("unsupported media extension '.avi'", formatted)
        self.assertIn("https://example.com/remote.png", formatted)
        self.assertIn("https://example.com/inline_remote.png", formatted)
        self.assertIn("tools/captures/missing_recipe.py", formatted)
        self.assertIn("NoSuchMediaSymbol", formatted)

    def test_guide_cover_frontmatter_validation(self):
        arch_dir = self.root / "docs/architecture"
        media_dir = arch_dir / "media/cover-test"
        media_dir.mkdir(parents=True, exist_ok=True)
        for name in ("cover.svg", "schematic.svg"):
            (media_dir / name).write_text("<svg xmlns='http://www.w3.org/2000/svg'/>", encoding="utf-8")
        (media_dir / "clip.mp4").write_bytes(b"\x00\x00\x00\x18ftypmp42")

        ok_guide = arch_dir / "cover-ok.md"
        ok_guide.write_text(
            """---
title: Cover OK
summary: Exercises valid cover front matter.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
cover: media/cover-test/cover.svg
schematic: media/cover-test/schematic.svg
---

Body referencing [[CShip]].
""",
            encoding="utf-8",
        )
        guide, errors = parse_and_validate_guide(self.root, ok_guide, self.resolver)
        self.assertEqual(errors, [])
        assert guide is not None
        self.assertEqual(guide["cover"], "media/cover-test/cover.svg")
        self.assertEqual(guide["schematic"], "media/cover-test/schematic.svg")
        self.assertIn("media/cover-test/cover.svg", guide["mediaFiles"])
        self.assertIn("media/cover-test/schematic.svg", guide["mediaFiles"])

        for bad_cover, expected in (
            ("media/cover-test/missing.svg", "not found on disk"),
            ("media/cover-test/clip.mp4", "must be an image, not video"),
        ):
            with self.subTest(bad_cover=bad_cover):
                bad_guide = arch_dir / "cover-bad.md"
                bad_guide.write_text(
                    f"""---
title: Cover Bad
summary: Exercises invalid cover front matter.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
cover: {bad_cover}
---

Body referencing [[CShip]].
""",
                    encoding="utf-8",
                )
                guide, errors = parse_and_validate_guide(self.root, bad_guide, self.resolver)
                self.assertIsNone(guide)
                formatted = "\n".join(e.format() for e in errors)
                self.assertIn(expected, formatted)

    def _create_synthetic_frame_bundle(self, bundle_dir: Path, *, with_video: bool = True) -> Path:
        (bundle_dir / "stages").mkdir(parents=True, exist_ok=True)
        (bundle_dir / "thumbs").mkdir(parents=True, exist_ok=True)
        (bundle_dir / "masks").mkdir(parents=True, exist_ok=True)

        (bundle_dir / "final.png").write_bytes(b"\x89PNG\r\n\x1a\nFINAL")
        (bundle_dir / "stages/s01.png").write_bytes(b"\x89PNG\r\n\x1a\nSTAGE1")
        (bundle_dir / "stages/s02.png").write_bytes(b"\x89PNG\r\n\x1a\nSTAGE2")
        (bundle_dir / "thumbs/d0001.jpg").write_bytes(b"\xff\xd8\xff\xe0THUMB1")
        (bundle_dir / "thumbs/d0002.jpg").write_bytes(b"\xff\xd8\xff\xe0THUMB2")
        (bundle_dir / "masks/d0001.png").write_bytes(b"\x89PNG\r\n\x1a\nMASK1")
        (bundle_dir / "masks/d0002.png").write_bytes(b"\x89PNG\r\n\x1a\nMASK2")
        if with_video:
            (bundle_dir / "assembly.mp4").write_bytes(b"\x00\x00\x00\x18ftypmp42")

        payload = {
            "schemaVersion": 1,
            "kind": "fl-frame-capture",
            "capture": {
                "scenario": "tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini",
                "frameIndex": 412,
                "width": 1600,
                "height": 900,
                "thumbWidth": 480,
                "thumbHeight": 270,
                "pixelFormat": "X8R8G8B8",
                "final": "final.png",
                "assemblyVideo": "assembly.mp4" if with_video else None,
                "drawCount": 2,
                "stageCount": 2,
            },
            "stages": [
                {
                    "id": "s01",
                    "index": 0,
                    "label": "Background",
                    "kind": "background",
                    "reason": "first draw",
                    "firstDraw": 1,
                    "lastDraw": 1,
                    "image": "stages/s01.png",
                    "dominantCallers": ["CShip::SetTarget"],
                },
                {
                    "id": "s02",
                    "index": 1,
                    "label": "Opaque scene",
                    "kind": "scene_opaque",
                    "reason": "z-state change",
                    "firstDraw": 2,
                    "lastDraw": 2,
                    "image": "stages/s02.png",
                    "dominantCallers": ["UnresolvedCaller::Draw"],
                },
            ],
            "draws": [
                {
                    "n": 1,
                    "stage": "s01",
                    "api": "DrawIndexedPrimitive",
                    "prim": "TRIANGLELIST",
                    "primCount": 128,
                    "vertexCount": 96,
                    "indexCount": 384,
                    "fvf": "0x00000152",
                    "state": {"ZENABLE": 1, "FILLMODE": "SOLID"},
                    "stateDelta": {"ZENABLE": 1},
                    "textures": [],
                    "transforms": {"world": 0, "view": 0, "projection": 0},
                    "viewport": [0, 0, 1600, 900, 0.0, 1.0],
                    "stack": [
                        {
                            "module": "Common.dll",
                            "function": "CShip::SetTarget",
                            "file": "src/Game/Common/Objects/Ship.cpp",
                            "line": 12,
                            "symbolId": None,
                        },
                        {
                            "module": "Server.dll",
                            "function": "DllMain",
                            "file": "src/Game/Server/DllMain.cpp",
                            "line": 8,
                            "symbolId": None,
                        },
                    ],
                    "thumb": "thumbs/d0001.jpg",
                    "mask": "masks/d0001.png",
                    "changedPixels": 18342,
                    "bbox": [0.1, 0.2, 0.5, 0.8],
                },
                {
                    "n": 2,
                    "stage": "s02",
                    "api": "DrawPrimitive",
                    "prim": "TRIANGLELIST",
                    "primCount": 4,
                    "vertexCount": 12,
                    "indexCount": None,
                    "fvf": "0x00000102",
                    "state": {"ZENABLE": 1, "FILLMODE": "SOLID"},
                    "stateDelta": {},
                    "textures": [],
                    "transforms": {"world": None, "view": 0, "projection": 0},
                    "viewport": [0, 0, 1600, 900, 0.0, 1.0],
                    "stack": [
                        {
                            "module": "Common.dll",
                            "function": "RenamedInternalLambda",
                            "file": "src/Game/Common/Objects/Ship.cpp",
                            "line": 13,
                            "symbolId": None,
                        },
                        {
                            "module": "d3d9.dll",
                            "function": "Direct3DCreate9",
                            "file": None,
                            "line": None,
                            "symbolId": None,
                        },
                    ],
                    "thumb": "thumbs/d0002.jpg",
                    "mask": "masks/d0002.png",
                    "changedPixels": 0,
                    "bbox": None,
                },
            ],
            "events": [{"afterDraw": 0, "type": "clear", "flags": "TARGET|ZBUFFER", "color": "#000000", "z": 1.0}],
            "matrices": [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]],
        }
        frame_p = bundle_dir / "frame.json"
        frame_p.write_text(json.dumps(payload, indent=2), encoding="utf-8")
        return frame_p

    def test_valid_frame_directive_and_stack_resolution(self):
        arch_dir = self.root / "docs/architecture"
        bundle_dir = arch_dir / "media/frame-guide/li01-space"
        frame_p = self._create_synthetic_frame_bundle(bundle_dir, with_video=True)
        raw_before = frame_p.read_text(encoding="utf-8")

        recipe_p = self.root / "tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini"
        recipe_p.parent.mkdir(parents=True, exist_ok=True)
        recipe_p.write_text("[scenario]\n", encoding="utf-8")

        guide_p = arch_dir / "frame-ok.md"
        guide_p.write_text(
            """---
title: Frame Anatomy
summary: Exercises frame capture parsing and stack enrichment.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
---

:::frame media/frame-guide/li01-space/frame.json
caption: One frame of space rendering
recipe: tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini
stage: s02  # optional initial stage
:::
""",
            encoding="utf-8",
        )

        frame_bundles: dict[str, dict] = {}
        guide, errors = parse_and_validate_guide(
            self.root, guide_p, self.resolver, frame_bundles=frame_bundles
        )
        self.assertEqual(errors, [])
        self.assertIsNotNone(guide)
        assert guide is not None

        # Original frame.json on disk must remain unmodified
        self.assertEqual(frame_p.read_text(encoding="utf-8"), raw_before)

        frame_blocks = [b for b in guide["blocks"] if b["type"] == "frame"]
        self.assertEqual(len(frame_blocks), 1)
        blk = frame_blocks[0]
        self.assertEqual(
            blk,
            {
                "type": "frame",
                "src": "media/frame-guide/li01-space/frame.json",
                "caption": "One frame of space rendering",
                "recipe": "tools/harnesses/fl_probe/scenarios/space_frame_dissect.ini",
                "initialStage": "s02",
                "summary": {
                    "drawCount": 2,
                    "stageCount": 2,
                    "width": 1600,
                    "height": 900,
                },
            },
        )
        # Ensure full capture is not inlined on the guide block
        self.assertNotIn("draws", blk)
        self.assertNotIn("stages", blk)

        # Stack enrichment: exact name + ambiguous file:line + unmatched name file:line + unresolved external
        enriched = frame_bundles["media/frame-guide/li01-space/frame.json"]["data"]
        d1_stack = enriched["draws"][0]["stack"]
        d2_stack = enriched["draws"][1]["stack"]
        self.assertEqual(d1_stack[0]["symbolId"], "CShip::SetTarget")
        self.assertEqual(d1_stack[1]["symbolId"], "Server::DllMain")
        self.assertEqual(d2_stack[0]["symbolId"], "CShip::SetTarget")
        self.assertIsNone(d2_stack[1]["symbolId"])

        self.assertEqual(sorted(guide["linkedSymbols"]), ["CShip", "CShip::SetTarget", "Server::DllMain"])
        self.assertNotIn("media/frame-guide/li01-space/frame.json", guide["mediaFiles"])
        self.assertIn("media/frame-guide/li01-space/final.png", guide["mediaFiles"])
        self.assertIn("media/frame-guide/li01-space/assembly.mp4", guide["mediaFiles"])
        self.assertIn("media/frame-guide/li01-space/thumbs/d0001.jpg", guide["mediaFiles"])
        self.assertIn("media/frame-guide/li01-space/masks/d0002.png", guide["mediaFiles"])

    def test_frame_anonymous_namespace_callers_resolve(self):
        symbols = _sample_symbols()
        symbols["ScreenQuadBatchNode::Flush"] = {
            "id": "ScreenQuadBatchNode::Flush",
            "name": "Flush",
            "qualifiedName": "ScreenQuadBatchNode::Flush",
            "kind": "method",
            "module": "Common",
            "declaration": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 20, "col": 10},
            "definition": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 20, "col": 10},
            "body": [20, 24],
            "displayName": "Flush()",
        }
        symbols["FlushContainer"] = {
            "id": "FlushContainer",
            "name": "FlushContainer",
            "qualifiedName": "FlushContainer",
            "kind": "function",
            "module": "Common",
            "declaration": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 30, "col": 6},
            "definition": {"file": "src/Game/Common/Objects/Ship.cpp", "line": 30, "col": 6},
            "body": [30, 34],
            "displayName": "FlushContainer()",
        }
        resolver = AnchorResolver(symbols, _sample_files())

        arch_dir = self.root / "docs/architecture"
        bundle_dir = arch_dir / "media/frame-guide/anon"
        frame_p = self._create_synthetic_frame_bundle(bundle_dir, with_video=False)
        payload = json.loads(frame_p.read_text(encoding="utf-8"))
        payload["stages"][1]["dominantCallers"] = [
            "`anonymous namespace'::ScreenQuadBatchNode::Flush",
            "(anonymous namespace)::FlushContainer",
        ]
        # No file/line: the name alone must resolve once the qualifier is stripped.
        payload["draws"][1]["stack"][0] = {
            "module": "Common.dll",
            "function": "`anonymous namespace'::FlushContainer",
            "file": None,
            "line": None,
            "symbolId": None,
        }
        frame_p.write_text(json.dumps(payload, indent=2), encoding="utf-8")

        guide_p = arch_dir / "frame-anon.md"
        guide_p.write_text(
            """---
title: Anonymous namespace callers
summary: Exercises anonymous-namespace stripping in frame caller resolution.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
---

:::frame media/frame-guide/anon/frame.json
:::
""",
            encoding="utf-8",
        )

        frame_bundles: dict[str, dict] = {}
        guide, errors = parse_and_validate_guide(self.root, guide_p, resolver, frame_bundles=frame_bundles)
        self.assertEqual(errors, [])
        assert guide is not None
        self.assertIn("ScreenQuadBatchNode::Flush", guide["linkedSymbols"])
        self.assertIn("FlushContainer", guide["linkedSymbols"])
        enriched = frame_bundles["media/frame-guide/anon/frame.json"]["data"]
        self.assertEqual(enriched["draws"][1]["stack"][0]["symbolId"], "FlushContainer")

    def test_frame_validation_failures_with_diagnostics(self):
        arch_dir = self.root / "docs/architecture"

        # 1. Missing asset (thumbs/d0002.jpg deleted)
        b_missing = arch_dir / "media/bad-missing"
        self._create_synthetic_frame_bundle(b_missing, with_video=False)
        (b_missing / "thumbs/d0002.jpg").unlink()

        # 2. Absolute / drive-letter / POSIX host paths inside frame.json
        b_host = arch_dir / "media/bad-host"
        hp_json = self._create_synthetic_frame_bundle(b_host, with_video=False)
        hp_data = json.loads(hp_json.read_text(encoding="utf-8"))
        hp_data["draws"][0]["stack"][0]["file"] = r"C:\dev\fl\Ship.cpp"
        hp_data["capture"]["scenario"] = "/Users/dev/fl/space.ini"
        hp_data["stages"][0]["label"] = "F:/temp/bad_label"
        hp_json.write_text(json.dumps(hp_data), encoding="utf-8")

        # 3. Bad schemaVersion + count mismatch + unknown initial stage + missing recipe
        b_schema = arch_dir / "media/bad-schema"
        bs_json = self._create_synthetic_frame_bundle(b_schema, with_video=False)
        bs_data = json.loads(bs_json.read_text(encoding="utf-8"))
        bs_data["schemaVersion"] = 2
        bs_data["capture"]["drawCount"] = 99
        bs_json.write_text(json.dumps(bs_data), encoding="utf-8")

        guide_p = arch_dir / "frame-bad.md"
        guide_p.write_text(
            """---
title: Broken Frame Guide
summary: Exercises frame validation diagnostics.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CShip]
---

:::frame media/bad-missing/frame.json
caption: Missing asset
:::

:::frame media/bad-host/frame.json
caption: Host paths
:::

:::frame media/bad-schema/frame.json
stage: s99
recipe: tools/captures/missing_recipe.ini
:::
""",
            encoding="utf-8",
        )

        guide, errors = parse_and_validate_guide(self.root, guide_p, self.resolver)
        self.assertIsNone(guide)
        formatted = "\n".join(e.format() for e in errors)
        self.assertIn("thumbs/d0002.jpg", formatted)
        self.assertIn("not found on disk", formatted)
        self.assertIn("C:\\\\dev\\\\fl\\\\Ship.cpp", formatted)
        self.assertIn("/Users/dev/fl/space.ini", formatted)
        self.assertIn("F:/temp/bad_label", formatted)
        self.assertIn("schemaVersion", formatted)
        self.assertIn("drawCount", formatted)
        self.assertIn("unknown initial stage 's99'", formatted)
        self.assertIn("tools/captures/missing_recipe.ini", formatted)


class TestRetailAddressLookup(unittest.TestCase):
    def setUp(self):
        self.retail_index = {
            "totalFunctionsTagged": 3,
            "bases": {
                "Common": {
                    "retailBinary": "Common.dll",
                    "imageBase": 0x06260000,
                    "imageBaseHex": "0x06260000",
                    "end": 0x065A4000,
                    "endHex": "0x065a4000",
                    "endEstimated": False,
                    "aliases": ["common.dll"],
                },
                "RP9": {
                    "retailBinary": "rp8.dll",
                    "imageBase": 0x06D00000,
                    "imageBaseHex": "0x06d00000",
                    "end": 0x06D7B000,
                    "endHex": "0x06d7b000",
                    "endEstimated": False,
                    "aliases": ["rp8.dll", "rp8", "rp9.dll", "rp9"],
                },
            },
            "byModule": {
                "Common": [
                    {"address": 0x06295A40, "hex": "0x06295a40", "symbolId": "CEEngine::CEEngine#2", "name": "CEEngine::CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 84},
                    {"address": 0x06295C40, "hex": "0x06295c40", "symbolId": "CEEngine::CEEngine", "name": "CEEngine::CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 40},
                    {"address": 0x06295E40, "hex": "0x06295e40", "symbolId": "CEEngine::~CEEngine", "name": "CEEngine::~CEEngine", "file": "src/Game/Common/Equipment/EEngine.cpp", "line": 98},
                ],
                "RP9": [],
            },
        }

    def test_extract_comment_strict_format(self):
        lines = [
            "// Description",
            "// Retail: 0x06295c40",
            "void Foo() {}",
        ]
        self.assertEqual(extract_retail_address_above(lines, 3), 0x06295C40)

        # Lowercase flag comment or FUN_ mention must NOT be extracted
        lines_ignore = [
            "// retail: 0x2008",
            "// FUN_06295c40",
            "void Bar() {}",
        ]
        self.assertIsNone(extract_retail_address_above(lines_ignore, 3))

    def test_absolute_exact_and_interior_address(self):
        exact = resolve_retail_query("0x06295c40", self.retail_index)
        self.assertEqual(len(exact), 1)
        self.assertEqual(exact[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(exact[0]["delta"], 0)
        self.assertEqual(exact[0]["matchedBy"], "function_start")

        interior = resolve_retail_query("0x06295c95", self.retail_index)
        self.assertEqual(len(interior), 1)
        self.assertEqual(interior[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(interior[0]["delta"], 0x55)

    def test_module_plus_offset_and_rp8_alias(self):
        # Common base 0x06260000 + 0x35c50 = 0x06295c50 -> inside CEEngine::CEEngine (0x06295c40)
        res = resolve_retail_query("Common.dll+0x35c50", self.retail_index)
        self.assertEqual(len(res), 1)
        self.assertEqual(res[0]["module"], "Common")
        self.assertEqual(res[0]["queryAddress"], "0x06295c50")
        self.assertEqual(res[0]["match"]["symbolId"], "CEEngine::CEEngine")
        self.assertEqual(res[0]["delta"], 0x10)

        rp8 = resolve_retail_query("rp8+1234", self.retail_index)
        self.assertEqual(len(rp8), 1)
        self.assertEqual(rp8[0]["module"], "RP9")
        self.assertEqual(rp8[0]["queryAddress"], "0x06d01234")
        self.assertIsNone(rp8[0]["match"])


class TestIniExtraction(unittest.TestCase):
    def test_ini_reader_and_target_member_detection(self):
        src = """
void LoadEngine(INIReader& ini)
{
    while (ini.ReadHeader())
    {
        if (ini.IsHeader("Engine"))
        {
            while (ini.ReadValue())
            {
                if (ini.IsValue("max_force"))
                    m_MaxForce = ini.GetValueFloat(0);
                else if (ini.IsValue("linear_drag"))
                    arch->LinearDrag = ini.GetValueFloat(0);
            }
        }
    }
}
"""
        fns = [{"symbolId": "LoadEngine", "name": "LoadEngine", "start": 2, "end": 18}]
        entries = extract_ini_keys_from_text("src/Game/Common/Test.cpp", "Common", src, fns)
        self.assertEqual(len(entries), 3)
        self.assertEqual(entries[0]["kind"], "section")
        self.assertEqual(entries[0]["section"], "Engine")
        self.assertEqual(entries[1]["key"], "max_force")
        self.assertEqual(entries[1]["section"], "Engine")
        self.assertEqual(entries[1]["targetMember"], "m_MaxForce")
        self.assertEqual(entries[1]["functionId"], "LoadEngine")
        self.assertEqual(entries[2]["key"], "linear_drag")
        self.assertEqual(entries[2]["targetMember"], "LinearDrag")
        self.assertEqual(entries[1]["sectionInferred"], False)

    def test_section_helpers_take_the_section_as_second_argument(self):
        src = """
bool LoadStar(const char* iniPath, const char* nickname)
{
    if (FindStarSection(reader, "star", nickname))
    {
        if (reader.IsValue("intensity_fade_in"))
            m_FadeIn = reader.GetValueFloat(0);
    }
    return LoadStarSection(iniPath, "star_glow", nickname, [this](INIReader& reader)
    {
        if (reader.IsValue("scale"))
            m_Scale = reader.GetValueFloat(0);
    });
}
"""
        fns = [{"symbolId": "LoadStar", "name": "LoadStar", "start": 2, "end": 14}]
        entries = extract_ini_keys_from_text("src/Freelancer/Client/Test.cpp", "Freelancer", src, fns)
        self.assertEqual(
            [(e["kind"], e["section"], e["key"]) for e in entries],
            [
                ("section", "star", None),
                ("key", "star", "intensity_fade_in"),
                ("section", "star_glow", None),
                ("key", "star_glow", "scale"),
            ],
        )

    def test_section_name_from_a_local_constant(self):
        src = """
void LoadDlls(INIReader& reader)
{
    const char* const section = SinglePlayer() ? "Initial SP DLLs" : "Initial MP DLLs";
    while (reader.ReadHeader())
    {
        if (reader.IsHeader(section))
            LoadSection(reader);
    }
}
"""
        fns = [{"symbolId": "LoadDlls", "name": "LoadDlls", "start": 2, "end": 10}]
        text = _inline_section_names(src)
        self.assertEqual(text.count("\n"), src.count("\n"))
        entries = extract_ini_keys_from_text("src/Game/Server/Test.cpp", "Server", text, fns)
        self.assertEqual(
            [(e["kind"], e["section"], e["line"]) for e in entries],
            [("section", "Initial SP DLLs", 7), ("section", "Initial MP DLLs", 7)],
        )

    def test_tables_read_in_a_range_based_loop(self):
        src = """
void LoadConstants(INIReader& reader)
{
    const Section sections[] = {
        {"Engine",
         {
             {"TestValue", {}},
             {"SPEED", &g_Speed},
         }},
        {"Shield", {{"FACTOR", &g_Factor}}},
    };
    while (reader.ReadHeader())
    {
        for (const Section& section : sections)
        {
            if (reader.IsHeader(section.Header))
                ReadSection(reader, section.Keys);
        }
    }
}
void LoadNames(INIReader* reader)
{
    const std::pair<const char*, NameList*> lists[] = {
        {"lastname", &m_LastNames},
    };
    for (const auto& [key, names] : lists)
    {
        if (reader->IsValue(key))
            names->Add(reader);
    }
}
"""
        fns = [
            {"symbolId": "constants", "name": "LoadConstants", "start": 2, "end": 20},
            {"symbolId": "names", "name": "LoadNames", "start": 21, "end": 31},
        ]
        entries = extract_ini_keys_from_text("src/Game/Common/Test.cpp", "Common", src, fns)
        self.assertEqual(
            [(e["section"], e["key"], e["line"], e["functionId"]) for e in entries],
            [
                ("Engine", None, 5, "constants"),
                ("Engine", "TestValue", 7, "constants"),
                ("Engine", "SPEED", 8, "constants"),
                ("Shield", None, 10, "constants"),
                ("Shield", "FACTOR", 10, "constants"),
                (None, "lastname", 24, "names"),
            ],
        )

    def test_two_pass_section_propagation_and_archetype_stems(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            disp_rel = "src/Game/Common/ArchetypeLoader.cpp"
            eng_rel = "src/Game/Common/EngineArch.cpp"
            deb_rel = "src/Game/Client/Debris.cpp"
            for rp in (disp_rel, eng_rel, deb_rel):
                (root / rp).parent.mkdir(parents=True, exist_ok=True)

            disp_src = """
struct EquipmentKind { const char* Name; int Kind; };
static EquipmentKind g_EquipmentKinds[] = {
    { "Engine", 1 },
    { "Power", 2 },
};
void LoadAll(INIReader& reader)
{
    if (reader.IsHeader("Debris"))
        ReadDebrisArch(&reader);
}
void MatchKinds(INIReader& reader)
{
    for (int i = 0; i < 2; ++i)
    {
        if (reader.IsHeader(g_EquipmentKinds[i].Name))
            break;
    }
}
"""
            eng_src = """
bool Archetype::CEngineArchetype::Read(INIReader& reader)
{
    if (reader.IsValue("max_force"))
        m_MaxForce = reader.GetValueFloat(0);
    return true;
}
"""
            deb_src = """
void ReadDebrisArch(INIReader* reader)
{
    if (reader->IsValue("lifetime"))
        m_Life = reader->GetValueFloat(0);
    if (reader->IsHeader("DebrisDirect"))
    {
        if (reader->IsValue("direct_key"))
            m_Direct = reader->GetValueInt(0);
    }
}
"""
            (root / disp_rel).write_text(disp_src, encoding="utf-8")
            (root / eng_rel).write_text(eng_src, encoding="utf-8")
            (root / deb_rel).write_text(deb_src, encoding="utf-8")

            files = {
                disp_rel: FileRecord(disp_rel, "Common", "", 20, len(disp_src), False, False),
                eng_rel: FileRecord(eng_rel, "Common", "", 8, len(eng_src), False, False),
                deb_rel: FileRecord(deb_rel, "Freelancer", "", 12, len(deb_src), False, False),
            }
            symbols = {
                "LoadAll": {
                    "kind": "function",
                    "qualifiedName": "LoadAll",
                    "definition": {"file": disp_rel, "line": 7},
                    "body": [7, 11],
                },
                "Archetype::CEngineArchetype::Read": {
                    "kind": "method",
                    "qualifiedName": "Archetype::CEngineArchetype::Read",
                    "definition": {"file": eng_rel, "line": 2},
                    "body": [2, 7],
                },
                "ReadDebrisArch": {
                    "kind": "function",
                    "qualifiedName": "ReadDebrisArch",
                    "definition": {"file": deb_rel, "line": 2},
                    "body": [2, 12],
                },
            }

            ini = build_ini_index(root, files, symbols)
            by_key = {item["name"]: item for item in ini["items"] if item["kind"] == "key"}

            self.assertEqual(by_key["max_force"]["sections"], ["Engine"])
            self.assertEqual(by_key["max_force"]["occurrences"][0]["section"], "Engine")
            self.assertTrue(by_key["max_force"]["occurrences"][0]["sectionInferred"])

            self.assertEqual(by_key["lifetime"]["sections"], ["Debris"])
            self.assertEqual(by_key["lifetime"]["occurrences"][0]["section"], "Debris")
            self.assertTrue(by_key["lifetime"]["occurrences"][0]["sectionInferred"])

            self.assertEqual(by_key["direct_key"]["sections"], ["DebrisDirect"])
            self.assertFalse(by_key["direct_key"]["occurrences"][0]["sectionInferred"])


class TestExternalCalls(unittest.TestCase):
    def test_external_calls_preserve_project_symbols_and_skip_macro_expansions(self):
        payload = {"content": "abort();\nPostQuitMessage(-1);\nQUIT();\nabort();"}
        calls = {
            (1, 1, "abort", "corecrt_terminate.h", "void ()"),
            (2, 1, "PostQuitMessage", "winuser.h", "void (int)"),
            (3, 1, "PostQuitMessage", "winuser.h", "void (int)"),
            (4, 1, "abort", "corecrt_terminate.h", "void ()"),
        }
        add_external_spans(payload, calls, {(4, 1): (5, "Local::abort")})
        self.assertEqual(payload["externals"], [[1, 1, 5, "abort"], [2, 1, 15, "PostQuitMessage"]])
        self.assertEqual(payload["externalInfo"]["abort"]["library"], "C runtime")
        self.assertIn("WM_QUIT", payload["externalInfo"]["PostQuitMessage"]["description"])

    def test_external_columns_use_utf16_and_require_exact_tokens(self):
        prefix = "/* \U0001f600 */ "
        payload = {"content": prefix + "abort();\nabort_handler();"}
        calls = {(line, col, "abort", "stdlib.h", "void ()")
                 for line, col in [(1, len(prefix.encode()) + 1), (2, 1)]}
        add_external_spans(payload, calls, {})
        self.assertEqual(payload["externals"], [[1, 10, 5, "abort"]])


class TestShardFormats(unittest.TestCase):
    def test_symbol_bucket_is_stable_and_case_folded(self):
        # Values pinned against the UI's symbolBucket (web/src/lib/data.ts).
        self.assertEqual(symbol_bucket("CEEngine"), symbol_bucket("ceengine"))
        self.assertEqual(symbol_bucket("CEEngine"), 393878539 % 512)
        self.assertEqual(symbol_bucket("rpclocal::IServerImpl::FireWeapon"), 179)
        self.assertTrue(all(0 <= symbol_bucket(f"S{i}") < 512 for i in range(200)))

    def test_type_note_is_the_first_sentence(self):
        self.assertEqual(type_note("A ring.\nIt has two sides."), "A ring.")
        self.assertEqual(type_note("Read from GoodList.h, e.g. by the\nserver"), "Read from GoodList.h, e.g. by the server")
        self.assertEqual(type_note("The [Ship] section. [Good] is separate."), "The [Ship] section.")
        self.assertEqual(type_note("A ship. retail: Ship"), "A ship.")
        self.assertEqual(type_note("Retail: alchemy.dll, class FxRampColor."), "")
        self.assertEqual(len(type_note("word " * 100)), 200)

    def test_compact_search_items(self):
        items = [
            {"id": "mod:Common", "kind": "module", "name": "Common", "module": "Common", "sub": "Shared runtime", "target": "Common"},
            {"id": "file:src/A/B.cpp", "kind": "file", "name": "B.cpp", "module": "Common", "sub": "src/A/B.cpp", "target": "src/A/B.cpp"},
            {"id": "sym:CShip::Fire", "kind": "method", "name": "CShip::Fire", "shortName": "Fire", "module": "Common", "sub": "src/A/B.cpp:12", "target": "CShip::Fire"},
            {"id": "sym:CShip::Fire#2", "kind": "method", "name": "CShip::Fire(int)", "shortName": "Fire", "module": "Common", "sub": "src/A/B.cpp:14", "target": "CShip::Fire#2", "retail": "0x06261030"},
            {"id": "ini:key:mass", "kind": "ini_key", "name": "mass", "module": "Common", "sub": "shiparch.ini [Ship]", "target": "key:mass", "iniPage": "shiparch/Ship"},
        ]
        out = compact_search_items(items)
        self.assertEqual(out["kinds"], ["module", "file", "method", "ini_key"])
        self.assertEqual(out["modules"], ["Common"])
        self.assertEqual(out["files"], ["src/A/B.cpp"])
        self.assertEqual(
            out["rows"],
            [
                [0, 0, "Common", 0, "Shared runtime"],
                [1, 0, "B.cpp", "src/A/B.cpp", 0],
                [2, 0, "CShip::Fire", 0, [0, 12], 0],
                [2, 0, "CShip::Fire(int)", "CShip::Fire#2", [0, 14], "Fire", "0x06261030"],
                [3, 0, "mass", "key:mass", "shiparch.ini [Ship]", None, None, "shiparch/Ship"],
            ],
        )


class TestModelBuilderUpgrades(unittest.TestCase):
    def _make_repo_with_explorer_meta(self, root: Path):
        exp = root / "tools/explorer"
        data_dir = exp / "data"
        data_dir.mkdir(parents=True, exist_ok=True)
        (data_dir / "module_descriptions.json").write_text('{"groups": {}, "modules": {}}', encoding="utf-8")
        (data_dir / "retail_bases.json").write_text('{"modules": {}}', encoding="utf-8")
        (data_dir / "processes.json").write_text('{"processes": []}', encoding="utf-8")
        return exp

    def test_anonymous_stripping_hoisting_layoutcheck_and_overloads(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            hdr_rel = "src/Engine/RP9/Texture.h"
            (root / hdr_rel).parent.mkdir(parents=True, exist_ok=True)
            hdr_src = """// Texture handle definitions.
//
// Retail: rp8.dll, Texture.h.

#pragma once

// Handle wrapping 2D or cube texture.
struct Rp9TextureHandle
{
    union
    {
        // Cube map texture handle.
        void* CubeTexture;
    };
    enum
    {
        TYPE_CUBE = 1,
    };
};

struct LayoutCheck
{
    int Dummy;
};

struct CEEngine
{
    static CEEngine* Cast(void* p);
    static const CEEngine* Cast(const void* p);
};
"""
            (root / hdr_rel).write_text(hdr_src, encoding="utf-8")

            modules = {
                "RP9": ModuleSpec(
                    name="RP9",
                    guid="G1",
                    kind="dll",
                    project_file="src/Engine/RP9/RP9.vcxproj",
                    source_dir="src/Engine/RP9",
                    group="engine_core",
                    summary="RP9",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {
                hdr_rel: FileRecord(hdr_rel, "RP9", "", 28, len(hdr_src), True, False),
            }

            tu_results = [
                {
                    "module": "RP9",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@Rp9TextureHandle",
                            "name": "Rp9TextureHandle",
                            "kind": "struct",
                            "where": f"{hdr_rel}:8:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [8, 19],
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ua",
                            "name": f"(anonymous union at {root / hdr_rel}:10:5)",
                            "kind": "union",
                            "where": f"{hdr_rel}:10:5",
                            "definition": True,
                            "parent": "Rp9TextureHandle",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@Rp9TextureHandle",
                            "parentLoc": f"{hdr_rel}:8:8",
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ua@FI@CubeTexture",
                            "name": "CubeTexture",
                            "kind": "field",
                            "where": f"{hdr_rel}:13:15",
                            "definition": True,
                            "parent": f"(anonymous union at {root / hdr_rel}:10:5)",
                            "parentKind": "union",
                            "parentUsr": "c:@S@Rp9TextureHandle@Ua",
                            "parentLoc": f"{hdr_rel}:10:5",
                            "type": "void *",
                            "offset": 0,
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ea",
                            "name": f"(unnamed enum at {root / hdr_rel}:15:5)",
                            "kind": "enum",
                            "where": f"{hdr_rel}:15:5",
                            "definition": True,
                            "parent": "Rp9TextureHandle",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@Rp9TextureHandle",
                            "parentLoc": f"{hdr_rel}:8:8",
                        },
                        {
                            "key": "c:@S@Rp9TextureHandle@Ea@TYPE_CUBE",
                            "name": "TYPE_CUBE",
                            "kind": "enumerator",
                            "where": f"{hdr_rel}:17:9",
                            "definition": True,
                            "parent": f"(unnamed enum at {root / hdr_rel}:15:5)",
                            "parentKind": "enum",
                            "parentUsr": "c:@S@Rp9TextureHandle@Ea",
                            "parentLoc": f"{hdr_rel}:15:5",
                            "enumValue": 1,
                        },
                        {
                            "key": "c:@S@LayoutCheck",
                            "name": "LayoutCheck",
                            "kind": "struct",
                            "where": f"{hdr_rel}:21:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                        },
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "struct",
                            "where": f"{hdr_rel}:26:8",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                        },
                        {
                            "key": "c:@S@CEEngine@F@Cast#1",
                            "name": "Cast",
                            "kind": "method",
                            "where": f"{hdr_rel}:28:22",
                            "definition": False,
                            "parent": "CEEngine",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr_rel}:26:8",
                            "displayName": "Cast(void *)",
                            "typeUsr": "c:@S@CEEngine",
                        },
                        {
                            "key": "c:@S@CEEngine@F@Cast#2",
                            "name": "Cast",
                            "kind": "method",
                            "where": f"{hdr_rel}:29:28",
                            "definition": False,
                            "parent": "CEEngine",
                            "parentKind": "struct",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr_rel}:26:8",
                            "displayName": "Cast(const void *)",
                        },
                    ],
                    "usrsig": [
                        ["c:@S@Rp9TextureHandle", [f"{hdr_rel}:8:8"]],
                        ["c:@S@Rp9TextureHandle@Ua", [f"{hdr_rel}:10:5"]],
                        ["c:@S@Rp9TextureHandle@Ua@FI@CubeTexture", [f"{hdr_rel}:13:15"]],
                        ["c:@S@Rp9TextureHandle@Ea", [f"{hdr_rel}:15:5"]],
                        ["c:@S@Rp9TextureHandle@Ea@TYPE_CUBE", [f"{hdr_rel}:17:9"]],
                        ["c:@S@LayoutCheck", [f"{hdr_rel}:21:8"]],
                        ["c:@S@CEEngine", [f"{hdr_rel}:26:8"]],
                        ["c:@S@CEEngine@F@Cast#1", [f"{hdr_rel}:28:22"]],
                        ["c:@S@CEEngine@F@Cast#2", [f"{hdr_rel}:29:28"]],
                    ],
                    "refs": [
                        ["c:@S@LayoutCheck", [f"{hdr_rel}:21:8"], [f"{hdr_rel}:21:8", f"{hdr_rel}:22:5"]],
                    ],
                    "usrinfo": [],
                    "bases": [],
                }
            ]

            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            syms = model["symbols"]
            for sid in syms:
                self.assertNotIn("(anonymous", sid)
                self.assertNotIn("(unnamed", sid)
                self.assertNotIn(":\\", sid)

            self.assertEqual(syms["CEEngine::Cast"]["typeSymbolId"], "CEEngine")
            self.assertIn("Rp9TextureHandle::CubeTexture", syms)
            self.assertEqual(syms["Rp9TextureHandle::CubeTexture"]["parentId"], "Rp9TextureHandle")
            self.assertEqual(syms["Rp9TextureHandle::CubeTexture"]["docComment"], "Cube map texture handle.")

            self.assertIn("Rp9TextureHandle::TYPE_CUBE", syms)
            self.assertEqual(syms["Rp9TextureHandle::TYPE_CUBE"]["parentId"], "Rp9TextureHandle")

            parent_fields = [f["name"] for f in syms["Rp9TextureHandle"]["fields"]]
            self.assertIn("CubeTexture", parent_fields)
            self.assertEqual(syms["Rp9TextureHandle"]["fields"][0].get("doc"), "Cube map texture handle.")
            parent_enums = [e["name"] for e in syms["Rp9TextureHandle"]["enumerators"]]
            self.assertIn("TYPE_CUBE", parent_enums)
            self.assertEqual(syms["Rp9TextureHandle"]["docComment"], "Handle wrapping 2D or cube texture.")

            top_names = [c["name"] for c in model["moduleDetails"]["RP9"]["topClasses"]]
            self.assertNotIn("LayoutCheck", top_names)
            self.assertIn("Rp9TextureHandle", top_names)

            search_members = {r["target"]: r["name"] for r in model["searchMembers"]}
            self.assertEqual(search_members["CEEngine::Cast#2"], "CEEngine::Cast(const void *)")

            sanitized = _sanitize_type_spelling(r"union (unnamed at X:\repo\src\include\DACOM\ProfileParser.h:19:5)")
            self.assertEqual(sanitized, "union <unnamed>")
            self.assertNotIn("(unnamed", sanitized)
            self.assertNotIn(":\\", sanitized)

    def test_function_defined_in_two_modules_is_kept_per_module(self):
        # rpclocal and RemoteServer both define the methods of the class in RPC/IServerImpl.h.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            hdr = "src/include/RPC/IServerImpl.h"
            local_cpp = "src/Network/RPCLocal/IServerImpl.cpp"
            remote_cpp = "src/Network/RemoteServer/IServerImpl.cpp"
            caller_cpp = "src/Network/RemoteServer/Connection.cpp"
            for rel in (hdr, local_cpp, remote_cpp, caller_cpp):
                (root / rel).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).write_text("\n" * 40, encoding="utf-8")

            def module(name: str) -> ModuleSpec:
                return ModuleSpec(name, "G" + name, "dll", f"src/Network/{name}/{name}.vcxproj", f"src/Network/{name}",
                                  "engine_core", name, False, False)

            modules = {"rpclocal": module("rpclocal"), "RemoteServer": module("RemoteServer")}
            files = {
                hdr: FileRecord(hdr, "rpclocal", "include/RPC", 40, 40, True, False),
                local_cpp: FileRecord(local_cpp, "rpclocal", "", 40, 40, False, False),
                remote_cpp: FileRecord(remote_cpp, "RemoteServer", "", 40, 40, False, False),
                caller_cpp: FileRecord(caller_cpp, "RemoteServer", "", 40, 40, False, False),
            }
            cls = {
                "key": "c:@S@IServerImpl", "name": "IServerImpl", "kind": "class", "where": f"{hdr}:5:7",
                "definition": True, "parent": "", "parentKind": "", "parentUsr": "", "parentLoc": "",
            }
            usr = "c:@S@IServerImpl@F@FireWeapon#i#"

            def tu(mod: str, cpp: str) -> dict:
                return {
                    "module": mod,
                    "directIncludes": [],
                    "decls": [
                        cls,
                        _method_decl(usr, f"{hdr}:9:10", False, f"{hdr}:5:7"),
                        _method_decl(usr, f"{cpp}:20:19", True, f"{hdr}:5:7"),
                    ],
                    "usrsig": [["c:@S@IServerImpl", [f"{hdr}:5:7"]], [usr, [f"{cpp}:20:19", f"{hdr}:9:10"]]],
                    "refs": [],
                    "usrinfo": [],
                    "bases": [],
                }

            caller = {
                "module": "RemoteServer",
                "directIncludes": [],
                "decls": [cls, _method_decl(usr, f"{hdr}:9:10", False, f"{hdr}:5:7")],
                "usrsig": [["c:@S@IServerImpl", [f"{hdr}:5:7"]], [usr, [f"{hdr}:9:10"]]],
                "refs": [[usr, [f"{hdr}:9:10"], [f"{caller_cpp}:{n}:5" for n in range(30, 60)]]],
                "usrinfo": [],
                "bases": [],
            }
            tu_results = [tu("rpclocal", local_cpp), tu("RemoteServer", remote_cpp), caller]
            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 3}, verbose=False)
            syms = model["symbols"]

            local = syms["rpclocal::IServerImpl::FireWeapon"]
            remote = syms["RemoteServer::IServerImpl::FireWeapon"]
            self.assertEqual(local["definition"]["file"], local_cpp)
            self.assertEqual(remote["definition"]["file"], remote_cpp)
            self.assertEqual(local["parentId"], "IServerImpl")
            self.assertEqual(remote["parentId"], "IServerImpl")
            self.assertEqual(
                sorted(m["symbolId"] for m in syms["IServerImpl"]["methods"]),
                ["RemoteServer::IServerImpl::FireWeapon", "rpclocal::IServerImpl::FireWeapon"],
            )
            self.assertEqual([u["file"] for u in remote["usedBy"]], [caller_cpp])
            self.assertEqual(remote["usedBy"][0]["lines"], list(range(30, 60)))
            self.assertEqual(local["usedBy"], [])

    def test_static_include_resolution_for_guarded_headers(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            inc_common = root / "src/include/Common"
            al_dir = root / "src/Engine/Alchemy"
            inc_common.mkdir(parents=True, exist_ok=True)
            al_dir.mkdir(parents=True, exist_ok=True)

            hdr_al_int = "src/Engine/Alchemy/AlchemyInternal.h"
            hdr_al_draw = "src/Engine/Alchemy/AlDrawContext.h"
            hdr_equip = "src/include/Common/Equip.h"
            (root / hdr_al_int).write_text("#pragma once\n", encoding="utf-8")
            (root / hdr_equip).write_text("#pragma once\n", encoding="utf-8")
            (root / hdr_al_draw).write_text(
                '#pragma once\n#include "AlchemyInternal.h"\n#include "Common/Equip.h"\n',
                encoding="utf-8",
            )

            modules = {
                "alchemy": ModuleSpec(
                    name="alchemy",
                    guid="G1",
                    kind="dll",
                    project_file="src/Engine/Alchemy/Alchemy.vcxproj",
                    source_dir="src/Engine/Alchemy",
                    group="engine_core",
                    summary="alchemy",
                    is_third_party=False,
                    is_resource=False,
                    tus=[
                        TranslationUnitSpec(
                            module="alchemy",
                            path="src/Engine/Alchemy/AlDrawContext.cpp",
                            abs_path=str(al_dir / "AlDrawContext.cpp"),
                            defines=[],
                            include_dirs=[str(root / "src/include")],
                            is_third_party=False,
                        )
                    ],
                ),
                "Common": ModuleSpec(
                    name="Common",
                    guid="G2",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                ),
            }
            files = {
                hdr_al_int: FileRecord(hdr_al_int, "alchemy", "", 1, 13, True, False),
                hdr_al_draw: FileRecord(hdr_al_draw, "alchemy", "", 3, 72, True, False),
                hdr_equip: FileRecord(hdr_equip, "Common", "", 1, 13, True, False),
            }

            model = assemble_model(root, exp, modules, files, [], {"totalTus": 0}, verbose=False)
            self.assertEqual(
                sorted(model["directIncludes"][hdr_al_draw]),
                sorted([hdr_al_int, hdr_equip]),
            )
            self.assertIn(hdr_al_draw, model["includedBy"][hdr_al_int])
            self.assertIn(hdr_al_draw, model["includedBy"][hdr_equip])

    def test_file_header_and_symbol_doc_extraction(self):
        src = """// The power plant and the engine: CEPower and CEEngine.
//
// Second summary paragraph.
// ----------------------------------------
// Retail: Common.dll, classes CEPower and CEEngine.

#pragma once

// Engine equipment controller.
// Applies thrust each physics step.
// Retail: 0x06295c40
class CEEngine
{
public:
    virtual ~CEEngine();
};
"""
        doc, retail_origin = extract_file_header_doc(src)
        self.assertEqual(
            doc,
            "The power plant and the engine: CEPower and CEEngine.\n\nSecond summary paragraph.",
        )
        self.assertEqual(retail_origin, "Common.dll, classes CEPower and CEEngine.")

        # Bare hex address at file top should NOT populate retailOrigin
        bare_src = "// Helper module.\n// Retail: 0x06295c40\nvoid Foo() {}\n"
        bare_doc, bare_origin = extract_file_header_doc(bare_src)
        self.assertEqual(bare_doc, "Helper module.")
        self.assertIsNone(bare_origin)

        lines = src.splitlines()
        sym = {
            "declaration": {"file": "EngineEquip.h", "line": 12, "col": 7},
            "definition": {"file": "EEngine.cpp", "line": 10, "col": 1},
            "body": [10, 12],
        }
        sym_doc = extract_symbol_doc_comment(sym, lambda _f: lines)
        self.assertEqual(
            sym_doc,
            "Engine equipment controller. Applies thrust each physics step.",
        )

        # Fallback to definition when declaration has no doc comment
        cpp_lines = [
            "// Destroys the engine instance.",
            "// Retail: 0x06295e40",
            "CEEngine::~CEEngine()",
            "{",
            "}",
        ]
        dtor_sym = {
            "declaration": {"file": "EngineEquip.h", "line": 15, "col": 13},
            "definition": {"file": "EEngine.cpp", "line": 3, "col": 11},
            "body": [3, 5],
        }

        def get_l(p):
            return lines if p == "EngineEquip.h" else cpp_lines

        self.assertEqual(extract_symbol_doc_comment(dtor_sym, get_l), "Destroys the engine instance.")

        # Verify write_model_shards emits docComment + retailOrigin on FileDetail and docComment in compact_sym
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            out_dir = root / "out"
            hdr = "src/include/Common/EngineEquip.h"
            (root / hdr).parent.mkdir(parents=True, exist_ok=True)
            (root / hdr).write_text(src, encoding="utf-8")
            modules = {
                "Common": ModuleSpec(
                    name="Common",
                    guid="G1",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {hdr: FileRecord(hdr, "Common", "include/Common", 16, len(src), True, False)}
            tu_results = [
                {
                    "module": "Common",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "class",
                            "where": f"{hdr}:12:7",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [12, 16],
                        }
                    ],
                    "usrsig": [["c:@S@CEEngine", [f"{hdr}:12:7"]]],
                    "refs": [],
                    "usrinfo": [],
                    "bases": [],
                }
            ]
            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            write_model_shards(root, out_dir, files, model, verbose=False)

            import json

            file_json = json.loads((out_dir / "files" / (hdr + ".json")).read_text(encoding="utf-8"))
            self.assertEqual(
                file_json["docComment"],
                "The power plant and the engine: CEPower and CEEngine.\n\nSecond summary paragraph.",
            )
            self.assertEqual(json.loads((out_dir / "files.json").read_bytes()), [[hdr, "Common", 16]])
            self.assertEqual(file_json["retailOrigin"], "Common.dll, classes CEPower and CEEngine.")

            sym_shard = _symbol_shard(out_dir, "CEEngine")
            self.assertEqual(
                sym_shard["CEEngine"]["docComment"],
                "Engine equipment controller. Applies thrust each physics step.",
            )

    def test_write_model_shards_writes_guides_backlinks_and_copies_media(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            out_dir = root / "out"
            hdr = "src/include/Common/EngineEquip.h"
            hdr_src = """#pragma once
// An engine of a ship. It has an exhaust.
class CEEngine
{
public:
    virtual ~CEEngine();
};
"""
            (root / hdr).parent.mkdir(parents=True, exist_ok=True)
            (root / hdr).write_text(hdr_src, encoding="utf-8")

            arch_dir = root / "docs/architecture"
            media_dir = arch_dir / "media"
            media_dir.mkdir(parents=True, exist_ok=True)
            media_bytes = b"\x89PNG\r\n\x1a\nTESTMEDIA"
            (media_dir / "test.png").write_bytes(media_bytes)

            (arch_dir / "engine-guide.md").write_text(
                """---
title: Engine Guide
summary: Engine overview with media.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CEEngine]
---

Declared in [[src/include/Common/EngineEquip.h]].

:::media media/test.png
caption: Engine diagram
symbols: [CEEngine]
:::
""",
                encoding="utf-8",
            )

            modules = {
                "Common": ModuleSpec(
                    name="Common",
                    guid="G1",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {hdr: FileRecord(hdr, "Common", "include/Common", 7, len(hdr_src), True, False)}
            tu_results = [
                {
                    "module": "Common",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "class",
                            "where": f"{hdr}:3:7",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [3, 7],
                        }
                    ],
                    "usrsig": [["c:@S@CEEngine", [f"{hdr}:3:7"]]],
                    "refs": [],
                    "usrinfo": [],
                    "bases": [],
                }
            ]

            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            bundle, errors = build_and_validate_guides(root, model["symbols"], files)
            self.assertEqual(errors, [])

            write_model_shards(root, out_dir, files, model, guides_bundle=bundle, verbose=False)

            index_json = json.loads((out_dir / "guides/index.json").read_text(encoding="utf-8"))
            self.assertEqual(len(index_json["guides"]), 1)
            self.assertEqual(index_json["guides"][0]["slug"], "engine-guide")
            self.assertEqual(index_json["guides"][0]["title"], "Engine Guide")

            guide_json = json.loads((out_dir / "guides/engine-guide.json").read_text(encoding="utf-8"))
            self.assertEqual(index_json["guides"][0]["tags"], ["Ships", "Equipment"])
            self.assertEqual(guide_json["tags"], index_json["guides"][0]["tags"])
            self.assertEqual(guide_json["mediaFiles"], ["media/test.png"])
            media_blocks = [b for b in guide_json["blocks"] if b["type"] == "media"]
            self.assertEqual(media_blocks[0]["src"], "media/test.png")

            file_json = json.loads((out_dir / "files" / (hdr + ".json")).read_text(encoding="utf-8"))
            self.assertEqual(file_json["guides"], [{"slug": "engine-guide", "title": "Engine Guide"}])

            sym_shard = _symbol_shard(out_dir, "CEEngine")
            self.assertEqual(
                sym_shard["CEEngine"]["guides"],
                [{"slug": "engine-guide", "title": "Engine Guide"}],
            )

            type_notes = json.loads((out_dir / "type_notes.json").read_text(encoding="utf-8"))
            self.assertEqual(type_notes, {"CEEngine": "An engine of a ship."})

            copied_media = out_dir / "guides/media/test.png"
            self.assertTrue(copied_media.is_file())
            self.assertEqual(copied_media.read_bytes(), media_bytes)

    def test_write_model_shards_publishes_enriched_frame_bundle_and_backlinks(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            exp = self._make_repo_with_explorer_meta(root)
            out_dir = root / "out"

            hdr = "src/include/Common/EngineEquip.h"
            hdr_src = """#pragma once

class CEEngine
{
public:
    void ApplyThrust();
};
"""
            cpp = "src/Game/Common/Equipment/EEngine.cpp"
            cpp_src = """#include "Common/EngineEquip.h"

void CEEngine::ApplyThrust()
{
    // body
}
"""
            (root / hdr).parent.mkdir(parents=True, exist_ok=True)
            (root / hdr).write_text(hdr_src, encoding="utf-8")
            (root / cpp).parent.mkdir(parents=True, exist_ok=True)
            (root / cpp).write_text(cpp_src, encoding="utf-8")

            arch_dir = root / "docs/architecture"
            bundle_dir = arch_dir / "media/frame-anatomy/li01"
            (bundle_dir / "stages").mkdir(parents=True, exist_ok=True)
            (bundle_dir / "thumbs").mkdir(parents=True, exist_ok=True)
            (bundle_dir / "masks").mkdir(parents=True, exist_ok=True)

            final_bytes = b"\x89PNG\r\n\x1a\nFINAL"
            stage_bytes = b"\x89PNG\r\n\x1a\nS01"
            thumb_bytes = b"\xff\xd8\xff\xe0D1"
            mask_bytes = b"\x89PNG\r\n\x1a\nM1"
            video_bytes = b"\x00\x00\x00\x18ftypmp42"
            (bundle_dir / "final.png").write_bytes(final_bytes)
            (bundle_dir / "stages/s01.png").write_bytes(stage_bytes)
            (bundle_dir / "thumbs/d0001.jpg").write_bytes(thumb_bytes)
            (bundle_dir / "masks/d0001.png").write_bytes(mask_bytes)
            (bundle_dir / "assembly.mp4").write_bytes(video_bytes)

            frame_payload = {
                "schemaVersion": 1,
                "kind": "fl-frame-capture",
                "capture": {
                    "scenario": "tools/harnesses/fl_probe/scenarios/space.ini",
                    "frameIndex": 100,
                    "width": 1280,
                    "height": 720,
                    "thumbWidth": 480,
                    "thumbHeight": 270,
                    "pixelFormat": "X8R8G8B8",
                    "final": "final.png",
                    "assemblyVideo": "assembly.mp4",
                    "drawCount": 1,
                    "stageCount": 1,
                },
                "stages": [
                    {
                        "id": "s01",
                        "index": 0,
                        "label": "Engine thrust pass",
                        "kind": "scene_opaque",
                        "reason": "first draw",
                        "firstDraw": 1,
                        "lastDraw": 1,
                        "image": "stages/s01.png",
                        "dominantCallers": ["CEEngine::ApplyThrust"],
                    }
                ],
                "draws": [
                    {
                        "n": 1,
                        "stage": "s01",
                        "api": "DrawIndexedPrimitive",
                        "prim": "TRIANGLELIST",
                        "primCount": 10,
                        "vertexCount": 12,
                        "indexCount": 30,
                        "fvf": "0x00000152",
                        "state": {"ZENABLE": 1},
                        "stateDelta": {"ZENABLE": 1},
                        "textures": [],
                        "transforms": {"world": 0, "view": None, "projection": None},
                        "viewport": [0, 0, 1280, 720, 0.0, 1.0],
                        "stack": [
                            {
                                "module": "Common.dll",
                                "function": "CEEngine::ApplyThrust_PDB_Mismatch",
                                "file": cpp,
                                "line": 5,
                                "symbolId": None,
                            },
                            {
                                "module": "d3d9.dll",
                                "function": "D3D9Draw",
                                "file": None,
                                "line": None,
                                "symbolId": None,
                            },
                        ],
                        "thumb": "thumbs/d0001.jpg",
                        "mask": "masks/d0001.png",
                        "changedPixels": 500,
                        "bbox": [0.1, 0.1, 0.9, 0.9],
                    }
                ],
                "events": [],
                "matrices": [[1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]],
            }
            (bundle_dir / "frame.json").write_text(json.dumps(frame_payload), encoding="utf-8")

            (arch_dir / "frame-anatomy.md").write_text(
                """---
title: Frame Anatomy
summary: Frame dissection guide.
tags: [Ships, Equipment]
audience: [contributors]
symbols: [CEEngine]
---

:::frame media/frame-anatomy/li01/frame.json
caption: Space frame dissection
stage: s01
:::
""",
                encoding="utf-8",
            )

            modules = {
                "Common": ModuleSpec(
                    name="Common",
                    guid="G1",
                    kind="dll",
                    project_file="src/Game/Common/Common.vcxproj",
                    source_dir="src/Game/Common",
                    group="game",
                    summary="Common",
                    is_third_party=False,
                    is_resource=False,
                )
            }
            files = {
                hdr: FileRecord(hdr, "Common", "include/Common", 7, len(hdr_src), True, False),
                cpp: FileRecord(cpp, "Common", "Equipment", 6, len(cpp_src), False, False),
            }
            tu_results = [
                {
                    "module": "Common",
                    "directIncludes": [],
                    "decls": [
                        {
                            "key": "c:@S@CEEngine",
                            "name": "CEEngine",
                            "kind": "class",
                            "where": f"{hdr}:3:7",
                            "definition": True,
                            "parent": "",
                            "parentKind": "",
                            "parentUsr": "",
                            "parentLoc": "",
                            "body": [3, 7],
                        },
                        {
                            "key": "c:@S@CEEngine@F@ApplyThrust#",
                            "name": "ApplyThrust",
                            "kind": "method",
                            "where": f"{hdr}:6:10",
                            "definition": False,
                            "parent": "CEEngine",
                            "parentKind": "class",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr}:3:7",
                            "displayName": "ApplyThrust()",
                        },
                        {
                            "key": "c:@S@CEEngine@F@ApplyThrust#",
                            "name": "ApplyThrust",
                            "kind": "method",
                            "where": f"{cpp}:3:16",
                            "definition": True,
                            "parent": "CEEngine",
                            "parentKind": "class",
                            "parentUsr": "c:@S@CEEngine",
                            "parentLoc": f"{hdr}:3:7",
                            "displayName": "ApplyThrust()",
                            "body": [3, 6],
                        },
                    ],
                    "usrsig": [
                        ["c:@S@CEEngine", [f"{hdr}:3:7"]],
                        ["c:@S@CEEngine@F@ApplyThrust#", [f"{hdr}:6:10", f"{cpp}:3:16"]],
                    ],
                    "refs": [],
                    "usrinfo": [],
                    "bases": [],
                }
            ]

            model = assemble_model(root, exp, modules, files, tu_results, {"totalTus": 1}, verbose=False)
            bundle, errors = build_and_validate_guides(root, model["symbols"], files)
            self.assertEqual(errors, [])

            write_model_shards(root, out_dir, files, model, guides_bundle=bundle, verbose=False)

            guide_json = json.loads((out_dir / "guides/frame-anatomy.json").read_text(encoding="utf-8"))
            self.assertEqual(guide_json["blocks"][0]["type"], "frame")
            self.assertEqual(guide_json["blocks"][0]["initialStage"], "s01")
            self.assertEqual(
                guide_json["blocks"][0]["summary"],
                {"drawCount": 1, "stageCount": 1, "width": 1280, "height": 720},
            )
            self.assertNotIn("draws", guide_json["blocks"][0])

            published_frame = json.loads(
                (out_dir / "guides/media/frame-anatomy/li01/frame.json").read_text(encoding="utf-8")
            )
            self.assertEqual(published_frame["draws"][0]["stack"][0]["symbolId"], "CEEngine::ApplyThrust")
            self.assertIsNone(published_frame["draws"][0]["stack"][1]["symbolId"])

            # Original frame.json on disk still has symbolId: null
            orig_frame = json.loads((bundle_dir / "frame.json").read_text(encoding="utf-8"))
            self.assertIsNone(orig_frame["draws"][0]["stack"][0]["symbolId"])

            # Guide backlink attached to symbol resolved from stack / dominantCallers
            sym_shard = _symbol_shard(out_dir, "CEEngine::ApplyThrust")
            self.assertEqual(
                sym_shard["CEEngine::ApplyThrust"]["guides"],
                [{"slug": "frame-anatomy", "title": "Frame Anatomy"}],
            )

            # All referenced assets copied
            self.assertEqual((out_dir / "guides/media/frame-anatomy/li01/final.png").read_bytes(), final_bytes)
            self.assertEqual((out_dir / "guides/media/frame-anatomy/li01/stages/s01.png").read_bytes(), stage_bytes)
            self.assertEqual((out_dir / "guides/media/frame-anatomy/li01/thumbs/d0001.jpg").read_bytes(), thumb_bytes)
            self.assertEqual((out_dir / "guides/media/frame-anatomy/li01/masks/d0001.png").read_bytes(), mask_bytes)
            self.assertEqual((out_dir / "guides/media/frame-anatomy/li01/assembly.mp4").read_bytes(), video_bytes)


if __name__ == "__main__":
    unittest.main()
