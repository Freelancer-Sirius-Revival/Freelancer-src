"""Build and run the gundll.dll test (gundll_test.exe).

The program compiles the source files of src/Network/GunDll into itself and runs the XML reader, the
messages and the key exchange with good and broken input, and each case again with every allocation
and every CryptoAPI call failing once. The log has the results and the order in which blocks and keys
are freed. It is compared with reference/log.txt.

  run      build, run, compare with the reference (exit 1 on a difference)
  record   build, run, write the reference

--src names another folder with the source files (default src/ of this repository)."""

from __future__ import annotations

import argparse
import difflib
import subprocess
import sys
from pathlib import Path

from tools.harnesses.deform_tests.runner import find_vcvars32


PACKAGE_DIR = Path(__file__).resolve().parent
REPO_ROOT = PACKAGE_DIR.parent.parent.parent
BUILD_DIR = PACKAGE_DIR / "build"
REFERENCE = PACKAGE_DIR / "reference" / "log.txt"
# gundll_test.cpp includes GunMemory.cpp and Crypto.cpp and replaces NetGlue.cpp.
SOURCES = ("GunAllocator", "GunAttributes", "GunBrowser", "GunConnection", "GunConnectMessages",
           "GunEventQueue", "GunHost", "GunHostMessages", "GunMessageFields", "GunMessages",
           "MessageFactory", "Text", "XMLDocument", "XMLParser", "XMLWriter")
BUILD_TIMEOUT_S = 300
RUN_TIMEOUT_S = 60


def build(source_root: Path) -> Path:
    """Compiles gundll_test.exe from the sources below source_root."""
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    gundll = source_root / "Network" / "GunDll"
    files = [PACKAGE_DIR / "gundll_test.cpp", *(gundll / f"{name}.cpp" for name in SOURCES)]
    exe = BUILD_DIR / "gundll_test.exe"
    response = BUILD_DIR / "gundll_test.rsp"
    response.write_text("\n".join(
        ["/nologo /std:c++17 /arch:IA32 /fp:precise /MT /O2 /W3 /EHsc /MP4 /D_CRT_SECURE_NO_WARNINGS /DWIN32",
         f'/I"{source_root / "include"}" /I"{gundll}" /Fo"{BUILD_DIR.as_posix()}/" /Fe"{exe}"',
         *(f'"{file}"' for file in files),
         "/link ole32.lib advapi32.lib"]) + "\n", encoding="utf-8")
    script = BUILD_DIR / "_build.cmd"
    script.write_text(f'@echo off\r\ncall "{find_vcvars32()}" >nul || exit /b 1\r\ncl @"{response}"\r\n',
                      encoding="ascii")
    result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR), capture_output=True,
                            text=True, check=False, timeout=BUILD_TIMEOUT_S)
    if result.returncode != 0:
        raise RuntimeError(f"build failed:\n{result.stdout}\n{result.stderr}")
    return exe


def run_test(source_root: Path) -> str:
    result = subprocess.run([str(build(source_root))], capture_output=True, text=True, check=False,
                            timeout=RUN_TIMEOUT_S)
    if result.returncode != 0:
        raise RuntimeError(f"gundll_test.exe ended with {result.returncode & 0xFFFFFFFF:#x}:\n"
                           f"{result.stdout[-2000:]}\n{result.stderr}")
    return result.stdout


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="gundll_tests", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("run", "record"))
    parser.add_argument("--src", type=Path, default=REPO_ROOT / "src", help="folder of the source files")
    args = parser.parse_args(argv)

    log = run_test(args.src.resolve())
    if args.command == "record":
        REFERENCE.parent.mkdir(parents=True, exist_ok=True)
        REFERENCE.write_text(log, encoding="ascii")
        print(f"recorded {len(log.splitlines())} lines")
        return 0
    difference = list(difflib.unified_diff(REFERENCE.read_text(encoding="ascii").splitlines(), log.splitlines(),
                                           "reference", "now", n=1, lineterm=""))
    for line in difference:
        print(line)
    print(f"{len(log.splitlines())} lines, " + ("DIFFERENT" if difference else "the same as the reference"))
    return 1 if difference else 0


if __name__ == "__main__":
    sys.exit(main())
