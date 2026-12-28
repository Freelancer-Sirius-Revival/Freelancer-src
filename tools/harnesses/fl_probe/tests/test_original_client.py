"""The original game's client: the import of the probe in the copied EXE, the folder of the
installation, the rights of the process."""
from __future__ import annotations

import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.harnesses.fl_probe import original_client, runner

HEADERS_SIZE = 0x400
SECTION_ALIGNMENT = 0x1000
FILE_ALIGNMENT = 0x200


def small_exe() -> bytes:
    """A 32-bit PE file with one section, which imports `first` from first.dll."""
    rva = SECTION_ALIGNMENT
    section = bytearray(0x200)
    struct.pack_into("<5I", section, 0, rva + 0x40, 0, 0, rva + 0x60, rva + 0x50)
    struct.pack_into("<2I", section, 0x40, rva + 0x70, 0)
    struct.pack_into("<2I", section, 0x50, rva + 0x70, 0)
    section[0x60:0x6A] = b"first.dll\0"
    section[0x72:0x78] = b"first\0"
    head = bytearray(HEADERS_SIZE)
    head[0:2] = b"MZ"
    struct.pack_into("<I", head, 0x3C, 0x80)
    head[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", head, 0x84, 0x14C, 1, 0, 0, 0, 0xE0, 0x102)
    optional = 0x98
    struct.pack_into("<H", head, optional, 0x10B)
    struct.pack_into("<3I", head, optional + 28, 0x400000, SECTION_ALIGNMENT, FILE_ALIGNMENT)
    struct.pack_into("<2I", head, optional + 56, 2 * SECTION_ALIGNMENT, HEADERS_SIZE)
    struct.pack_into("<I", head, optional + 92, 16)
    struct.pack_into("<2I", head, optional + 96 + 8, rva, 0x28)
    struct.pack_into("<8s6I2HI", head, optional + 0xE0, b".idata", 0x200, rva, 0x200, HEADERS_SIZE, 0, 0, 0, 0,
                     0x40000040)
    return bytes(head + section)


def imported_dlls(exe: bytes) -> list[str]:
    """The DLL names of the import table in their order."""
    pe = struct.unpack_from("<I", exe, 0x3C)[0]
    count, = struct.unpack_from("<H", exe, pe + 6)
    optional_size, = struct.unpack_from("<H", exe, pe + 20)
    sections = [struct.unpack_from("<4I", exe, pe + 24 + optional_size + 40 * i + 8) for i in range(count)]

    def offset(rva: int) -> int:
        for virtual_size, virtual_address, raw_size, raw in sections:
            if virtual_address <= rva < virtual_address + max(virtual_size, raw_size):
                return raw + rva - virtual_address
        raise AssertionError(f"no section for {rva:#x}")

    names = []
    entry = offset(struct.unpack_from("<I", exe, pe + 24 + 96 + 8)[0])
    while any(exe[entry:entry + 20]):
        start = offset(struct.unpack_from("<I", exe, entry + 12)[0])
        names.append(exe[start:exe.index(b"\0", start)].decode("ascii"))
        entry += 20
    return names


class FirstImport(unittest.TestCase):
    def test_probe_comes_first_and_the_old_imports_stay(self) -> None:
        exe = small_exe()
        self.assertEqual(imported_dlls(exe), ["first.dll"])
        changed = original_client.with_first_import(exe, *original_client.PROBE_IMPORT)
        self.assertEqual(imported_dlls(changed), ["fl_probe.dll", "first.dll"])

    def test_the_original_section_keeps_its_bytes(self) -> None:
        exe = small_exe()
        changed = original_client.with_first_import(exe, *original_client.PROBE_IMPORT)
        self.assertEqual(changed[HEADERS_SIZE:HEADERS_SIZE + 0x200], exe[HEADERS_SIZE:])


class OriginalFolder(unittest.TestCase):
    def test_absolute_folder_stays(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(runner.original_folder(folder), Path(folder).resolve())

    def test_work_tree_uses_the_folder_of_the_main_working_copy(self) -> None:
        with tempfile.TemporaryDirectory() as folder:
            main = Path(folder).resolve()
            tree = main / "trees" / "one"
            tree.mkdir(parents=True)
            (tree / ".git").write_text(f"gitdir: {(main / '.git' / 'worktrees' / 'one').as_posix()}\n", "utf-8")
            with mock.patch.object(runner, "REPO_ROOT", tree):
                self.assertEqual(runner.original_folder("references/x"), main / "references" / "x")
                (tree / "references" / "x").mkdir(parents=True)
                self.assertEqual(runner.original_folder("references/x"), tree / "references" / "x")


@unittest.skipUnless(sys.platform == "win32", "integrity levels of Windows")
class LowIntegrity(unittest.TestCase):
    def test_the_process_writes_only_to_a_marked_folder(self) -> None:
        code = ("import sys\n"
                "for path in sys.argv[1:]:\n"
                "    try:\n"
                "        open(path, 'w').close()\n"
                "    except OSError:\n"
                "        pass\n")
        with tempfile.TemporaryDirectory() as folder:
            marked, other = Path(folder) / "marked", Path(folder) / "other"
            marked.mkdir()
            other.mkdir()
            original_client.mark_low_integrity(marked)
            process = original_client.LowIntegrityProcess(
                [sys.executable, "-I", "-c", code, str(marked / "file"), str(other / "file")], folder,
                dict(os.environ), subprocess.SW_HIDE)
            process.wait(30)
            self.assertEqual(process.returncode, 0)
            self.assertTrue((marked / "file").is_file())
            self.assertFalse((other / "file").exists())


if __name__ == "__main__":
    unittest.main()
