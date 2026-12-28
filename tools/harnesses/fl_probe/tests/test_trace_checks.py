"""Unit tests for the [expect] checks trace.formation and trace.path on a synthetic trace."""

from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from tools.harnesses.fl_probe import trace_checks


def ship(ship_id: int, pos: list[float], yaw: float = 0.0) -> dict:
    return {"id": ship_id, "pos": pos, "rot": [0.0, yaw, 0.0]}


# A leader that flies towards -x (yaw 90: its back axis is +x) with a wingman 40 m left of and
# 10 m behind it, and the player far away.
STATES = [[ship(1, [0, 0, 9000]), ship(2, [1000 - 500 * n, 0, 0], 90), ship(3, [1010 - 500 * n, 0, 40], 90)]
          for n in range(5)]


class TraceChecksTest(unittest.TestCase):
    def check(self, key: str, value: str, states: list | None = None) -> dict:
        with tempfile.TemporaryDirectory() as folder:
            trace = Path(folder) / "run.trace.jsonl"
            lines = [{"event": "player", "ship": 1}]
            lines += [{"event": "state", "objs": objs} for objs in (STATES if states is None else states)]
            trace.write_text("\n".join(json.dumps(line) for line in lines), encoding="utf-8")
            [result] = trace_checks.check_trace(trace, [(key, value)])
            return result

    def test_formation(self):
        self.assertTrue(self.check("trace.formation", "5, -40 0 10")["ok"])
        self.assertFalse(self.check("trace.formation", "5, 40 0 10")["ok"])
        self.assertFalse(self.check("trace.formation", "5, -40 0 10, 40 0 10")["ok"])
        self.assertFalse(self.check("trace.formation", "5, -40 0 10", [])["ok"])

    def test_path(self):
        self.assertTrue(self.check("trace.path", "50, 1900, 2000 0 0, -2000 0 0")["ok"])
        self.assertFalse(self.check("trace.path", "30, 1900, 2000 0 0, -2000 0 0")["ok"])  # the wingman
        self.assertFalse(self.check("trace.path", "50, 2100, 2000 0 0, -2000 0 0")["ok"])  # too short
        self.assertFalse(self.check("trace.path", "50, 1, 2000 0 0, -2000 0 0", [])["ok"])

    def test_malformed(self):
        for key, value in (("trace.formation", "5"), ("trace.formation", "5, 1 2"),
                           ("trace.path", "50, 100, 1 2 3"), ("trace.path", "50, 1 2 3, 4 5 6")):
            with self.subTest(value=value), self.assertRaises(ValueError):
                trace_checks.parse_trace_check(key, value)


if __name__ == "__main__":
    unittest.main()
