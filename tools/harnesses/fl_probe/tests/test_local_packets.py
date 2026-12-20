"""Unit tests for the single player packet trace (local_packets.py): reading `local_packet` lines
and comparing two traces, on inline sample lines."""

from __future__ import annotations

import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

from tools.harnesses.fl_probe import local_packets, runner


LOGIN = ('{"f":2,"t":0.0483,"event":"local_packet","dir":"to_server","ch":3,"op":1,'
         '"type":"CClientLoginPacket","fields":{"Wire":{"AccountName":"SinglePlayer","Password":"",'
         '"CreateFlag":0}}}')
CONNECT = ('{"f":2,"t":0.0483,"event":"local_packet","dir":"to_client","ch":2,"op":1,'
           '"type":"CServerConnectResponsePacket","fields":{"Wire":{"ClientID":1}}}')
LAUNCH = ('{"f":4,"t":0.0817,"event":"local_packet","dir":"to_client","ch":2,"op":7,'
          '"type":"CServerLaunchPacket","fields":{"Wire":{"ShipID":11,"Position":'
          '{"x":-33000.1289,"y":152.52243,"z":-26800.7324}}}}')
STATE = '{"f":3,"t":0.0650,"event":"state","rand":12,"objs":[]}'


def packets(*lines: str) -> list[dict]:
    return local_packets.parse_local_packets(lines)


def changed(line: str, **values) -> str:
    event = json.loads(line)
    event.update(values)
    return json.dumps(event)


class ParseTest(unittest.TestCase):
    def test_only_local_packet_lines(self):
        parsed = packets(CONNECT, "", STATE, LOGIN)
        self.assertEqual([p["type"] for p in parsed], ["CServerConnectResponsePacket", "CClientLoginPacket"])
        self.assertEqual(parsed[1]["fields"]["Wire"]["AccountName"], "SinglePlayer")

    def test_kind_and_counts(self):
        self.assertEqual(local_packets.packet_kind(json.loads(LOGIN)), "to_server 0x30001")
        self.assertEqual(local_packets.packet_counts(packets(CONNECT, LOGIN, CONNECT)),
                         {"to_client 0x20001": 2, "to_server 0x30001": 1})

    def test_save_and_read_baseline(self):
        with tempfile.TemporaryDirectory() as folder:
            trace = Path(folder) / "run.trace.jsonl"
            trace.write_text("\n".join([STATE, CONNECT, LOGIN]) + "\n", encoding="utf-8")
            baseline = Path(folder) / "baseline" / "run.jsonl"
            self.assertEqual(local_packets.save_local_packets(trace, baseline), 2)
            self.assertEqual(local_packets.read_local_packets(baseline), packets(CONNECT, LOGIN))


