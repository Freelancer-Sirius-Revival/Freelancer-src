"""Unit tests for the [expect] checks of the fl_probe runner: event checks, net_blocked.allow
patterns, the network guard result and the checks of FLSpew.txt, character files and user files, on
synthetic events and files."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tools.harnesses.fl_probe import runner


EVENTS = [
    {"event": "launch", "type": "a", "value": "5"},
    {"event": "launch", "type": "b", "value": "0x10"},
    {"event": "launch", "kind": "b", "value": 20, "name": "Li01_Trade_Lane"},
    {"event": "dock", "base": "Li01_01_Base"},
]


def check(key: str, expected: str, events: list | None = None) -> dict:
    [result] = runner.check_expectations(EVENTS if events is None else events, [(key, expected)])
    return result


class CheckExpectationsTest(unittest.TestCase):
    def assert_ok(self, key: str, expected: str, ok: bool = True):
        result = check(key, expected)
        self.assertIs(result["ok"], ok, result)
        return result

    def test_counts(self):
        self.assertEqual(self.assert_ok("launch.min_count", "3")["observed"], 3)
        self.assert_ok("launch.min_count", "4", False)
        self.assert_ok("launch.max_count", "2", False)
        self.assert_ok("launch.b.min_count", "2")  # `type` or `kind` b
        self.assert_ok("launch.b.max_count", "2")
        self.assert_ok("missing.max_count", "0")
        self.assert_ok("missing.min_count", "1", False)
        self.assert_ok("launch.min_count", "many", False)

    def test_first_nth_and_last_event(self):
        self.assert_ok("launch.value", "5")
        self.assert_ok("launch#2.value", "16")  # hex observed, decimal expected
        self.assert_ok("launch#last.value", "20")
        self.assert_ok("launch.b#2.value", "0x14")
        self.assert_ok("launch.b#last.name", "li01_trade_lane")

    def test_missing_events_and_bad_keys(self):
        self.assertEqual(check("launch#4.value", "1")["detail"], "no matching event")
        self.assertEqual(check("missing.value", "1")["detail"], "no matching event")
        self.assertEqual(check("launch", "1")["detail"], "key needs <event>.<field>")
        self.assertEqual(check("launch#0.value", "5")["detail"], "the ordinal after # must be 1 or more, or last")
        self.assertFalse(check("launch#1.5.value", "5")["ok"])

    # An ordinal that is not a number or `last` is reported, not read as `last`.
    def test_unknown_ordinal_is_an_error(self):
        self.assertFalse(check("launch#lsat.value", "20")["ok"])

    def test_comparisons(self):
        self.assert_ok("launch.value", ">= 5")
        self.assert_ok("launch.value", "> 5", False)
        self.assert_ok("launch#2.value", "<0x11")
        self.assert_ok("launch#2.value", "<= 15", False)
        self.assert_ok("dock.base", "> 1", False)  # not a number
        self.assert_ok("launch.value", ">= x", False)

    def test_text_and_wildcards(self):
        self.assert_ok("dock.base", "LI01_01_BASE")
        self.assert_ok("dock.base", "li01_*")
        self.assert_ok("dock.base", "Li01_02*", False)
        self.assert_ok("dock.base", "Li01", False)
        self.assert_ok("dock.base", "[L]i01*", False)  # brackets match themselves
        events = [{"event": "e", "text": "[x] done"}]
        self.assertTrue(check("e.text", "[x]*", events)["ok"])

    def test_blanks_at_the_ends_of_a_text_do_not_count(self):
        events = [{"event": "control", "kind": "empty_row", "text": " "},
                  {"event": "control", "kind": "row", "text": "Water ", "shown": False}]
        self.assertTrue(check("control.empty_row.text", "", events)["ok"])
        self.assertTrue(check("control.row.text", "water", events)["ok"])
        self.assertFalse(check("control.row.text", "", events)["ok"])
        self.assertTrue(check("control.row.shown", "false", events)["ok"])

    def test_results_keep_the_order_of_the_checks(self):
        results = runner.check_expectations(EVENTS, [("dock.base", "x"), ("launch.min_count", "1")])
        self.assertEqual([r["key"] for r in results], ["dock.base", "launch.min_count"])
        self.assertEqual([r["ok"] for r in results], [False, True])


class NetAllowTest(unittest.TestCase):
    def test_split_net_allow(self):
        checks = [("net_blocked.allow", "10.0.0.*, [::1]:*"), ("server.net_blocked.allow", "203.0.113.5:*,"),
                  ("server.launch.min_count", "1"), ("net_blocked.allow", "a")]
        self.assertEqual(runner.split_net_allow(checks), (
            ["10.0.0.*", "[::1]:*", "a"],
            [("server.net_blocked.allow", "203.0.113.5:*,"), ("server.launch.min_count", "1")]))
        self.assertEqual(runner.split_net_allow(checks, "server."), (
            ["203.0.113.5:*"],
            [("net_blocked.allow", "10.0.0.*, [::1]:*"), ("server.launch.min_count", "1"),
             ("net_blocked.allow", "a")]))

    def test_destination_matches(self):
        self.assertTrue(runner.destination_matches("203.0.113.5:2302", "203.0.113.*"))
        self.assertTrue(runner.destination_matches("[::1]:2302", "[::1]:*"))
        self.assertTrue(runner.destination_matches("CRL.Example.com", "crl*"))
        self.assertTrue(runner.destination_matches("10.0.0.1:80", "10.0.0.?:80"))
        self.assertFalse(runner.destination_matches("10.0.0.12:80", "10.0.0.?:80"))
        self.assertFalse(runner.destination_matches("x203.0.113.5", "203.*"))
        self.assertFalse(runner.destination_matches("203x0x113x5", "203.0.113.5"))  # dots are literal

    def test_os_revocation_lookup(self):
        self.assertTrue(runner.is_os_revocation_lookup({"caller": "CryptNet.dll", "dest": "ocsp.example.com:80"}))
        self.assertFalse(runner.is_os_revocation_lookup({"caller": "client.dll", "dest": "ocsp.example.com"}))
        self.assertFalse(runner.is_os_revocation_lookup({"caller": "webio.dll", "dest": "www.example.com"}))


class NetGuardResultTest(unittest.TestCase):
    GUARD = {"event": "net_guard", "ok": True, "hooked": 5}
    OUTSIDE = {"event": "net_blocked", "api": "connect", "dest": "10.0.0.1:2302", "caller": "x.dll"}
    REVOCATION = {"event": "net_blocked", "api": "getaddrinfo", "dest": "crl.example.com", "caller": "cryptnet.dll"}

    def test_logged_attempts(self):
        result = runner.net_guard_result([self.GUARD, self.OUTSIDE, self.REVOCATION, self.OUTSIDE], [])
        self.assertEqual(result["blocked"], 3)
        self.assertEqual(result["hooked"], 5)
        self.assertEqual(result["destinations"], {"connect 10.0.0.1:2302 (x.dll)": 2,
                                                  "getaddrinfo crl.example.com (cryptnet.dll)": 1})
        self.assertEqual(result["unexpected"], ["connect 10.0.0.1:2302 (x.dll)"])
        self.assertFalse(result["ok"])
        allowed = runner.net_guard_result([self.GUARD, self.OUTSIDE, self.REVOCATION], ["10.0.0.*"])
        self.assertEqual(allowed["unexpected"], [])
        self.assertTrue(allowed["ok"])

    def test_summary_counts_and_unlogged_attempts(self):
        summary = {"event": "net_guard_summary", "blocked": 5,
                   "destinations": [dict(self.OUTSIDE, count=3)]}
        result = runner.net_guard_result([self.GUARD, self.OUTSIDE, summary], ["10.0.0.*"])
        self.assertEqual(result["blocked"], 5)
        self.assertEqual(result["destinations"], {"connect 10.0.0.1:2302 (x.dll)": 3})
        self.assertTrue(result["unlogged"])
        self.assertFalse(result["ok"])
        summary["blocked"] = 3
        self.assertTrue(runner.net_guard_result([self.GUARD, summary], ["10.0.0.*"])["ok"])

    def test_guard_not_installed(self):
        for events in ([], [dict(self.GUARD, ok=False)]):
            result = runner.net_guard_result(events, [])
            self.assertFalse(result["installed"])
            self.assertFalse(result["ok"])


class CheckSpewTest(unittest.TestCase):
    CHECKS = [("spew.contains", "loaded [ship]*"), ("spew.lacks", "assert"), ("spew.once", "ready"),
              ("spew.once", "warning")]
    ORDER = [("spew.order", "loaded"), ("spew.order", "warning"), ("spew.order", "warning"),
             ("spew.order", "warning"), ("spew.order", "ready"), ("spew.order", "loaded")]

    def test_patterns(self):
        with tempfile.TemporaryDirectory() as tmp:
            spew = Path(tmp) / "FLSpew.txt"
            spew.write_bytes(b"Loaded [Ship] li_fighter\r\nWARNING: a\r\nwarning: b\r\nserver Ready\r\n")
            results = runner.check_spew(spew, self.CHECKS)
            order = runner.check_spew(spew, self.ORDER)
        self.assertEqual([r["ok"] for r in order], [True, True, True, False, True, False])
        self.assertEqual([r["ok"] for r in results], [True, True, True, False])
        self.assertEqual(results[0]["observed"], "Loaded [Ship] li_fighter")
        self.assertEqual(results[3]["lines"], 2)

    def test_known_warnings(self):
        with tempfile.TemporaryDirectory() as tmp:
            spew = Path(tmp) / "FLSpew.txt"
            spew.write_bytes(b"x.cpp(1) : NOTICE: start\r\nx.cpp(2) : WARNING: joint 5 missing\r\n"
                             b"y.cpp(3) : *** WARNING: camera\r\ny.cpp(4) : ERROR: no file\r\n")
            joints = ("spew.known", "joint * missing")
            some = runner.check_spew(spew, [joints, ("spew.known", "camera"), ("spew.lacks", "assert")])
            every = runner.check_spew(spew, [joints, ("spew.known", "camera"), ("spew.known", "no file")])
            missing = runner.check_spew(Path(tmp) / "none.txt", [joints])
        self.assertEqual([(r["key"], r["ok"]) for r in some], [("spew.known", False), ("spew.lacks", True)])
        self.assertEqual((some[0]["observed"], some[0]["lines"]), ("y.cpp(4) : ERROR: no file", 1))
        self.assertEqual([r["ok"] for r in every + missing], [True, False])

    def test_missing_file_fails_every_check(self):
        with tempfile.TemporaryDirectory() as tmp:
            results = runner.check_spew(Path(tmp) / "FLSpew.txt", self.CHECKS)
        self.assertEqual([r["ok"] for r in results], [False] * 4)
        self.assertEqual({r["observed"] for r in results}, {"no FLSpew.txt"})


class CheckSavedCharacterTest(unittest.TestCase):
    CHECKS = [("money.value", "5"), ("save.contains", "money = 49150"), ("save.lacks", "cargo = *")]

    def test_file_of_the_character(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "Accts" / "MultiPlayer" / runner.server_account_dir_name("account")
            folder.mkdir(parents=True)
            for name, text in (("pilot", "[Player]\r\nmoney = 49150\r\n"),
                               ("other", "[Player]\r\nmoney = 7\r\ncargo = 1, 4, , , 0\r\n")):
                (folder / f"{runner.server_account_dir_name(name)}.fl").write_text(text, encoding="utf-8")
            pilot = runner.check_saved_character(Path(tmp), "pilot", self.CHECKS)
            other = runner.check_saved_character(Path(tmp), "other", self.CHECKS)
            missing = runner.check_saved_character(Path(tmp), "nobody", self.CHECKS)
        self.assertEqual([(r["key"], r["ok"]) for r in pilot], [("save.contains", True), ("save.lacks", True)])
        self.assertEqual([r["ok"] for r in other], [False, False])
        self.assertEqual([(r["ok"], r["observed"]) for r in missing], [(False, "no character file")] * 2)


class CheckUserFilesTest(unittest.TestCase):
    def test_files_of_the_user_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "PerfOptions.ini").write_text("gamma_ramp = 0.50\nenable_rollover = 1.00\n", encoding="utf-8")
            results = runner.check_user_files(Path(tmp), [
                ("user_file.contains", "PerfOptions.ini -> gamma_ramp = 0.5*"),
                ("user_file.lacks", "PerfOptions.ini -> enable_rollover = 1"),
                ("user_file.contains", "UserKeyMap.ini -> key = 76"),
                ("user_file.lacks", "UserKeyMap.ini -> key = 76")])
        self.assertEqual([r["ok"] for r in results], [True, False, False, False])
        self.assertEqual(results[0]["expected"], "PerfOptions.ini -> gamma_ramp = 0.5*")
        self.assertEqual(results[2]["observed"], "no UserKeyMap.ini")

    def test_value_needs_a_file_and_a_pattern(self):
        for value in ("PerfOptions.ini", "-> gamma_ramp", "PerfOptions.ini ->"):
            with self.assertRaises(ValueError):
                runner.parse_user_file_check("user_file.contains", value)


if __name__ == "__main__":
    unittest.main()
