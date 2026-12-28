"""Unit tests for the choice of the Visual Studio headers."""

from __future__ import annotations

import unittest

from tools.explorer.generator.clang_extract import msvc_include_order

ROOT = r"C:\Program Files\Microsoft Visual Studio"


def _include(folder: str, compiler: str) -> str:
    return rf"{ROOT}\{folder}\Community\VC\Tools\MSVC\{compiler}\include"


class SystemIncludesTest(unittest.TestCase):
    def _first(self, paths: list[str], dll_path: str) -> str:
        return max(paths, key=lambda path: msvc_include_order(path, dll_path))

    def test_newest_visual_studio(self) -> None:
        newest = _include("18", "14.52.37025")
        paths = [_include("2022", "14.44.35207"), newest, _include("2019", "14.29.30133")]
        self.assertEqual(self._first(paths, r"C:\Program Files\LLVM\bin\libclang.dll"), newest)

    def test_newest_compiler_by_number(self) -> None:
        newest = _include("18", "14.100.1")
        self.assertEqual(self._first([_include("18", "14.52.37025"), newest], r"D:\libclang.dll"), newest)

    def test_installation_of_libclang(self) -> None:
        same = _include("2022", "14.44.35207")
        dll_path = rf"{ROOT}\2022\Community\VC\Tools\Llvm\x64\bin\libclang.dll"
        self.assertEqual(self._first([_include("18", "14.52.37025"), same], dll_path), same)


if __name__ == "__main__":
    unittest.main()
