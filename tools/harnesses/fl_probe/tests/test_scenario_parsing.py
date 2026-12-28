"""Unit tests for the scenario file reader and the freelancer.ini / decomp_extended.ini line editing
of the fl_probe runner."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.harnesses.fl_probe import runner


def write_scenario(folder: Path, name: str, text: str) -> Path:
    path = folder / name
    path.write_text(text, encoding="utf-8")
    return path


class ParseScenarioTest(unittest.TestCase):
    def parse(self, text: str) -> dict:
        with tempfile.TemporaryDirectory() as tmp:
            return runner.parse_scenario(write_scenario(Path(tmp), "s.ini", text))

    def test_probe_settings_steps_and_comments(self):
        parsed = self.parse(
            "; leading comment\n"
            "# hash comment\n"
            "[Probe]\n"
            "Max_Seconds = 120 ; cut here\n"
            "save_file = regress/dock_save.fl\n"
            "char_name = A=B\n"
            "no equals sign\n"
            "[step_10]\n"
            "action = quit\n"
            "[step_2]\n"
            "Action = wait_event\n"
            "event = docked\n"
            "[step_x]\n"
            "action = ignored\n"
            "[other]\n"
            "key = ignored\n")
        self.assertEqual(parsed["probe"], {"max_seconds": "120", "save_file": "regress/dock_save.fl",
                                           "char_name": "A=B"})
        self.assertEqual(parsed["steps"], [
            {"_section": "step_2", "action": "wait_event", "event": "docked"},
            {"_section": "step_10", "action": "quit"},
        ])

    def test_repeatable_probe_keys_keep_their_order(self):
        parsed = self.parse(
            "[probe]\n"
            "stage_file = a.ini -> x/a.ini\n"
            "decomp_extended = [Display] a = 1\n"
            "data_file = d1.ini -> DATA/one.ini\n"
            "exe_file = e.txt -> e.txt\n"
            "resource_dll = t.rc -> Text.dll\n"
            "stage_file = b.ini -> x/b.ini\n"
            "data_insert = i.ini -> two.ini @ [Ship] nickname = li_fighter\n"
            "freelancer_ini = [Developer] run_when_inactive = false\n"
            "FREELANCER_INI_SERVER = [Server] -name\n"
            "decomp_extended = [Display] b = 2\n"
            "data_append = d2.ini -> three.ini\n"
            "data_prepend = d3.ini -> four.ini\n"
            "freelancer_ini_client = [Data] x += y\n"
            "[step_1]\n"
            "action = quit\n")
        self.assertEqual(parsed["stage_files"], ["a.ini -> x/a.ini", "b.ini -> x/b.ini"])
        self.assertEqual(parsed["exe_files"], ["e.txt -> e.txt"])
        self.assertEqual(parsed["resource_dlls"], ["t.rc -> Text.dll"])
        self.assertEqual(parsed["settings_lines"], ["[Display] a = 1", "[Display] b = 2"])
        self.assertEqual(parsed["data_files"], [
            ("data_file", "d1.ini -> DATA/one.ini"),
            ("data_insert", "i.ini -> two.ini @ [Ship] nickname = li_fighter"),
            ("data_append", "d2.ini -> three.ini"),
            ("data_prepend", "d3.ini -> four.ini"),
        ])
        self.assertEqual(parsed["ini_lines"], [
            ("freelancer_ini", "[Developer] run_when_inactive = false"),
            ("freelancer_ini_server", "[Server] -name"),
            ("freelancer_ini_client", "[Data] x += y"),
        ])
        self.assertEqual(parsed["probe"], {})

    def test_value_is_cut_at_the_first_semicolon(self):
        parsed = self.parse("[probe]\nfreelancer_ini = [Developer] option = AMBIENT; 60\n[step_1]\naction = quit\n")
        self.assertEqual(parsed["ini_lines"], [("freelancer_ini", "[Developer] option = AMBIENT")])

    def test_expect_sets(self):
        parsed = self.parse(
            "[step_1]\naction = quit\n"
            "[expect]\nDocked.Min_Count = 1\n"
            "[Expect.After]\nserver.net_blocked.allow = 10.0.0.*\n"
            "[expect.before]\n")
        self.assertEqual(parsed["expect_sets"], {
            "": [("docked.min_count", "1")],
            "after": [("server.net_blocked.allow", "10.0.0.*")],
            "before": [],
        })

    def test_scenario_without_steps_is_an_error(self):
        with self.assertRaises(ValueError):
            self.parse("[probe]\ntier = quick\n[step_x]\naction = quit\n")


class JoinedScenarioTest(unittest.TestCase):
    OTHER = ("[probe]\nmax_seconds = 9\n"
             "[step_0]\naction = wait_event\nevent = start\n"
             "; a comment\n"
             "[step_1]\naction = key_tap\nkey = B\n"
             "[step_3]\naction = wait_event\nevent = middle ; text\nretry_from = 1\n"
             "[step_4]\naction = quit\n")

    def parse(self, probe: str, own: str = "[step_7]\naction = wait\n", other: str = OTHER) -> dict:
        with tempfile.TemporaryDirectory() as tmp:
            write_scenario(Path(tmp), "other.ini", other)
            return runner.parse_scenario(write_scenario(Path(tmp), "s.ini", f"[probe]\n{probe}\n{own}"))

    def steps(self, *args: str) -> list[tuple[str, str]]:
        return [(step["_section"], step["action"]) for step in self.parse(*args)["steps"]]

    def test_steps_before(self):
        parsed = self.parse("steps_before = other.ini, middle")
        self.assertEqual([step["_section"] for step in parsed["steps"]], ["step_0", "step_1", "step_2", "step_3"])
        self.assertEqual(parsed["steps"][2], {"_section": "step_2", "action": "wait_event", "event": "middle",
                                              "retry_from": "1"})
        self.assertEqual(parsed["steps"][3]["action"], "wait")
        self.assertNotIn("max_seconds", parsed["probe"])

    def test_steps_after(self):
        own = "[step_0]\naction = wait\n[step_1]\naction = wait_event\nevent = x\nretry_from = 0\n"
        parsed = self.parse("steps_after = other.ini, START", own)
        self.assertEqual([step["action"] for step in parsed["steps"]],
                         ["wait", "wait_event", "key_tap", "wait_event", "quit"])
        self.assertEqual([step.get("retry_from") for step in parsed["steps"]], [None, "0", None, "2", None])

    def test_both_with_a_range(self):
        self.assertEqual(self.steps("steps_before = other.ini, start\nsteps_after = other.ini, start, middle"),
                         [("step_0", "wait_event"), ("step_1", "wait"), ("step_2", "key_tap"),
                          ("step_3", "wait_event"), ("step_4", "quit")])

    def test_wrong_values(self):
        for value in ("other.ini", "other.ini, nothing", "other.ini, middle, start"):
            with self.assertRaises(ValueError):
                self.parse(f"steps_after = {value}")
        # Step 3 goes back to step 1, which is not part of these steps.
        with self.assertRaises(ValueError):
            self.parse("steps_after = other.ini, start",
                       "[step_0]\naction = wait\n", self.OTHER.replace("retry_from = 1", "retry_from = 0"))
        with self.assertRaises(ValueError):
            self.parse("steps_after = other.ini, start",
                       "[step_0]\naction = quit\n", self.OTHER.replace("max_seconds = 9", "steps_after = a.ini, b"))


class ParseIniLineTest(unittest.TestCase):
    def test_operations(self):
        self.assertEqual(runner.parse_ini_line(" [Developer] run_when_inactive = true "),
                         ("set", "Developer", "run_when_inactive", "true"))
        self.assertEqual(runner.parse_ini_line("[Developer] option += AMBIENT, 60"),
                         ("add", "Developer", "option", "AMBIENT, 60"))
        self.assertEqual(runner.parse_ini_line("[ Startup ] - movie_file"),
                         ("remove", "Startup", "movie_file", ""))
        self.assertEqual(runner.parse_ini_line("[Data] path = a=b"), ("set", "Data", "path", "a=b"))
        self.assertEqual(runner.parse_ini_line("[Data] key ="), ("set", "Data", "key", ""))

    def test_malformed_lines(self):
        for spec in ("Developer] a = 1", "[Developer a = 1", "[] a = 1", "[Developer]", "[Developer] a"):
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                runner.parse_ini_line(spec)


class ApplyIniLinesTest(unittest.TestCase):
    BASE = "[A]\nk = 1\nx = 2\n;k = commented\nk = 3\n\n[B]\nk = 9\n"

    def apply(self, *specs: str, text: str | None = None) -> list[str]:
        out = runner.apply_ini_lines(self.BASE if text is None else text, list(specs))
        self.assertTrue(out.endswith("\r\n"))
        return out[:-2].split("\r\n")

    def test_set_replaces_every_line_of_the_key_at_the_first(self):
        self.assertEqual(self.apply("[a] K = 5"),
                         ["[A]", "K = 5", "x = 2", ";k = commented", "", "[B]", "k = 9"])

    def test_set_of_a_new_key_goes_to_the_end_of_the_section(self):
        self.assertEqual(self.apply("[A] y = 4"),
                         ["[A]", "k = 1", "x = 2", ";k = commented", "k = 3", "y = 4", "", "[B]", "k = 9"])

    def test_set_in_the_last_section(self):
        self.assertEqual(self.apply("[B] y = 4"),
                         ["[A]", "k = 1", "x = 2", ";k = commented", "k = 3", "", "[B]", "k = 9", "y = 4"])

    def test_add_keeps_the_existing_lines(self):
        self.assertEqual(self.apply("[A] k += 7"),
                         ["[A]", "k = 1", "x = 2", ";k = commented", "k = 3", "k = 7", "", "[B]", "k = 9"])

    def test_remove_drops_the_lines_of_the_key_and_keeps_comments(self):
        self.assertEqual(self.apply("[A] -k"), ["[A]", "x = 2", ";k = commented", "", "[B]", "k = 9"])

    def test_missing_section(self):
        self.assertEqual(self.apply("[C] z = 1"),
                         ["[A]", "k = 1", "x = 2", ";k = commented", "k = 3", "", "[B]", "k = 9", "", "[C]", "z = 1"])
        self.assertEqual(self.apply("[C] -z"), self.BASE.rstrip("\n").split("\n"))

    def test_repeated_section_set_removes_the_key_in_every_copy(self):
        text = "[A]\nk = 1\n[B]\n[A]\nk = 2\n"
        self.assertEqual(self.apply("[A] k = 3", text=text), ["[A]", "k = 3", "[B]", "[A]"])

    def test_specs_apply_in_order(self):
        self.assertEqual(self.apply("[B] k = 1", "[B] k += 2", "[B] -x", text="[B]\nx = 0\n"),
                         ["[B]", "k = 1", "k = 2"])


class PatchStagedIniTest(unittest.TestCase):
    def test_freelancer_ini(self):
        text = ("[Startup]\nmovie_file = intro1.wmv\n;movie_file = old.wmv\n"
                "[ListServer]\n; hostname = fl.example.com\nhostname = 203.0.113.5\n"
                "[Login]\nname = Someone\n[Data]\nuniverse = x\n")
        out = runner.patch_freelancer_ini(text, "fl_probe_pilot").split("\r\n")
        self.assertEqual(out, [
            "[Startup]", "; movie_file = intro1.wmv", ";movie_file = old.wmv",
            "[ListServer]", "hostname = 127.0.0.1", "port = 2300",
            "[Data]", "universe = x",
            "", "[Login]", "name = SinglePlayer", "char = fl_probe_pilot",
            "", "[Developer]", "run_when_inactive = true", "allow_multiple_instances = true", ""])

    def test_freelancer_ini_keeps_intro_movies_and_sets_developer_key(self):
        text = "[Startup]\nmovie_file = intro1.wmv\n[Developer]\nrun_when_inactive = false\n"
        out = runner.patch_freelancer_ini(text, None, intro_movies=True).split("\r\n")
        self.assertEqual(out, ["[Startup]", "movie_file = intro1.wmv", "[Developer]", "run_when_inactive = true",
                               "allow_multiple_instances = true", ""])

    def test_freelancer_ini_keeps_first_intro_movie(self):
        text = "[Startup]\n;movie_file = old.wmv\nmovie_file = intro1.wmv\nmovie_file = intro2.wmv\n"
        out = runner.patch_freelancer_ini(text, None, intro_movies="first").split("\r\n")
        self.assertEqual(out[:4], ["[Startup]", ";movie_file = old.wmv", "movie_file = intro1.wmv",
                                   "; movie_file = intro2.wmv"])

    def test_dacom_ini(self):
        text = "[Libraries]\nfoo.dll\n; comment\n\n[RenderPipeline]\nLOCKABLE_BACKBUFFER = false\nOther = 1\n"
        self.assertEqual(runner.patch_dacom_ini(text).split("\r\n"), [
            "[Libraries]", "foo.dll", "fl_probe.dll", "; comment", "",
            "[RenderPipeline]", "LOCKABLE_BACKBUFFER = true", "Other = 1", ""])
        self.assertEqual(runner.patch_dacom_ini(text, lockable=False).split("\r\n"), [
            "[Libraries]", "foo.dll", "fl_probe.dll", "; comment", "",
            "[RenderPipeline]", "Other = 1", ""])

    def test_dacom_ini_adds_missing_lines_once(self):
        text = "[Libraries]\nFL_PROBE.DLL\n[RenderPipeline]\nOther = 1"
        self.assertEqual(runner.patch_dacom_ini(text).split("\r\n"), [
            "[Libraries]", "FL_PROBE.DLL", "[RenderPipeline]", "Other = 1", "LOCKABLE_BACKBUFFER = true", ""])


class SettingsLineTest(unittest.TestCase):
    def test_parse_settings_line(self):
        self.assertEqual(runner.parse_settings_line(" [Display] max_fps = 120 "), ("Display", "max_fps", "120"))
        self.assertEqual(runner.parse_settings_line("[Display] name = a b = c"), ("Display", "name", "a b = c"))
        for spec in ("Display max_fps = 1", "[Display] max fps = 1", "[Display] max_fps"):
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                runner.parse_settings_line(spec)

    def test_settings_file_names(self):
        self.assertEqual(runner.settings_file_names([]), ["decomp_extended.ini"])
        self.assertEqual(runner.settings_file_names([
            ("freelancer_ini", "[Developer] a = 1"),
            ("freelancer_ini", " [data] DECOMP_EXTENDED = other.ini "),
        ]), ["other.ini"])
        self.assertEqual(runner.settings_file_names([
            ("freelancer_ini_client", "[Data] decomp_extended = client.ini"),
        ]), ["client.ini", "decomp_extended.ini"])
        self.assertEqual(runner.settings_file_names([
            ("freelancer_ini_server", "[Data] decomp_extended = server.ini"),
            ("freelancer_ini_client", "[Data] decomp_extended = none"),
        ]), ["server.ini"])

    def test_command_line_setting_replaces_the_scenario_line(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(runner, "STAGING_DIR", Path(tmp)):
            self.assertEqual(runner.resolve_settings_file([], [], [], []), [])
            [(src, dst)] = runner.resolve_settings_file(
                ["[Display] a = 1", "[Display] b = 2", "[Audio] c = 3"], ["[Display] A = 9"],
                [("freelancer_ini", "[Data] decomp_extended = mine.ini")], [])
            self.assertEqual(dst, (Path(tmp) / "bin" / "mine.ini").resolve())
            self.assertEqual(src.parent, Path(tmp))
            lines = src.read_bytes().decode("latin1").split("\r\n")
            self.assertEqual(lines[1:], ["[Display]", "A = 9", "b = 2", "[Audio]", "c = 3", ""])

    def test_settings_file_and_exe_file_of_the_same_name(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(runner, "STAGING_DIR", Path(tmp)):
            exe = [(Path(tmp) / "x.ini", (Path(tmp) / "bin" / "decomp_extended.ini").resolve())]
            with self.assertRaises(ValueError):
                runner.resolve_settings_file(["[Display] a = 1"], [], [], exe)


class StagedPathTest(unittest.TestCase):
    def test_stage_and_exe_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            staging = folder / "staging"
            scenario = write_scenario(folder, "s.ini", "")
            (folder / "src.txt").write_text("x", encoding="utf-8")
            with mock.patch.object(runner, "STAGING_DIR", staging):
                self.assertEqual(runner.resolve_stage_files(scenario, ["src.txt -> sub\\a.ini"]),
                                 [((folder / "src.txt").resolve(), (staging / "sub" / "a.ini").resolve())])
                self.assertEqual(runner.resolve_exe_files(scenario, ["src.txt -> notes.txt"]),
                                 [((folder / "src.txt").resolve(), staging.resolve() / "bin" / "notes.txt")])
                self.assertEqual(runner.resolve_exe_files(scenario, ["src.txt -> fl_probe_x_client.dll"]),
                                 [((folder / "src.txt").resolve(),
                                   staging.resolve() / "bin" / "fl_probe_x_client.dll")])
                self.assertEqual(runner.resolve_exe_files(scenario, ["src.txt -> config/mark.json"]),
                                 [((folder / "src.txt").resolve(),
                                   staging.resolve() / "bin" / "config" / "mark.json")])
                self.assertEqual(runner.resolve_exe_files(scenario, ["src.txt -> config/restarts/a.fl"]),
                                 [((folder / "src.txt").resolve(),
                                   staging.resolve() / "bin" / "config" / "restarts" / "a.fl")])
                for entry in ("src.txt", "src.txt -> ../a.ini", "src.txt -> DATA/a.ini", "src.txt -> bin/a.ini",
                              "src.txt -> EXE/a.ini"):
                    with self.subTest(entry=entry), self.assertRaises(ValueError):
                        runner.resolve_stage_files(scenario, [entry])
                for entry in ("src.txt -> sub/a.txt", "src.txt -> a.dll", "src.txt -> Freelancer.ini",
                              "src.txt -> dacom.ini", "src.txt -> x.exe", "src.txt -> config/a.dll",
                              "src.txt -> config/../a.json"):
                    with self.subTest(entry=entry), self.assertRaises(ValueError):
                        runner.resolve_exe_files(scenario, [entry])
                with self.assertRaises(FileNotFoundError):
                    runner.resolve_stage_files(scenario, ["missing.txt -> a.ini"])


class ResourceDllTest(unittest.TestCase):
    def test_place_and_refused_entries(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            scenario = write_scenario(folder, "s.ini", "")
            (folder / "text.rc").write_text("", encoding="utf-8")
            (folder / "text.txt").write_text("", encoding="utf-8")
            (folder / "bin").mkdir()
            (folder / "bin" / "InfoCards.dll").write_bytes(b"")
            built = folder / "text.dll"
            with mock.patch.object(runner, "STAGING_DIR", folder / "staging"), \
                    mock.patch.object(runner, "build_resource_dll", return_value=built):
                self.assertEqual(
                    runner.resolve_resource_dlls(scenario, ["text.rc -> ModText.dll"], folder / "bin"),
                    [(built, (folder / "staging" / "bin").resolve() / "ModText.dll")])
                for entry in ("text.rc", "text.rc -> sub/a.dll", "text.rc -> a.exe", "text.txt -> a.dll",
                              "text.rc -> InfoCards.dll"):
                    with self.subTest(entry=entry), self.assertRaises(ValueError):
                        runner.resolve_resource_dlls(scenario, [entry], folder / "bin")
                with self.assertRaises(FileNotFoundError):
                    runner.resolve_resource_dlls(scenario, ["missing.rc -> a.dll"], folder / "bin")


class OutsideHostsTest(unittest.TestCase):
    def test_find_outside_hosts(self):
        text = ("hostname = 127.0.0.1\n"
                "; server = fl.example.com\n"
                "ip = 10.0.0.5\n"
                "value = 999.1.1.1\n"
                "url = localhost\n")
        self.assertEqual(runner.find_outside_hosts(text), [
            "line 2: server = fl.example.com",
            "line 2: fl.example.com",
            "line 3: 10.0.0.5",
            "line 3: ip = 10.0.0.5",
        ])
        self.assertEqual(runner.find_outside_hosts("ip = 10.0.0.5\n", {"10.0.0.5"}), [])
        # The [Plugins] keys of decomp_extended.ini name plugins.
        self.assertEqual(runner.find_outside_hosts("[Plugins]\nserver = fl_probe_sample\n"
                                                   "[Net]\nserver = other\n"),
                         ["line 4: server = other"])

    def test_loopback_names(self):
        for name in ("localhost", "LOCALHOST.", "::1", "[::1]", "127.0.0.1", "127.255.1.2"):
            self.assertTrue(runner.is_loopback_name(name), name)
        for name in ("128.0.0.1", "10.0.0.1", "example.com", "1127.0.0.1"):
            self.assertFalse(runner.is_loopback_name(name), name)


class MpAccountTest(unittest.TestCase):
    def test_parse_mp_admin(self):
        self.assertFalse(runner.parse_mp_admin({}, True))
        self.assertFalse(runner.parse_mp_admin({"mp_admin": " False "}, False))
        self.assertTrue(runner.parse_mp_admin({"mp_admin": "TRUE"}, True))
        for meta, multiplayer in (({"mp_admin": "yes"}, True), ({"mp_admin": "true"}, False),
                                  ({"mp_admin": "true", "original_server": "references/x"}, True)):
            with self.subTest(meta=meta, multiplayer=multiplayer), self.assertRaises(ValueError):
                runner.parse_mp_admin(meta, multiplayer)

    def account_root(self, user_dir: Path) -> Path:
        return runner.mp_user_data_dir(user_dir) / "Accts" / "MultiPlayer"

    def test_admin_marker_in_the_staged_account_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            user_dir = Path(tmp)
            marker = runner.stage_mp_admin(user_dir)
            account_dir = self.account_root(user_dir) / runner.server_account_dir_name(runner.MP_FIXTURE_ACCOUNT)
            self.assertEqual(marker, account_dir / "admin")
            self.assertEqual(marker.read_bytes(), b"")
            self.assertTrue((self.account_root(user_dir) / "accounts.cfg").is_file())
            name = (account_dir / "name").read_bytes()
            self.assertEqual("".join(chr(int.from_bytes(name[i:i + 2], "little") ^ runner.MP_ACCOUNT_NAME_KEY)
                                     for i in range(0, len(name), 2)), runner.MP_FIXTURE_ACCOUNT)

    def test_character_and_admin_share_the_account_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            user_dir = Path(tmp) / "user"
            character = runner.MP_FIXTURE_DIR / "li_fighter_li01.fl"
            target = runner.stage_mp_character(character, user_dir)
            marker = runner.stage_mp_admin(user_dir)
            self.assertEqual(target.parent, marker.parent)
            self.assertEqual(sorted(p.name for p in marker.parent.iterdir()), sorted(["admin", "name", target.name]))
            self.assertEqual(target.read_bytes(), character.read_bytes())

    def test_default_user_folder_is_the_staged_server_folder(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(runner, "MP_SERVER_USER_DIR", Path(tmp)):
            self.assertTrue(runner.stage_mp_admin().is_relative_to(Path(tmp)))


class TestPluginStagingTest(unittest.TestCase):
    def test_test_plugin_places(self):
        built = Path("C:/build/fl_probe_sample.dll")
        with mock.patch.object(runner, "build_test_plugin", return_value=built):
            staged = runner.resolve_test_plugins(["sample", "sample -> plugins/fl_probe_x.dll"])
            self.assertEqual([dst.name for _, dst in staged], ["fl_probe_sample.dll", "fl_probe_x.dll"])
            self.assertEqual(staged[1][1].parent.name, "plugins")
            for entry in ("sample -> ../fl_probe_x.dll", "sample -> plugins/x.dll", "sample -> C:/fl_probe_x.dll"):
                with self.subTest(entry=entry), self.assertRaises(ValueError):
                    runner.resolve_test_plugins([entry])

    def test_stage_plugin_folder(self):
        with tempfile.TemporaryDirectory() as temp:
            repo_bin = Path(temp, "bin")
            staging_bin = Path(temp, "staged")
            (repo_bin / "plugins").mkdir(parents=True)
            (repo_bin / "plugins" / "afk.dll").write_bytes(b"dll")
            (repo_bin / "plugins" / "afk.pdb").write_bytes(b"pdb")
            (staging_bin / "plugins").mkdir(parents=True)
            (staging_bin / "plugins" / "old.dll").write_bytes(b"old")
            (staging_bin / "plugins" / "notes.txt").write_bytes(b"txt")
            (staging_bin / "config").mkdir()
            (staging_bin / "config" / "afk.json").write_bytes(b"{}")
            runner.stage_plugin_folder(repo_bin, staging_bin)
            self.assertEqual(sorted(entry.name for entry in (staging_bin / "plugins").iterdir()),
                             ["afk.dll", "afk.pdb", "notes.txt"])
            self.assertFalse((staging_bin / "config").exists())


if __name__ == "__main__":
    unittest.main()
