"""Unit tests for the test tiers of the fl_probe runner (`pass <tier> --list`): which scenarios a
pass selects and in which order, on a folder of small scenario files and on the real folder."""

from __future__ import annotations

import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.harnesses.fl_probe import runner


SCENARIOS = {
    "a_quick": "quick",
    "b_crash": "crash",
    "c_mp": "mp",
    "d_settings_mp": "Settings, mp",
    "e_missions": "missions",
    "f_full": "full",
    "g_guide": "guide",
    "h_compat": "compat",
    "i_engine": "engine",
    "j_guide_crash": "guide, crash",
    "k_none": "",
    "m_measure": "measure",
    "n_smoke_missions": "missions, smoke",
    "o_smoke": "smoke",
    "p_story": "story",
    "p_story_paths": "story_paths",
    "p_menus": "menus",
    "q_menus_mp": "menus_mp",
    "q_release": "release",
    "r_not_in_full": "settings\nin_full = false",
}


class SelectPassTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        folder = Path(tmp.name)
        for name, tiers in SCENARIOS.items():
            tier_line = f"tier = {tiers}\n" if tiers else ""
            (folder / f"{name}.ini").write_text(f"[probe]\n{tier_line}[step_1]\naction = quit\n", encoding="utf-8")
        # A tier in a file without steps does not count.
        (folder / "l_no_steps.ini").write_text("[probe]\ntier = quick\n", encoding="utf-8")
        (folder / "notes.txt").write_text("[probe]\ntier = quick\n[step_1]\n", encoding="utf-8")
        patcher = mock.patch.object(runner, "SCENARIO_DIR", folder)
        patcher.start()
        self.addCleanup(patcher.stop)

    def select(self, *names: str) -> list[str]:
        return [path.stem for path in runner.select_pass_scenarios(list(names))]

    def test_scenario_tiers(self):
        self.assertEqual(runner.scenario_tiers(runner.SCENARIO_DIR / "d_settings_mp.ini"), ["settings", "mp"])
        self.assertEqual(runner.scenario_tiers(runner.SCENARIO_DIR / "k_none.ini"), [])
        self.assertEqual(runner.scenario_tiers(runner.SCENARIO_DIR / "l_no_steps.ini"), [])

    def test_quick(self):
        self.assertEqual(self.select("quick"), ["a_quick"])

    def test_area_runs_the_quick_pass_first(self):
        self.assertEqual(self.select("crash"), ["a_quick", "b_crash", "j_guide_crash"])
        self.assertEqual(self.select("settings"), ["a_quick", "d_settings_mp", "r_not_in_full"])

    def test_areas_in_their_order(self):
        self.assertEqual(self.select("mp", "crash"), ["a_quick", "b_crash", "j_guide_crash", "c_mp", "d_settings_mp"])
        self.assertEqual(self.select("mp", "settings"), ["a_quick", "d_settings_mp", "r_not_in_full", "c_mp"])

    def test_full_runs_engine_and_excludes_scenarios_of_story_menus_mp_compat_release_guide_measure_and_smoke_only(self):
        self.assertEqual(self.select("full"),
                         ["a_quick", "b_crash", "j_guide_crash", "e_missions", "n_smoke_missions",
                          "d_settings_mp", "p_menus", "c_mp", "f_full", "i_engine"])

    def test_scenario_left_out_of_full(self):
        self.assertNotIn("r_not_in_full", self.select("full"))
        self.assertNotIn("r_not_in_full", self.select("full", "crash"))
        self.assertIn("r_not_in_full", self.select("full", "settings"))

    def test_smoke_runs_the_quick_pass_first(self):
        self.assertEqual(self.select("smoke"), ["a_quick", "n_smoke_missions", "o_smoke"])
        self.assertEqual(self.select("missions"), ["a_quick", "e_missions", "n_smoke_missions"])

    def test_own_passes(self):
        self.assertEqual(self.select("guide"), ["g_guide", "j_guide_crash"])
        self.assertEqual(self.select("engine", "compat"), ["i_engine", "h_compat"])
        self.assertEqual(self.select("measure"), ["m_measure"])
        self.assertEqual(self.select("release"), ["q_release"])
        self.assertEqual(self.select("story"), ["p_story"])
        self.assertEqual(self.select("story_paths"), ["p_story_paths"])
        self.assertEqual(self.select("menus_mp", "menus"), ["a_quick", "p_menus", "q_menus_mp"])
        self.assertEqual(self.select("guide", "full")[-3:], ["f_full", "i_engine", "g_guide"])

    def test_unknown_pass(self):
        with self.assertRaises(ValueError):
            self.select("quick", "nightly")

    def test_list_command(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(runner.main(["pass", "settings", "quick", "--list"]), 0)
        self.assertEqual(out.getvalue().splitlines(), ["a_quick: quick", "d_settings_mp: settings, mp", "r_not_in_full: settings"])


class RealScenarioFolderTest(unittest.TestCase):
    def test_tiers_of_the_real_folder(self):
        tiers = {path: runner.scenario_tiers(path) for path in sorted(runner.SCENARIO_DIR.glob("*.ini"))}
        known = set(runner.PASS_NAMES)
        for path, names in tiers.items():
            self.assertLessEqual(set(names), known, path.name)

        quick = runner.select_pass_scenarios(["quick"])
        self.assertTrue(quick)
        self.assertTrue(all("quick" in tiers[path] for path in quick))

        full = runner.select_pass_scenarios(["full"])
        self.assertEqual(full[:len(quick)], quick)
        expected = {path for path, names in tiers.items() if set(names) - set(runner.FULL_EXCLUDED)
                    and not runner.left_out_of_full(path)}
        self.assertEqual(set(full), expected)
        self.assertEqual(len(full), len(expected))
        # Grouped by the first pass of PASS_AREAS order that selects each scenario.
        # The engine scenarios come with the scenarios of the full tier.
        order = ["quick", *runner.PASS_AREAS, "full"]
        groups = [min(order.index("full" if t == "engine" else t) for t in tiers[path]
                      if t in order or t == "engine") for path in full]
        self.assertEqual(groups, sorted(groups))

        guide = runner.select_pass_scenarios(["guide"])
        self.assertEqual(guide, sorted(guide))
        self.assertTrue(all("guide" in tiers[path] for path in guide))


if __name__ == "__main__":
    unittest.main()
