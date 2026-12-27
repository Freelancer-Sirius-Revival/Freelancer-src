"""Tests of the second and third player: the [second_step_N] and [third_step_N] sections, the steps
file, the staged account."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tools.harnesses.fl_probe import runner

FIXTURE = runner.PACKAGE_DIR / "scenarios" / "mpchar" / "li_fighter_li01.fl"

SCENARIO = """
[probe]
multiplayer = true

[step_0]
action = quit

[second_step_10]
action = chat
info = a note
to = fl_probe_pilot
text = hello = there

[second_step_2]
action = login

[third_step_0]
action = login
"""


class SecondStepsTest(unittest.TestCase):
    def parse(self, text: str) -> dict:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "scenario.ini"
            path.write_text(text, encoding="utf-8")
            return runner.parse_scenario(path)

    def test_sections_are_sorted_and_apart_from_the_client_steps(self):
        parsed = self.parse(SCENARIO)
        self.assertEqual([step["action"] for step in parsed["steps"]], ["quit"])
        self.assertEqual([step["action"] for step in parsed["player_steps"]["second"]], ["login", "chat"])
        self.assertEqual(parsed["player_steps"]["second"][1]["text"], "hello = there")
        self.assertEqual(parsed["player_steps"]["third"], [{"action": "login"}])

    def test_scenario_without_sections(self):
        self.assertEqual(self.parse("[step_0]\naction = quit\n")["player_steps"], {"second": [], "third": []})

    def test_steps_file(self):
        text = runner.second_player_steps(self.parse(SCENARIO)["player_steps"]["second"], "Second")
        self.assertEqual(text, "login\nchat\tto=fl_probe_pilot\ttext=hello = there\n")

    def test_select_character_gets_the_default_name(self):
        self.assertEqual(runner.second_player_steps([{"action": "select_character"}], "Second"),
                         "select_character\tname=Second\n")
        self.assertEqual(runner.second_player_steps([{"action": "select_character", "name": "Other"}], "Second"),
                         "select_character\tname=Other\n")

    def test_bad_steps(self):
        for step in ({}, {"action": ""}, {"action": "Log in"}, {"action": "chat", "text": "a\tb"}):
            with self.subTest(step=step), self.assertRaises(ValueError):
                runner.second_player_steps([step], "Second")


class SecondAccountTest(unittest.TestCase):
    def player(self, folder: Path, role: str = "second", **meta: str) -> "runner.SecondPlayer":
        return runner.SecondPlayer(meta, [{"action": "login"}], FIXTURE.parent.parent, folder, "run", 2402,
                                   folder / "server.jsonl", folder / "client.jsonl", role)

    def test_account_is_not_the_clients(self):
        with tempfile.TemporaryDirectory() as folder:
            player = self.player(Path(folder))
            self.assertNotIn(player.account, (runner.mp_account()[0], runner.MP_FIXTURE_ACCOUNT))

    def test_third_player_has_its_own_account_name_and_files(self):
        with tempfile.TemporaryDirectory() as folder:
            second = self.player(Path(folder), third_name="Third")
            third = self.player(Path(folder), "third", third_name="Third")
            self.assertEqual((second.name, third.name), ("fl_probe_second", "Third"))
            self.assertNotEqual(second.account, third.account)
            self.assertNotEqual(second.log_path, third.log_path)

    def test_staged_character_has_its_own_name(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            player = self.player(root, second_character="mpchar/li_fighter_li01.fl", second_name="Second",
                                 second_admin="true")
            player.stage(root)
            account_dir = (runner.mp_user_data_dir(root) / "Accts" / "MultiPlayer"
                           / runner.server_account_dir_name(player.account))
            self.assertEqual({path.name for path in account_dir.iterdir()},
                             {"name", "admin", runner.server_account_dir_name("Second") + ".fl"})
            text = (account_dir / (runner.server_account_dir_name("Second") + ".fl")).read_text(encoding="latin1")
            self.assertEqual(runner.mp_character_name(text), "Second")
            original = FIXTURE.read_text(encoding="latin1").splitlines()
            changed = [(old, new) for old, new in zip(original, text.splitlines(), strict=True) if old != new]
            self.assertEqual(len(changed), 1)

    def test_item_characters(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            runner.stage_mp_item_characters(runner.parse_item_counts("18, 141"), root)
            account_dir = (runner.mp_user_data_dir(root) / "Accts" / "MultiPlayer"
                           / runner.server_account_dir_name(runner.MP_FIXTURE_ACCOUNT))
            times = []
            for name, count in (("Probe_Miner1", 18), ("Probe_Miner2", 141)):
                text = (account_dir / (runner.server_account_dir_name(name) + ".fl")).read_text(encoding="latin1")
                self.assertEqual(runner.mp_character_name(text), name)
                lines = text.splitlines()
                self.assertEqual(sum(line.startswith(("equip = ", "cargo = ")) for line in lines), count)
                times.append(next(line for line in lines if line.startswith("tstamp = ")))
            self.assertGreater(times[0], times[1])
        for value in ("17", "20, 20, 20, 20, 20, 20"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                runner.parse_item_counts(value)

    def test_nothing_is_staged_without_a_character(self):
        with tempfile.TemporaryDirectory() as folder:
            self.player(Path(folder)).stage(Path(folder))
            self.assertEqual(list(Path(folder).iterdir()), [])

    def test_bad_settings(self):
        with tempfile.TemporaryDirectory() as folder:
            for meta in ({"second_name": ""}, {"second_name": "x" * 24}, {"second_admin": "yes"}):
                with self.subTest(meta=meta), self.assertRaises(ValueError):
                    self.player(Path(folder), **meta)
            with self.assertRaises(FileNotFoundError):
                self.player(Path(folder), second_character="mpchar/none.fl")


if __name__ == "__main__":
    unittest.main()
