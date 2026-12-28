"""The coverage tool: names, source folders, and the marks of a run."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tools.harnesses.coverage import runner
from tools.harnesses.coverage.symbols import plain_name


REPO_ROOT = runner.REPO_ROOT


class CoverageTest(unittest.TestCase):
    def test_plain_name(self) -> None:
        self.assertEqual(plain_name("List<Pair<int,A<char> > >::Add"), "List::Add")
        self.assertEqual(plain_name("`anonymous namespace'::Read"), "(anonymous)::Read")
        self.assertEqual(plain_name("Vector::operator<"), "Vector::operator<")
        self.assertEqual(plain_name("Ship::Fire"), "Ship::Fire")

    def test_source_path(self) -> None:
        self.assertEqual(runner.source_path(str(REPO_ROOT / "src" / "Game" / "a.cpp")), "src/Game/a.cpp")
        for foreign in ("src/ThirdParty/zlib/inflate.c", "src/Engine/Thorn/lua32/lapi.c", "tools/a.cpp"):
            self.assertIsNone(runner.source_path(str(REPO_ROOT / foreign)))
        self.assertIsNone(runner.source_path("C:/other/vector"))

    def test_marks(self) -> None:
        """A mark is at the return address of the first call of the function, for the program of the file."""
        ran, idle = ("src/a.cpp", 3, "Ran", 40), ("src/a.cpp", 9, "Idle", 40)
        modules = {"server.dll": {0x1000: ran, 0x1030: idle}}
        with tempfile.TemporaryDirectory() as folder:
            marks = bytearray(0x200)
            marks[0x100] = 1
            (Path(folder) / "FLServer.exe.12.Server.dll.hits").write_bytes(marks)
            result = runner.read_marks(Path(folder), modules)
        self.assertEqual(dict(result), {"flserver.exe": {ran[:3]}})


if __name__ == "__main__":
    unittest.main()
