"""Unit tests for the staged game data of the fl_probe runner: data_file, data_append,
data_prepend, data_insert, data_replace and data_remove entries and the DATA overlay they build (text files only)."""

from __future__ import annotations

import struct
import tempfile
import unittest
from pathlib import Path

from tools import bini_to_text
from tools.harnesses.fl_probe import runner


class DataAnchorTest(unittest.TestCase):
    def test_parse(self):
        self.assertEqual(runner.parse_data_anchor(" [Ship] nickname = li_fighter "), ("ship", "nickname", "li_fighter"))
        self.assertEqual(runner.parse_data_anchor("[LOADOUT] Nickname = A , B,C"), ("loadout", "nickname", "a,b,c"))
        self.assertEqual(runner.parse_data_anchor("[Ship] two words = x"), ("ship", "two words", "x"))

    def test_malformed(self):
        for text in ("Ship nickname = x", "[Ship] = x", "[Ship] nickname", "[] nickname = x"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                runner.parse_data_anchor(text)


class InsertIntoSectionTest(unittest.TestCase):
    BASE = ("[Ship]\n"
            "nickname = li_fighter\n"
            "mass = 1\n"
            "; trailing comment\n"
            "\n"
            "[Ship] ; second\n"
            "nickname = li_elite ; comment\n"
            "[Loadout]\n"
            "nickname = A, B\n"
            "equip = x\n")

    def insert(self, anchor: str, added: str = "hit = 1\nhit = 2\n") -> list[str]:
        out = runner.insert_into_section(self.BASE, added, runner.parse_data_anchor(anchor))
        self.assertTrue(out.endswith("\r\n"))
        return out[:-2].split("\r\n")

    def test_lines_go_to_the_end_of_the_section_before_blank_and_comment_lines(self):
        self.assertEqual(self.insert("[Ship] nickname = li_fighter")[:7], [
            "[Ship]", "nickname = li_fighter", "mass = 1", "hit = 1", "hit = 2", "; trailing comment", ""])

    def test_first_matching_section_with_header_and_line_comments(self):
        self.assertEqual(self.insert("[ship] NICKNAME = LI_ELITE")[5:10], [
            "[Ship] ; second", "nickname = li_elite ; comment", "hit = 1", "hit = 2", "[Loadout]"])

    def test_spaces_around_commas_are_ignored_and_the_last_section_grows(self):
        self.assertEqual(self.insert("[Loadout] nickname = a,b ")[-4:], ["nickname = A, B", "equip = x", "hit = 1", "hit = 2"])

    def test_no_matching_section_is_an_error(self):
        for anchor in ("[Ship] nickname = li_unknown", "[Loadout] equip = y", "[Solar] nickname = li_fighter"):
            with self.subTest(anchor=anchor), self.assertRaises(ValueError):
                self.insert(anchor)
        with self.assertRaises(ValueError):
            runner.insert_into_section("", "x = 1", ("ship", "nickname", "x"))


class ReplaceInSectionTest(unittest.TestCase):
    BASE = ("[Audio]\n"
            "option = -1\n"
            "[video]\n"
            "option = 1895, 2446\n"
            "option = -1\n"
            "option = 1493\n"
            "option = -1\n")

    def test_first_matching_line_of_the_section_is_replaced(self):
        out = runner.insert_into_section(self.BASE, "option = 1407, -1, 2, true, false\n",
                                         runner.parse_data_anchor("[Video] option = -1"), replace=True)
        self.assertEqual(out[:-2].split("\r\n"), [
            "[Audio]", "option = -1", "[video]", "option = 1895, 2446", "option = 1407, -1, 2, true, false",
            "option = 1493", "option = -1"])

    def test_no_matching_section_is_an_error(self):
        with self.assertRaises(ValueError):
            runner.insert_into_section(self.BASE, "x = 1", ("video", "option", "7"), replace=True)

    def test_resolve_takes_the_anchor(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "s.ini").write_text("", encoding="utf-8")
            (folder / "a.ini").write_text("", encoding="utf-8")
            resolved = runner.resolve_data_files(folder / "s.ini", [
                ("data_replace", "a.ini -> INTERFACE/optlist.ini @ [video] option = -1")])
            self.assertEqual(resolved, {("interface", "optlist.ini"): (
                (folder / "a.ini").resolve(), "data_replace", ("video", "option", "-1"))})
            with self.assertRaises(ValueError):
                runner.resolve_data_files(folder / "s.ini", [("data_replace", "a.ini -> INTERFACE/optlist.ini")])


class ResolveDataFilesTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.scenario = self.folder / "s.ini"
        self.scenario.write_text("", encoding="utf-8")
        (self.folder / "sub").mkdir()
        (self.folder / "sub" / "a.ini").write_text("", encoding="utf-8")

    def test_destinations_and_anchor(self):
        src = (self.folder / "sub" / "a.ini").resolve()
        resolved = runner.resolve_data_files(self.scenario, [
            ("data_file", "sub/a.ini -> DATA\\Universe\\Universe.ini"),
            ("data_insert", "sub/a.ini -> Ships/ShipArch.ini @ [Ship] nickname = Li_Fighter"),
            ("data_append", f"{src} -> equipment/x.ini"),
            ("data_prepend", "sub/a.ini -> equipment/x.ini"),
        ])
        self.assertEqual(resolved, {
            ("universe", "universe.ini"): (src, "data_file", None),
            ("ships", "shiparch.ini"): (src, "data_insert", ("ship", "nickname", "li_fighter")),
            ("equipment", "x.ini"): (src, "data_prepend", None),
        })

    def test_repeated_append_adds_the_sources_in_order(self):
        (self.folder / "sub" / "b.ini").write_text("", encoding="utf-8")
        a, b = (self.folder / "sub" / "a.ini").resolve(), (self.folder / "sub" / "b.ini").resolve()
        resolved = runner.resolve_data_files(self.scenario, [
            ("data_append", "sub/a.ini -> universe/systems/li01/li01.ini"),
            ("data_append", "sub/b.ini -> UNIVERSE/SYSTEMS/LI01/li01.ini"),
        ])
        self.assertEqual(resolved, {("universe", "systems", "li01", "li01.ini"): ([a, b], "data_append", None)})

    def test_errors(self):
        for kind, entry in (("data_file", "sub/a.ini"),
                            ("data_insert", "sub/a.ini -> ships/shiparch.ini"),
                            ("data_insert", "sub/a.ini -> ships/shiparch.ini @ nickname = x"),
                            ("data_file", "sub/a.ini -> ../x.ini"),
                            ("data_file", "sub/a.ini -> DATA"),
                            ("data_file", "sub/a.ini -> C:/x.ini")):
            with self.subTest(entry=entry), self.assertRaises(ValueError):
                runner.resolve_data_files(self.scenario, [(kind, entry)])
        with self.assertRaises(FileNotFoundError):
            runner.resolve_data_files(self.scenario, [("data_file", "missing.ini -> x.ini")])


class DataOverlayTest(unittest.TestCase):
    def test_overlay_of_text_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = root / "game_data"
            (game / "universe").mkdir(parents=True)
            (game / "universe" / "universe.ini").write_bytes(
                b"[System]\r\nnickname = Li01\r\nfile = a\r\n\r\n[System]\r\nnickname = Li02\r\n")
            (game / "universe" / "other.ini").write_bytes(b"other\r\n")
            (game / "readme.txt").write_bytes(b"hello\r\n")
            sources = root / "sources"
            sources.mkdir()
            for name, data in (("insert.ini", b"visit = 1\r\n"), ("append.ini", b"x = 1\r\n"),
                               ("prepend.txt", b"top\r\n"), ("file.ini", b"whole\r\n")):
                (sources / name).write_bytes(data)
            overlay = {
                ("universe", "universe.ini"): (sources / "insert.ini", "data_insert", ("system", "nickname", "li01")),
                ("universe", "new.ini"): (sources / "append.ini", "data_append", None),
                ("universe", "two.ini"): ([sources / "append.ini", sources / "file.ini"], "data_append", None),
                ("readme.txt",): (sources / "prepend.txt", "data_prepend", None),
                ("missions", "m.ini"): (sources / "file.ini", "data_file", None),
            }
            staged = root / "staged_data"
            for _ in range(2):  # the second build replaces the first
                runner.build_data_overlay(staged, game, overlay)
                self.assertEqual((staged / "universe" / "universe.ini").read_bytes(),
                                 b"[System]\r\nnickname = Li01\r\nfile = a\r\nvisit = 1\r\n\r\n"
                                 b"[System]\r\nnickname = Li02\r\n")
                self.assertEqual((staged / "universe" / "new.ini").read_bytes(), b"\r\nx = 1\n")
                self.assertEqual((staged / "universe" / "two.ini").read_bytes(), b"\r\nx = 1\n\r\nwhole\n")
                self.assertEqual((staged / "universe" / "other.ini").read_bytes(), b"other\r\n")
                self.assertEqual((staged / "readme.txt").read_bytes(), b"top\n\r\nhello\r\n")
                self.assertEqual((staged / "missions" / "m.ini").read_bytes(), b"whole\r\n")
            self.assertEqual((game / "universe" / "universe.ini").read_bytes()[:8], b"[System]")
            runner.remove_data_overlay(staged)
            self.assertFalse(staged.exists())
            self.assertTrue((game / "readme.txt").is_file())

    def test_insert_without_a_matching_section_stops_the_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = root / "game_data"
            game.mkdir()
            (game / "a.ini").write_bytes(b"[Ship]\r\nnickname = x\r\n")
            (root / "add.ini").write_bytes(b"y = 1\r\n")
            with self.assertRaises(ValueError):
                runner.build_data_overlay(root / "staged", game,
                                          {("a.ini",): (root / "add.ini", "data_insert", ("ship", "nickname", "z"))})

    def test_remove(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = root / "game_data"
            (game / "universe").mkdir(parents=True)
            (game / "universe" / "path.ini").write_bytes(b"path\r\n")
            (game / "universe" / "other.ini").write_bytes(b"other\r\n")
            overlay = runner.resolve_data_files(root / "x.ini", [("data_remove", "Universe\\path.ini")])
            runner.build_data_overlay(root / "staged", game, overlay)
            self.assertEqual([p.name for p in (root / "staged" / "universe").iterdir()], ["other.ini"])
            self.assertTrue((game / "universe" / "path.ini").is_file())
            with self.assertRaises(ValueError):
                runner.build_data_overlay(root / "staged", game, {("universe", "none.ini"): (None, "data_remove", None)})
            runner.remove_data_overlay(root / "staged")

    def test_decode_folder(self):
        # [Ship] with the lines `mass = 1.5, 2, x` and `flag`.
        strings = b"Ship\0mass\0x\0flag\0"
        body = (struct.pack("<HH", 0, 2) + struct.pack("<HB", 5, 3) + struct.pack("<Bf", 2, 1.5) +
                struct.pack("<Bi", 1, 2) + struct.pack("<BI", 3, 10) + struct.pack("<HB", 12, 0))
        data = b"BINI" + struct.pack("<II", 1, 12 + len(body)) + body + strings
        with tempfile.TemporaryDirectory() as tmp:
            source, target = Path(tmp) / "a", Path(tmp) / "b"
            (source / "c").mkdir(parents=True)
            (source / "c" / "ship.ini").write_bytes(data)
            (source / "note.txt").write_bytes(b"x")
            self.assertEqual(bini_to_text.decode(source, target), 1)
            self.assertEqual((target / "c" / "ship.ini").read_bytes(), b"[Ship]\r\nmass = 1.5, 2, x\r\nflag\r\n\r\n")
            with self.assertRaises(FileExistsError):
                bini_to_text.decode(source, target)

    def test_text_file_passes_through_bini_to_text(self):
        self.assertEqual(runner.bini_to_text(b"[Ship]\r\nname = caf\xe9\r\n"), "[Ship]\r\nname = caf\u00e9\r\n")


if __name__ == "__main__":
    unittest.main()