class CompareTest(unittest.TestCase):
    def test_same(self):
        cmp = local_packets.compare_local_packets(packets(CONNECT, LOGIN), packets(CONNECT, LOGIN))
        self.assertTrue(cmp["same"])
        self.assertEqual(local_packets.format_local_packet_comparison(cmp), "local packets: same (2 / 2 packets)")

    def test_game_time_is_not_compared(self):
        cmp = local_packets.compare_local_packets(packets(LOGIN), packets(changed(LOGIN, t=9.5)))
        self.assertTrue(cmp["same"])

    def test_frame_is_compared_unless_left_out(self):
        later = changed(LOGIN, f=3)
        cmp = local_packets.compare_local_packets(packets(LOGIN), packets(later))
        self.assertFalse(cmp["same"])
        self.assertEqual(cmp["detail"], "packet 1: to_server 0x30001, .f differs")
        self.assertTrue(local_packets.compare_local_packets(packets(LOGIN), packets(later), frames=False)["same"])

    def test_first_different_field(self):
        moved = LAUNCH.replace("152.52243", "152.52244")
        cmp = local_packets.compare_local_packets(packets(CONNECT, LAUNCH), packets(CONNECT, moved))
        self.assertFalse(cmp["same"])
        self.assertEqual(cmp["index"], 1)
        self.assertEqual(cmp["detail"], "packet 2: to_client 0x20007, .fields.Wire.Position.y differs")
        self.assertEqual(cmp["count_diffs"], [])
        text = local_packets.format_local_packet_comparison(cmp)
        self.assertIn("local packets: differ (2 / 2 packets): packet 2: to_client 0x20007, "
                      ".fields.Wire.Position.y differs", text)
        self.assertIn("152.52244", text)

    def test_values_only_ignores_class_and_member_names(self):
        renamed = LAUNCH.replace('"CServerLaunchPacket"', '"CLocalPacket<131079,PayloadServerLaunch>"')
        renamed = renamed.replace('"ShipID"', '"ShipId"').replace('"Wire"', '"Payload"')
        self.assertFalse(local_packets.compare_local_packets(packets(LAUNCH), packets(renamed))["same"])
        cmp = local_packets.compare_local_packets(packets(LAUNCH), packets(renamed), values_only=True)
        self.assertTrue(cmp["same"])
        self.assertEqual(local_packets.format_local_packet_comparison(cmp),
                         "local packets: same (1 / 1 packets, values only)")

    def test_values_only_still_compares_values_and_order(self):
        moved = LAUNCH.replace("152.52243", "152.52244")
        cmp = local_packets.compare_local_packets(packets(LAUNCH), packets(moved), values_only=True)
        self.assertFalse(cmp["same"])
        self.assertEqual(cmp["detail"], "packet 1: to_client 0x20007, .fields[2] differs")
        swapped = LAUNCH.replace('"x":-33000.1289,"y":152.52243', '"x":152.52243,"y":-33000.1289')
        self.assertFalse(local_packets.compare_local_packets(packets(LAUNCH), packets(swapped),
                                                             values_only=True)["same"])

    def test_missing_packet(self):
        cmp = local_packets.compare_local_packets(packets(CONNECT, LOGIN, LAUNCH), packets(CONNECT, LAUNCH))
        self.assertFalse(cmp["same"])
        self.assertEqual(cmp["detail"], "packet 2: to_server 0x30001 / to_client 0x20007")
        self.assertEqual(cmp["count_diffs"], [("to_server 0x30001", 1, 0)])
        self.assertIn("  to_server 0x30001: 1 / 0", local_packets.format_local_packet_comparison(cmp))

    def test_one_run_ends_early(self):
        cmp = local_packets.compare_local_packets(packets(CONNECT), packets(CONNECT, LOGIN))
        self.assertFalse(cmp["same"])
        self.assertEqual(cmp["detail"], "A ends after 1 packets")
        self.assertIsNone(cmp["a_packet"])
        self.assertEqual(cmp["b_packet"]["type"], "CClientLoginPacket")

    def test_list_length_and_value_types(self):
        a = changed(CONNECT, fields={"Wire": {"IDs": [1, 2]}})
        b = changed(CONNECT, fields={"Wire": {"IDs": [1, 2, 3]}})
        cmp = local_packets.compare_local_packets(packets(a), packets(b))
        self.assertEqual(cmp["detail"], "packet 1: to_client 0x20001, .fields.Wire.IDs[2] (length 2 / 3) differs")
        null = changed(CONNECT, fields={"Wire": {"Name": None}})
        text = changed(CONNECT, fields={"Wire": {"Name": "ptr"}})
        self.assertEqual(local_packets.compare_local_packets(packets(null), packets(text))["detail"],
                         "packet 1: to_client 0x20001, .fields.Wire.Name differs")


class RunnerTest(unittest.TestCase):
    """compare_runs and compare-traces report the local packets of single player traces."""

    def write(self, folder: str, name: str, *lines: str) -> Path:
        path = Path(folder) / name
        path.write_text("\n".join(lines) + "\n", encoding="utf-8")
        return path

    def test_compare_runs_adds_the_packet_report(self):
        with tempfile.TemporaryDirectory() as folder:
            a = self.write(folder, "a.jsonl", STATE, CONNECT, LOGIN)
            b = self.write(folder, "b.jsonl", STATE, CONNECT, LOGIN)
            c = self.write(folder, "c.jsonl", STATE, CONNECT, changed(LOGIN, op=2))
            run = lambda path: {"trace": {"path": str(path)}}
            same, text = runner.compare_runs(run(a), run(b), None, set(), set())
            self.assertTrue(same)
            self.assertIn("local packets: same (2 / 2 packets)", text)
            same, text = runner.compare_runs(run(a), run(c), None, set(), set())
            self.assertFalse(same)
            self.assertIn("local packets: differ (2 / 2 packets): packet 2: to_server 0x30001 / to_server 0x30002", text)
            same, text = runner.compare_runs(run(a), run(c), None, {"local_packet"}, set())
            self.assertTrue(same)
            self.assertNotIn("local packets", text)

    def test_compare_local_packets_command(self):
        with tempfile.TemporaryDirectory() as folder:
            a = self.write(folder, "a.jsonl", STATE, CONNECT, LOGIN)
            b = self.write(folder, "b.jsonl", CONNECT, LOGIN)
            empty = self.write(folder, "empty.jsonl", STATE)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(runner.main(["compare-local-packets", str(a), str(b)]), 0)
                self.assertEqual(runner.main(["compare-local-packets", str(a), str(empty)]), 1)
                self.assertEqual(runner.main(["compare-local-packets", str(empty), str(empty)]), 1)
            self.assertIn("local packets: differ (2 / 0 packets): B ends after 0 packets", out.getvalue())
            self.assertIn("neither file has local_packet lines", out.getvalue())


if __name__ == "__main__":
    unittest.main()
