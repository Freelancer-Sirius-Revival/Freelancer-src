"""Build, stage, execute, and verify fl_probe scenarios against Freelancer."""

from __future__ import annotations

import argparse
import contextlib
import csv
import ctypes
import fnmatch
import hashlib
import json
import math
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

try:
    from . import (local_packets, mission_script, original_client, probe_lock, probe_mute, server_socket,
                   trace_checks)
except ImportError:  # runner.py run as a script
    sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
    import local_packets
    import mission_script
    import original_client
    import probe_lock
    import probe_mute
    import server_socket
    import trace_checks

from tools.bini_to_text import bini_to_text

PACKAGE_DIR = Path(__file__).resolve().parent
HARNESSES_DIR = PACKAGE_DIR.parent
REPO_ROOT = HARNESSES_DIR.parent.parent
STAGING_DIR = HARNESSES_DIR / ".staging"
BUILD_DIR = PACKAGE_DIR / "build"
DEFAULT_OUT_ROOT = PACKAGE_DIR / ".out"
# Ceiling for a scenario's max_seconds; the process is killed 15 s after it.
MAX_RUN_SECONDS = 900.0

# The run locks (probe_lock.py): the tree lock for this working copy's staging folder and probe
# build, the machine lock for what every working copy shares (the owner's Freelancer user folder
# and FLSpew.txt, the server port). FL_PROBE_MACHINE_LOCK names another machine lock file (tests).
TREE_LOCK_PATH = STAGING_DIR / ".probe.lock"
MACHINE_LOCK_PATH = Path(os.environ.get("FL_PROBE_MACHINE_LOCK") or
                         Path(os.environ.get("LOCALAPPDATA") or Path.home()) / "fl_probe" / "machine.lock")
TREE_LOCK = probe_lock.ProbeLock(TREE_LOCK_PATH, f"probe lock of this working copy ({STAGING_DIR})",
                                 str(REPO_ROOT), probe_lock.end_left_children)
MACHINE_LOCK = probe_lock.ProbeLock(MACHINE_LOCK_PATH,
                                    "machine-wide probe lock (game user folder, FLSpew.txt, server port)",
                                    str(REPO_ROOT), probe_lock.end_left_children)
# How long a run waits for the locks (--lock-wait <minutes>, or FL_PROBE_LOCK_WAIT in minutes).
LOCK_WAIT_SECONDS = float(os.environ.get("FL_PROBE_LOCK_WAIT") or probe_lock.DEFAULT_WAIT_SECONDS / 60) * 60
# Seconds the last run_scenario waited for the locks; a pass leaves them out of a scenario's time.
LAST_LOCK_WAIT_S = 0.0


@contextlib.contextmanager
def probe_locks(what: str, machine: bool = False):
    """Holds the tree lock and, with `machine`, the machine lock (in that order) for the body;
    a run takes the machine lock later through take_machine_lock when it needs it. Waits up to
    LOCK_WAIT_SECONDS in all; LAST_LOCK_WAIT_S has the seconds waited."""
    global LAST_LOCK_WAIT_S
    LAST_LOCK_WAIT_S = TREE_LOCK.acquire(what, LOCK_WAIT_SECONDS)
    try:
        if machine:
            take_machine_lock(what)
        yield
    finally:
        while MACHINE_LOCK.held:
            MACHINE_LOCK.release()
        TREE_LOCK.release()


def take_machine_lock(what: str) -> None:
    """Takes the machine lock for the rest of the probe_locks body (a run that starts a server, or
    one that uses the owner's Freelancer folders), then waits for server processes of a probe run
    without the locks."""
    global LAST_LOCK_WAIT_S
    if MACHINE_LOCK.held:
        return
    LAST_LOCK_WAIT_S += MACHINE_LOCK.acquire(what, max(0.0, LOCK_WAIT_SECONDS - LAST_LOCK_WAIT_S))
    LAST_LOCK_WAIT_S += wait_for_unlocked_runs(max(0.0, LOCK_WAIT_SECONDS - LAST_LOCK_WAIT_S))


HARNESS_PROCESS_NAMES = {"flserver.exe", "idle_connect.exe", "second_player.exe"}


def unlocked_run_processes() -> list[tuple[str, int, str]]:
    """Server processes of a probe run that holds no lock: FLServer.exe, idle_connect.exe or
    second_player.exe started from a probe staging or build folder of any working copy (a runner from before the locks, or
    one left by a killed run). Called while holding the machine lock, so no locked run has any."""
    found = []
    for name, pid in running_processes(HARNESS_PROCESS_NAMES):
        image = (probe_lock.process_image(pid) or "").lower().replace("/", "\\")
        if "\\tools\\harnesses\\.staging\\" in image or "\\fl_probe\\build\\idle_connect.exe" in image:
            found.append((name, pid, image))
    return found


def wait_for_unlocked_runs(wait_seconds: float) -> float:
    """Waits until no server process of a probe run without the lock runs (one line says so);
    returns the seconds waited, raises ProbeLockTimeout after `wait_seconds`."""
    t0 = time.monotonic()
    announced = False
    while True:
        found = unlocked_run_processes()
        if not found:
            return time.monotonic() - t0
        listing = ", ".join(f"{name} {pid} ({image})" for name, pid, image in found)
        if time.monotonic() - t0 >= wait_seconds:
            raise probe_lock.ProbeLockTimeout(
                f"Server processes of a probe run without the lock still run after {wait_seconds / 60:.1f} "
                f"min: {listing}; nothing was staged or started.")
        if not announced:
            print(f"waiting for a probe run without the lock (a runner from before the locks): "
                  f"{listing}; up to {wait_seconds / 60:.0f} min", file=sys.stderr, flush=True)
            announced = True
        time.sleep(1.0)


def note_child(pid: int) -> None:
    """Records a process the run started in both locks' holder records (see probe_lock)."""
    for lock in (TREE_LOCK, MACHINE_LOCK):
        lock.add_child(pid)
# Trace events copied into the run summary (the full trace stays in the log).
GAME_EVENTS_IN_SUMMARY = {"guide_not_followed", "mission_message", "tether_object", "content_hooks"}
# The only host the staged configuration may name.
LOOPBACK_HOST = "127.0.0.1"
# Exit code of a game process whose network guard could not be installed (probe/net_guard.cpp).
NET_GUARD_FAILED_EXIT_CODE = 0x4E47


def find_vswhere() -> Path | None:
    candidates = []
    for env_var in ("ProgramFiles(x86)", "ProgramFiles"):
        base = os.environ.get(env_var)
        if base:
            candidates.append(Path(base) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return None


def find_vcvars32() -> Path:
    vswhere = find_vswhere()
    if vswhere is not None:
        try:
            res = subprocess.run(
                [
                    str(vswhere),
                    "-latest",
                    "-products",
                    "*",
                    "-requires",
                    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                    "-property",
                    "installationPath",
                ],
                capture_output=True,
                text=True,
                check=False,
                timeout=10,
            )
            for line in res.stdout.splitlines():
                install = Path(line.strip())
                vc = install / "VC" / "Auxiliary" / "Build" / "vcvars32.bat"
                if vc.is_file():
                    return vc
        except OSError:
            pass

    for env_var in ("ProgramFiles", "ProgramFiles(x86)"):
        base = os.environ.get(env_var)
        if not base:
            continue
        vs_root = Path(base) / "Microsoft Visual Studio"
        if not vs_root.is_dir():
            continue
        for year_or_ver in ("18", "2022", "2019"):
            for edition in ("Community", "Professional", "Enterprise", "BuildTools"):
                vc = vs_root / year_or_ver / edition / "VC" / "Auxiliary" / "Build" / "vcvars32.bat"
                if vc.is_file():
                    return vc

    raise FileNotFoundError(
        "Unable to locate vcvars32.bat via vswhere.exe or standard Visual Studio install paths."
    )


def get_user_freelancer_dir() -> Path:
    # CSIDL_PERSONAL = 5 (matches GetUserDataPath in Common.dll)
    buf = ctypes.create_unicode_buffer(260)
    hr = ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, buf)
    if hr != 0 or not buf.value:
        raise RuntimeError(f"SHGetFolderPathW(CSIDL_PERSONAL) failed with HRESULT={hr:#x}")
    return Path(buf.value) / "My Games" / "Freelancer"


def build_probe(force: bool = False) -> Path:
    cpp_path = PACKAGE_DIR / "fl_probe.cpp"
    if not cpp_path.is_file():
        raise FileNotFoundError(f"Missing probe source: {cpp_path}")
    probe_dir = PACKAGE_DIR / "probe"
    probe_cpps = [cpp_path, *sorted(probe_dir.glob("*.cpp"))]

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    dll_path = BUILD_DIR / "fl_probe.dll"
    obj_dir = BUILD_DIR / "obj"
    pdb_path = BUILD_DIR / "fl_probe.pdb"
    lib_path = BUILD_DIR / "fl_probe.lib"

    channel_cpp = PACKAGE_DIR / "channel_probe.cpp"
    channel_obj = BUILD_DIR / "channel_probe.obj"
    joint_cpp = PACKAGE_DIR / "joint_probe.cpp"
    joint_obj = BUILD_DIR / "joint_probe.obj"
    sources = [*probe_cpps, channel_cpp, joint_cpp, *PACKAGE_DIR.glob("*.h"), *probe_dir.glob("*.h"),
               *REPO_ROOT.glob("src/include/EngBase/*.h")]
    newest_source = max(p.stat().st_mtime for p in sources)
    if not force and dll_path.is_file() and dll_path.stat().st_mtime >= newest_source:
        return dll_path

    vcvars = find_vcvars32()
    obj_dir.mkdir(exist_ok=True)
    probe_srcs = " ".join(f'"{p}"' for p in probe_cpps)
    build_cmd = BUILD_DIR / "_build.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{vcvars}" >nul || exit /b 1\r\n'
        f'cl /nologo /c /std:c++17 /arch:IA32 /MD /O2 /W4 /Z7 /EHsc /D_ITERATOR_DEBUG_LEVEL=1 '
        f'/I"{REPO_ROOT / "src/include"}" /Fo"{channel_obj}" "{channel_cpp}" || exit /b 1\r\n'
        f'cl /nologo /c /std:c++17 /arch:IA32 /MD /O2 /W4 /Z7 /EHsc /D_ITERATOR_DEBUG_LEVEL=1 '
        f'/I"{REPO_ROOT / "src/include"}" /Fo"{joint_obj}" "{joint_cpp}" || exit /b 1\r\n'
        "cl /nologo /MP /LD /std:c++17 /arch:IA32 /fp:precise /MD /O2 /Oy- /W4 /Zi "
        "/DWIN32 /D_CRT_SECURE_NO_WARNINGS /D_ITERATOR_DEBUG_LEVEL=1 /EHsc "
        f'/Fo"{obj_dir}\\\\" /Fd"{pdb_path.with_name("vc_" + pdb_path.name)}" {probe_srcs} "{channel_obj}" "{joint_obj}" '
        # The linker's PDB next to the DLL: the fault log names the probe's own functions.
        f'/Fe"{dll_path}" /link /DEBUG /OPT:REF /OPT:ICF /PDB:"{pdb_path}" /IMPLIB:"{lib_path}"\r\n',
        encoding="ascii",
    )
    res = subprocess.run(
        ["cmd.exe", "/d", "/c", str(build_cmd)],
        cwd=str(BUILD_DIR),
        capture_output=True,
        text=True,
        check=False,
        timeout=120,
    )
    if res.returncode != 0 or not dll_path.is_file():
        raise RuntimeError(
            f"Building fl_probe.dll failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}"
        )
    return dll_path


def build_guard_test(force: bool = False) -> Path:
    cpp_path = PACKAGE_DIR / "net_guard_test.cpp"
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    exe_path = BUILD_DIR / "net_guard_test.exe"
    if not force and exe_path.is_file() and exe_path.stat().st_mtime >= cpp_path.stat().st_mtime:
        return exe_path
    build_cmd = BUILD_DIR / "_build_guard_test.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /std:c++17 /MD /O2 /W4 /EHsc /DWIN32 /D_CRT_SECURE_NO_WARNINGS "
        f'/Fo"{BUILD_DIR / "net_guard_test.obj"}" "{cpp_path}" /Fe"{exe_path}"\r\n',
        encoding="ascii",
    )
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(BUILD_DIR),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not exe_path.is_file():
        raise RuntimeError(f"Building net_guard_test.exe failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return exe_path


TEST_PLUGIN_DIR = PACKAGE_DIR / "test_plugins"


def uses_debug_runtime(game_bin: Path) -> bool:
    """Whether the build (Debug, DebugASan) links the debug runtime. Its containers have another layout."""
    server = game_bin / "server.dll"
    return server.is_file() and b"vcruntime140d.dll" in server.read_bytes().lower()


def build_test_plugin(name: str, force: bool = False, debug: bool = False) -> Path:
    """fl_probe_<name>.dll from test_plugins/<name>.cpp: a DLL of the probe's tests (a plugin of
    the plugin interface, or a DLL a plugin loader must refuse). Every test_plugins/<lib>.def
    becomes the import library <lib>.lib the source may link with (#pragma comment(lib)).
    A source that includes FLHook.hpp is a plugin of FLHook: it is built with FLHook's settings
    against the Release build of plugins/flhook. A source that includes a header of Missions/ reads
    the objects of Content.dll: it is built with the include folders and the container layout of
    src/Game/Content. debug: for a build with the debug runtime; not for plugins of FLHook."""
    if not re.fullmatch(r"[A-Za-z0-9_]+", name):
        raise ValueError(f"test_plugin name must be letters, digits and _: {name!r}")
    cpp_path = TEST_PLUGIN_DIR / f"{name}.cpp"
    if not cpp_path.is_file():
        raise FileNotFoundError(f"test_plugin source not found: {cpp_path}")
    out_dir = BUILD_DIR / ("test_plugins_debug" if debug else "test_plugins")
    out_dir.mkdir(parents=True, exist_ok=True)
    dll_path = out_dir / f"fl_probe_{name}.dll"
    defs = sorted(TEST_PLUGIN_DIR.glob("*.def"))
    sources = [cpp_path, *defs, *TEST_PLUGIN_DIR.glob("*.h"), PACKAGE_DIR / "export_lookup.h",
               *REPO_ROOT.glob("src/include/Decomp/*.h")]
    cpp_text = cpp_path.read_text(encoding="utf-8")
    flhook = "#include <FLHook.hpp>" in cpp_text
    content = '#include "Missions/' in cpp_text
    flhook_dir = REPO_ROOT / "plugins" / "flhook"
    if flhook:
        import_lib = flhook_dir / "obj" / "lib" / "Release" / "flhook_server.lib"
        if not import_lib.is_file():
            raise FileNotFoundError(f"{import_lib} not found: build plugins/flhook/FLHook.sln (Release) first")
        sources += [REPO_ROOT / "bin" / "flhook_server.dll", REPO_ROOT / "bin" / "Server.lib"]
    content_dir = REPO_ROOT / "src" / "Game" / "Content"
    if content:
        sources += [*(REPO_ROOT / "src" / "include").rglob("*.h"), *content_dir.rglob("*.h")]
    if not force and dll_path.is_file() and dll_path.stat().st_mtime >= max(p.stat().st_mtime for p in sources):
        return dll_path
    lines = ["@echo off", f'call "{find_vcvars32()}" >nul || exit /b 1']
    for def_path in defs:
        lines.append(f'lib /nologo /machine:x86 /def:"{def_path}" /out:"{out_dir / (def_path.stem + ".lib")}" '
                     "|| exit /b 1")
    if flhook:
        # The settings of plugins/flhook/Directory.Build.props and src/Directory.Build.targets.
        vcpkg = flhook_dir / "vcpkg_installed" / "x86-windows-decomp"
        includes = (flhook_dir / "port", flhook_dir / "include", vcpkg / "include",
                    vcpkg / "include" / "magic_enum", REPO_ROOT / "src" / "include")
        options = ("/std:c++20 /permissive- /EHa /W3 /utf-8 /bigobj /Zc:__cplusplus /DNOMINMAX /DSERVER "
                   "/D_ITERATOR_DEBUG_LEVEL=1 /wd5222 /wd4251 /wd4275 " +
                   " ".join(f'/I"{path}"' for path in includes))
        libraries = (REPO_ROOT / "bin", vcpkg / "lib", flhook_dir / "obj" / "lib" / "Release")
        lib_paths = " ".join(f'/LIBPATH:"{path}"' for path in libraries)
    elif content:
        options = (f'/std:c++17 /EHsc /W4 /D_ITERATOR_DEBUG_LEVEL={2 if debug else 1} /DNOMINMAX /I"{REPO_ROOT / "src/include"}" '
                   f'/I"{content_dir}"')
        lib_paths = f'/LIBPATH:"{REPO_ROOT / "bin"}"'
    else:
        options = f'/std:c++17 /EHsc /W4 /I"{REPO_ROOT / "src/include"}"'
        lib_paths = ""
    lines.append(
        f"cl /nologo /LD {options} /arch:IA32 {'/MDd' if debug else '/MD'} /O2 /DWIN32 /D_CRT_SECURE_NO_WARNINGS "
        f'/Fo"{out_dir / (name + ".obj")}" "{cpp_path}" '
        f'/Fe"{dll_path}" /link /LIBPATH:"{out_dir}" {lib_paths}')
    build_cmd = out_dir / f"_build_{name}.cmd"
    build_cmd.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(out_dir),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not dll_path.is_file():
        raise RuntimeError(f"Building {dll_path.name} failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return dll_path


def resolve_test_plugins(entries: list[str], force: bool = False, debug: bool = False) -> list[tuple[Path, Path]]:
    """`test_plugin = <name>` (fl_probe_<name>.dll beside the staged EXE) or `test_plugin =
    <name> -> <path>` (a path below the staged bin folder, such as plugins/x.dll): builds the
    DLL (build_test_plugin) and returns (built file, staged place)."""
    resolved: list[tuple[Path, Path]] = []
    staging_bin = (STAGING_DIR / "bin").resolve()
    for entry in entries:
        name, _, dst_raw = (p.strip() for p in entry.partition("->"))
        dll = build_test_plugin(name, force, debug)
        dst_rel = Path((dst_raw or dll.name).replace("\\", "/"))
        parts = [p.lower() for p in dst_rel.parts]
        if dst_rel.is_absolute() or not parts or ".." in parts or not parts[-1].endswith(".dll") or \
                not parts[-1].startswith("fl_probe_"):
            raise ValueError(f"test_plugin place must be a relative path to a fl_probe_*.dll: {entry!r}")
        resolved.append((dll, staging_bin / dst_rel))
    return resolved


def build_resource_dll(script: Path) -> Path:
    """A DLL that has only the resources of a script (.rc), with the commands of the guide
    docs/architecture/adding-a-gun.md."""
    out_dir = BUILD_DIR / "resource_dlls" / hashlib.sha1(str(script).lower().encode()).hexdigest()[:8]
    out_dir.mkdir(parents=True, exist_ok=True)
    dll_path = out_dir / f"{script.stem}.dll"
    if dll_path.is_file() and dll_path.stat().st_mtime >= script.stat().st_mtime:
        return dll_path
    res_path = dll_path.with_suffix(".res")
    lines = ["@echo off", f'call "{find_vcvars32()}" >nul || exit /b 1',
             f'rc /nologo /fo "{res_path}" "{script}" || exit /b 1',
             f'link /nologo /dll /noentry /machine:x86 /out:"{dll_path}" "{res_path}" || exit /b 1']
    build_cmd = out_dir / "_build.cmd"
    build_cmd.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(out_dir),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not dll_path.is_file():
        raise RuntimeError(f"Building {dll_path.name} failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return dll_path


def resolve_resource_dlls(scenario_path: Path, entries: list[str], repo_bin: Path) -> list[tuple[Path, Path]]:
    """`resource_dll = <script>.rc -> <name>.dll`: builds the DLL (build_resource_dll) and returns
    (built file, place beside the staged EXE). The game itself must not have a DLL of this name."""
    resolved: list[tuple[Path, Path]] = []
    for entry in entries:
        src_raw, arrow, name = (p.strip() for p in entry.partition("->"))
        if not arrow or not re.fullmatch(r"\w+\.dll", name, re.I) or not src_raw.lower().endswith(".rc"):
            raise ValueError(f"resource_dll needs '<script>.rc -> <name>.dll': {entry!r}")
        src = (scenario_path.parent / src_raw).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"resource_dll source not found: {src}")
        if (repo_bin / name).exists():
            raise ValueError(f"resource_dll cannot replace a DLL of the game: {name!r}")
        resolved.append((build_resource_dll(src), (STAGING_DIR / "bin").resolve() / name))
    return resolved


def build_idle_connect(force: bool = False) -> Path:
    """idle_connect.exe: DirectPlay 8 connections to the run's FLServer that never log in."""
    cpp_path = PACKAGE_DIR / "idle_connect.cpp"
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    exe_path = BUILD_DIR / "idle_connect.exe"
    if not force and exe_path.is_file() and exe_path.stat().st_mtime >= cpp_path.stat().st_mtime:
        return exe_path
    sdk_include = REPO_ROOT / "src" / "include" / "SDK"
    build_cmd = BUILD_DIR / "_build_idle_connect.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /std:c++17 /MD /O2 /W4 /EHsc /DWIN32 /D_CRT_SECURE_NO_WARNINGS "
        f'/I"{sdk_include}" /Fo"{BUILD_DIR / "idle_connect.obj"}" "{cpp_path}" /Fe"{exe_path}"\r\n',
        encoding="ascii",
    )
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(BUILD_DIR),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not exe_path.is_file():
        raise RuntimeError(f"Building idle_connect.exe failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return exe_path


def build_second_player(force: bool = False) -> tuple[Path, Path]:
    """second_player.exe, the second player of a multiplayer run, and the DLL with the file name
    freelancer.exe that it loads before remoteserver.dll."""
    out_dir = BUILD_DIR / "second_player"
    module_dir = out_dir / "module"
    module_dir.mkdir(parents=True, exist_ok=True)
    exe_path = out_dir / "second_player.exe"
    module_path = module_dir / "freelancer.exe"
    exe_cpp = PACKAGE_DIR / "second_player.cpp"
    module_cpp = PACKAGE_DIR / "second_player_module.cpp"
    libs = [REPO_ROOT / "bin" / f"{name}.lib" for name in ("Common", "DALib", "dacom")]
    include_dir = REPO_ROOT / "src" / "include"
    # The program shares class layouts with Common.dll and remoteserver.dll.
    headers = [path for name in ("Common", "Math", "RPC", "Server") for path in (include_dir / name).glob("*.h")]
    sources = [exe_cpp, module_cpp, PACKAGE_DIR / "second_player_client.h",
               PACKAGE_DIR / "group_message_names.h", *headers]
    built = [exe_path, module_path]
    if not force and all(path.is_file() for path in built) and \
            min(path.stat().st_mtime for path in built) >= max(path.stat().st_mtime for path in sources):
        return exe_path, module_path
    for lib in libs:
        if not lib.is_file():
            raise FileNotFoundError(f"second_player.exe needs {lib} (build the solution first)")
    build_cmd = out_dir / "_build.cmd"
    build_cmd.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /LD /std:c++17 /MD /O2 /W4 "
        f'/Fo"{module_dir / "module.obj"}" "{module_cpp}" /Fe"{module_path}" || exit /b 1\r\n'
        "cl /nologo /std:c++17 /arch:IA32 /MD /O2 /W4 /EHsc /DWIN32 /D_CRT_SECURE_NO_WARNINGS "
        # The value of the solution: it changes the layout of the standard library's classes.
        "/D_ITERATOR_DEBUG_LEVEL=1 "
        f'/external:W0 /external:I"{include_dir}" /Fo"{out_dir / "second_player.obj"}" "{exe_cpp}" /Fe"{exe_path}" '
        "/link " + " ".join(f'"{lib}"' for lib in libs) + " ole32.lib\r\n",
        encoding="ascii",
    )
    res = subprocess.run(["cmd.exe", "/d", "/c", str(build_cmd)], cwd=str(out_dir),
                         capture_output=True, text=True, check=False, timeout=120)
    if res.returncode != 0 or not all(path.is_file() for path in built):
        raise RuntimeError(f"Building second_player.exe failed (rc={res.returncode}):\n{res.stdout}\n{res.stderr}")
    return exe_path, module_path


# What net_guard_test.exe itself tries to reach; DirectPlay's own attempts (dpnet.dll and its NAT
# helper) depend on the machine's adapters and are listed, not checked.
GUARD_TEST_TARGETS = ["192.0.2.1*", "[2001:db8::1]*", "255.255.255.255:*", "239.255.42.99*",
                      "fl-probe-test.invalid"]
GUARD_TEST_CALLERS = {"net_guard_test.exe", "wsock32.dll"}


def run_net_guard_test(force_build: bool = False) -> int:
    """Runs net_guard_test.exe with fl_probe.dll and checks the probe log: the guard installed,
    every refusal of the test's own calls aimed at one of its targets, and a refused call from
    dpnet.dll (DirectPlay goes through the same hooks)."""
    probe_dll = build_probe(force=force_build)
    exe = build_guard_test(force=force_build)
    out_dir = DEFAULT_OUT_ROOT / "net_guard_test"
    out_dir.mkdir(parents=True, exist_ok=True)
    log_path = out_dir / "net_guard_test.log.jsonl"
    if log_path.exists():
        log_path.unlink()
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
    env["FL_PROBE_LOG"] = str(log_path)
    res = subprocess.run([str(exe), str(probe_dll)], cwd=str(out_dir), env=env, capture_output=True,
                         text=True, check=False, timeout=180)
    print(res.stdout.rstrip())
    # The subnet broadcast address depends on this machine; the test names it in its output.
    targets = list(GUARD_TEST_TARGETS)
    for line in res.stdout.splitlines():
        match = re.match(r"sendto (\S+):\d+ \(subnet broadcast\)", line)
        if match:
            targets.append(f"{match.group(1)}:*")
    events = read_probe_events(log_path)
    local = next((ev for ev in events if ev.get("event") == "net_local_addresses"), {})
    print(f"net_local_addresses: {len(local.get('ipv4', []))} IPv4, {len(local.get('ipv6', []))} IPv6, "
          f"{len(local.get('names', []))} names")
    guard = net_guard_result(events, targets)
    entry = next((ev for ev in events if ev.get("event") == "net_guard"), {})
    methods: dict[str, int] = {}
    for fn in entry.get("functions", []):
        methods[fn["method"]] = methods.get(fn["method"], 0) + 1
    print(f"net_guard: installed {guard['installed']}, {guard['hooked']} functions in "
          f"{sorted({fn['module'] for fn in entry.get('functions', [])})} ({methods})")
    print(f"net_blocked: {guard['blocked']}")
    test_unexpected = []
    by_caller: dict[str, dict[str, int]] = {}
    for key, count in guard["destinations"].items():
        caller = key.rsplit("(", 1)[-1].rstrip(")")
        by_caller.setdefault(caller, {})[key] = count
        if caller in GUARD_TEST_CALLERS and key in guard["unexpected"]:
            test_unexpected.append(key)
    for caller in sorted(by_caller):
        print(f"  {caller}:")
        for key, count in sorted(by_caller[caller].items()):
            print(f"    {count:4d} x {key.rsplit(' (', 1)[0]}")
    binds = [ev for ev in events if ev.get("event") == "net_bind"]
    print(f"net_bind: {len(binds)} binds moved to loopback")
    if not local.get("ok"):
        print("  the own addresses could not be read")
    dpnet = "dpnet.dll" in by_caller
    ok = (res.returncode == 0 and guard["installed"] and not test_unexpected and dpnet
          and not guard["unlogged"] and bool(local.get("ok")))
    for key in test_unexpected:
        print(f"  not a test target: {key}")
    print(f"net-guard-test: {'passed' if ok else 'failed'} (test exit code {res.returncode}, "
          f"refusals from dpnet.dll {'present' if dpnet else 'missing'}). Log: {log_path}")
    return 0 if ok else 1


# The players of a multiplayer scenario besides the game's client, each a second_player.exe with its
# own [<role>_step_N] sections, `<role>_...` keys and `<role>.` checks.
PLAYER_ROLES = ("second", "third")


# `steps_before` and `steps_after`: steps of another scenario around the scenario's own ones.
STEPS_FROM_KEYS = ("steps_before", "steps_after")


def _scenario_lines(text: str) -> tuple[list[str], dict[int, list[str]]]:
    """The lines of a scenario without its [step_N] sections, and the lines of each step, comments
    and blank lines left out."""
    rest: list[str] = []
    steps: dict[int, list[str]] = {}
    current = rest
    for raw_line in text.splitlines():
        line = raw_line.split(";", 1)[0].strip()
        if line.startswith("[") and line.endswith("]"):
            match = re.fullmatch(r"\[\s*step_(\d+)\s*\]", line, re.IGNORECASE)
            if match:
                current = steps.setdefault(int(match.group(1)), [])
                continue
            current = rest
        if current is rest:
            rest.append(raw_line)
        elif line and not line.startswith("#"):
            current.append(line)
    return rest, dict(sorted(steps.items()))


def _step_value(lines: list[str], key: str) -> str:
    return next((value.strip() for name, _, value in (line.partition("=") for line in lines)
                 if name.strip().lower() == key), "")


def _other_steps(scenario_path: Path, key: str, value: str) -> dict[int, list[str]]:
    """The steps that `steps_before` or `steps_after` names, with their numbers in that scenario."""
    parts = [part.strip() for part in value.split(",")]
    if len(parts) not in (2, 3) or not all(parts):
        raise ValueError(f"{key} = {value}: needs <scenario>, <event> or <scenario>, <first event>, <last event>")
    path = scenario_path.parent / parts[0]
    text = path.read_text(encoding="utf-8")
    rest, steps = _scenario_lines(text)
    if any(line.partition("=")[0].strip().lower() in STEPS_FROM_KEYS for line in rest):
        raise ValueError(f"{key} = {value}: {parts[0]} has steps of another scenario itself")
    numbers = list(steps)

    def position(event: str) -> int:
        for index, number in enumerate(numbers):
            if _step_value(steps[number], "action").lower() == "wait_event" and \
                    _step_value(steps[number], "event").lower() == event.lower():
                return index
        raise ValueError(f"{key} = {value}: no step of {parts[0]} waits for {event}")

    first = position(parts[1]) + 1 if key == "steps_after" or len(parts) == 3 else 0
    last = position(parts[-1]) if key == "steps_before" or len(parts) == 3 else len(numbers) - 1
    if last < first:
        raise ValueError(f"{key} = {value}: no steps")
    return {number: steps[number] for number in numbers[first:last + 1]}


def joined_scenario(scenario_path: Path) -> str:
    """The text of the scenario. With `steps_before` or `steps_after` it has the steps of the other
    scenario too, and all steps have new numbers. A quit step follows steps up to a last event."""
    text = scenario_path.read_text(encoding="utf-8")
    values = {name.strip().lower(): value.split(";", 1)[0].strip()
              for name, sep, value in (line.partition("=") for line in text.splitlines())
              if sep and name.strip().lower() in STEPS_FROM_KEYS}
    if not values:
        return text
    rest, own = _scenario_lines(text)
    groups = [own]
    if "steps_before" in values:
        groups.insert(0, _other_steps(scenario_path, "steps_before", values["steps_before"]))
    if "steps_after" in values:
        after = _other_steps(scenario_path, "steps_after", values["steps_after"])
        groups.append(after)
        if values["steps_after"].count(",") == 2:
            groups.append({max(after) + 1: ["action = quit"]})
    lines = rest
    next_number = 0
    for steps in groups:
        renumbered = {number: next_number + index for index, number in enumerate(steps)}
        next_number += len(steps)
        for number, step in steps.items():
            lines += ["", f"[step_{renumbered[number]}]"]
            for line in step:
                name, _, value = line.partition("=")
                if name.strip().lower() == "retry_from":
                    target = int(value)
                    if target not in renumbered:
                        raise ValueError(f"{scenario_path.name}: retry_from = {target} names a step that is left out")
                    line = f"retry_from = {renumbered[target]}"
                lines.append(line)
    return "\n".join(lines) + "\n"


def parse_scenario(scenario_path: Path) -> dict[str, Any]:
    probe_meta: dict[str, str] = {}
    stage_files: list[str] = []
    exe_files: list[str] = []
    account_files: list[str] = []
    socket_lines: list[str] = []
    test_plugins: list[str] = []
    resource_dlls: list[str] = []
    settings_lines: list[str] = []
    data_files: list[tuple[str, str]] = []
    ini_lines: list[tuple[str, str]] = []
    expect_sets: dict[str, list[tuple[str, str]]] = {}
    steps: list[tuple[int, dict[str, str]]] = []
    player_steps: dict[str, list[tuple[int, dict[str, str]]]] = {role: [] for role in PLAYER_ROLES}
    cur_section = ""
    cur_step: dict[str, str] | None = None

    for raw_line in joined_scenario(scenario_path).splitlines():
        line = raw_line.split(";", 1)[0].strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("[") and line.endswith("]"):
            cur_section = line[1:-1].strip().lower()
            cur_step = None
            if cur_section == "expect" or cur_section.startswith("expect."):
                expect_sets.setdefault(cur_section[len("expect."):] if "." in cur_section else "", [])
            if cur_section.startswith("step_"):
                idx_str = cur_section[5:]
                if idx_str.isdigit():
                    cur_step = {"_section": cur_section}
                    steps.append((int(idx_str), cur_step))
            player_step = re.fullmatch(rf"({'|'.join(PLAYER_ROLES)})_step_(\d+)", cur_section)
            if player_step:
                cur_step = {}
                player_steps[player_step.group(1)].append((int(player_step.group(2)), cur_step))
            continue
        if "=" not in line:
            continue
        key, val = (p.strip() for p in line.split("=", 1))
        key_l = key.lower()
        if cur_section == "probe":
            if key_l == "stage_file":
                stage_files.append(val)
            elif key_l == "exe_file":
                exe_files.append(val)
            elif key_l == "account_file":
                account_files.append(val)
            elif key_l == "server_socket_line":
                socket_lines.append(val)
            elif key_l == "test_plugin":
                test_plugins.append(val)
            elif key_l == "resource_dll":
                resource_dlls.append(val)
            elif key_l == "decomp_extended":
                settings_lines.append(val)
            elif key_l in ("data_file", "data_append", "data_prepend", "data_insert", "data_replace", "data_remove"):
                data_files.append((key_l, val))
            elif key_l in FREELANCER_INI_KEYS:
                ini_lines.append((key_l, val))
            else:
                probe_meta[key_l] = val
        elif cur_section == "expect" or cur_section.startswith("expect."):
            set_name = cur_section[len("expect."):] if "." in cur_section else ""
            expect_sets.setdefault(set_name, []).append((key_l, val))
        elif cur_step is not None:
            cur_step[key_l] = val

    steps.sort(key=lambda item: item[0])
    ordered_steps = [st for _, st in steps]
    if not ordered_steps:
        raise ValueError(f"Scenario {scenario_path} defines no [step_N] entries")

    return {
        "probe": probe_meta,
        "stage_files": stage_files,
        "exe_files": exe_files,
        "account_files": account_files,
        "socket_lines": socket_lines,
        "test_plugins": test_plugins,
        "resource_dlls": resource_dlls,
        "settings_lines": settings_lines,
        "data_files": data_files,
        "ini_lines": ini_lines,
        "expect_sets": expect_sets,
        "steps": ordered_steps,
        "player_steps": {role: [st for _, st in sorted(player_steps[role], key=lambda item: item[0])]
                         for role in PLAYER_ROLES},
    }


# `freelancer_ini` lines change the staged freelancer.ini that client and server read;
# `freelancer_ini_client` and `freelancer_ini_server` (multiplayer) change one side's file only.
FREELANCER_INI_KEYS = ("freelancer_ini", "freelancer_ini_client", "freelancer_ini_server")
# The server's own freelancer.ini in the staged bin folder; the probe in FLServer opens it in place
# of freelancer.ini (FL_PROBE_FREELANCER_INI).
SERVER_FREELANCER_INI = "fl_probe_server.ini"
SPEW_KEYS = ("spew.contains", "spew.lacks", "spew.once", "spew.order", "spew.known")
# `save.<...>`, `second.save.<...>` and `third.save.<...>`: lines of the character file on the server,
# of the client's character (`char_name`) and of the other players', at the end of the run.
SAVE_KEYS = {"save.contains": "spew.contains", "save.lacks": "spew.lacks"}
# `autosave.<...>`: lines of the AutoSave.fl that a single-player run has left. `autosave.trigger =
# <trigger>`: the load of the save starts the mission with this trigger (Act_Save).
AUTOSAVE_KEYS = {"autosave.contains": "spew.contains", "autosave.lacks": "spew.lacks",
                 "autosave.trigger": "spew.contains"}
# `user_file.<...> = <file> -> <pattern>`: lines of a file in the user folder of a single-player
# run, such as PerfOptions.ini, as the game left it.
USER_FILE_KEYS = {"user_file.contains": "spew.contains", "user_file.lacks": "spew.lacks"}


def parse_ini_line(spec: str) -> tuple[str, str, str, str]:
    """`[Section] key = value` (set: the key's lines of the section become this one line),
    `[Section] key += value` (add: one more line of the key) or `[Section] -key` (remove: the
    key's lines go). Returns (operation, section, key, value)."""
    text = spec.strip()
    if not text.startswith("[") or "]" not in text:
        raise ValueError(f"freelancer_ini needs '[Section] key = value': {spec!r}")
    section, rest = text[1:].split("]", 1)
    section, rest = section.strip(), rest.strip()
    if not section or not rest:
        raise ValueError(f"freelancer_ini needs '[Section] key = value': {spec!r}")
    if rest.startswith("-") and "=" not in rest:
        return "remove", section, rest[1:].strip(), ""
    equals = rest.find("=")
    if equals > 0 and rest[equals - 1] == "+":
        return "add", section, rest[:equals - 1].strip(), rest[equals + 1:].strip()
    if "=" not in rest:
        raise ValueError(f"freelancer_ini needs '[Section] key = value': {spec!r}")
    key, value = rest.split("=", 1)
    return "set", section, key.strip(), value.strip()


def apply_ini_lines(text: str, specs: list[str]) -> str:
    """The text of an ini file with the `freelancer_ini` lines applied (parse_ini_line). Commented
    lines stay; a section the file lacks is added at its end."""
    lines = text.splitlines()
    for spec in specs:
        op, section, key, value = parse_ini_line(spec)
        sections: list[tuple[int, int]] = []  # (header index, end index) of each matching section
        current: int | None = None
        for index, raw in enumerate(lines + ["[]"]):
            stripped = raw.strip()
            if stripped.startswith("[") and stripped.endswith("]"):
                if current is not None:
                    sections.append((current, index))
                current = index if stripped[1:-1].strip().lower() == section.lower() else None
        new_line = f"{key} = {value}"
        if not sections:
            if op == "remove":
                continue
            lines += ["", f"[{section}]", new_line]
            continue
        def is_key_line(raw: str) -> bool:
            stripped = raw.strip()
            return ("=" in stripped and not stripped.startswith(";")
                    and stripped.split("=", 1)[0].strip().lower() == key.lower())
        first_hit: int | None = None
        removed: set[int] = set()
        for start, end in sections:
            for index in range(start + 1, end):
                if is_key_line(lines[index]):
                    removed.add(index)
                    if first_hit is None:
                        first_hit = index
        if op == "add":
            removed = set()
        start, end = sections[0]
        insert_at = end
        while insert_at > start + 1 and not lines[insert_at - 1].strip():
            insert_at -= 1
        if op == "set" and first_hit is not None:
            insert_at = first_hit
        out: list[str] = []
        for index, raw in enumerate(lines):
            if index == insert_at and op != "remove":
                out.append(new_line)
            if index not in removed:
                out.append(raw)
        if insert_at >= len(lines) and op != "remove":
            out.append(new_line)
        lines = out
    return "\r\n".join(lines) + "\r\n"


def resolve_stage_files(scenario_path: Path, entries: list[str]) -> list[tuple[Path, Path]]:
    """Resolve `stage_file = <src> -> <dst>` entries: src relative to the scenario folder,
    dst relative to the staging folder and outside its DATA, bin and EXE folders."""
    resolved: list[tuple[Path, Path]] = []
    staging_root = STAGING_DIR.resolve()
    for entry in entries:
        if "->" not in entry:
            raise ValueError(f"stage_file needs '<src> -> <dst>': {entry!r}")
        src_raw, dst_raw = (p.strip() for p in entry.split("->", 1))
        src = Path(src_raw)
        src = src if src.is_absolute() else (scenario_path.parent / src).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"stage_file source not found: {src}")
        dst_rel = Path(dst_raw.replace("\\", "/"))
        parts = [p.lower() for p in dst_rel.parts]
        if dst_rel.is_absolute() or not parts or ".." in parts:
            raise ValueError(f"stage_file destination must be a plain relative path: {dst_raw!r}")
        if parts[0] in ("data", "bin", "exe"):
            raise ValueError(f"stage_file destination must not be under DATA, bin or EXE: {dst_raw!r}")
        dst = (staging_root / dst_rel).resolve()
        dst.relative_to(staging_root)
        resolved.append((src, dst))
    return resolved


# Names the staging writes into its bin folder itself; exe_file may not replace them.
STAGED_EXE_NAMES = {"freelancer.ini", "dacom.ini", "dacomsrv.ini", SERVER_FREELANCER_INI}


def resolve_exe_files(scenario_path: Path, entries: list[str]) -> list[tuple[Path, Path]]:
    """Resolve `exe_file = <src> -> <name>` entries: src relative to the scenario folder, name a
    plain file name beside the staged executables, other than an executable, a library (except one
    named fl_probe_*), a PDB or a configuration file the staging writes, config/<name>.json, a
    settings file of an FLHook plugin, or config/restarts/<name>.fl, a template of its restarts."""
    resolved: list[tuple[Path, Path]] = []
    staging_bin = (STAGING_DIR / "bin").resolve()
    for entry in entries:
        if "->" not in entry:
            raise ValueError(f"exe_file needs '<src> -> <name>': {entry!r}")
        src_raw, name = (p.strip() for p in entry.split("->", 1))
        src = Path(src_raw)
        src = src if src.is_absolute() else (scenario_path.parent / src).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"exe_file source not found: {src}")
        low = name.lower()
        if re.fullmatch(r"config/(\w+\.json|restarts/\w+\.fl)", low):
            resolved.append((src, staging_bin / name))
            continue
        # A library named fl_probe_* (a plugin of a test) cannot be one the staging writes.
        library_ok = Path(low).suffix == ".dll" and low.startswith("fl_probe_")
        if not name or "/" in name or "\\" in name or name in (".", "..") or low in STAGED_EXE_NAMES or \
                (Path(low).suffix in (".exe", ".dll", ".pdb") and not library_ok):
            raise ValueError(f"exe_file name must be a plain file name the staging does not write: {name!r}")
        resolved.append((src, staging_bin / name))
    return resolved


def resolve_account_files(scenario_path: Path, entries: list[str]) -> list[tuple[Path, str]]:
    """Resolve `account_file = <src> -> <name>` entries: src relative to the scenario folder, name a
    plain .ini file name in the server's account folder of the client."""
    resolved: list[tuple[Path, str]] = []
    for entry in entries:
        src_raw, arrow, name = (p.strip() for p in entry.partition("->"))
        if not arrow or not re.fullmatch(r"[\w-]+\.ini", name):
            raise ValueError(f"account_file needs '<src> -> <name>.ini': {entry!r}")
        src = (scenario_path.parent / src_raw).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"account_file source not found: {src}")
        resolved.append((src, name))
    return resolved


def parse_settings_line(spec: str) -> tuple[str, str, str]:
    """`[Section] key = value` of the decomp_extended key and of --setting."""
    m = re.fullmatch(r"\s*\[([^\]]+)\]\s*([^=\s]+)\s*=\s*(.*?)\s*", spec)
    if not m:
        raise ValueError(f"decomp_extended / --setting needs '[Section] key = value': {spec!r}")
    return m.group(1).strip(), m.group(2).strip(), m.group(3).strip()


def settings_file_names(ini_lines: list[tuple[str, str]]) -> list[str]:
    """The decomp_extended.ini names the game and its server look for: the [Data] decomp_extended
    value of the scenario's freelancer_ini lines of each side, else decomp_extended.ini. A side
    with the value none reads no file."""
    names: list[str] = []
    for side in ("freelancer_ini_client", "freelancer_ini_server"):
        name = "decomp_extended.ini"
        for kind, spec in ini_lines:
            m = re.fullmatch(r"\s*\[Data\]\s*decomp_extended\s*=\s*(\S+)\s*", spec, re.I)
            if m and kind in ("freelancer_ini", side):
                name = m.group(1)
        if name.lower() != "none" and name not in names:
            names.append(name)
    return names


# decomp_extended.ini lines of every run, before the scenario's own lines. The virtual clock stands
# still while the game polls the time, so the frame-rate cap has to sleep ([Graphics]
# frame_cap_sleep, false by default). A scenario that stages its own settings file with exe_file
# gets none of these lines. The plugins of the game and of FLServer are off unless a scenario
# names them with its own [Plugins] line. With heap_check the server needs half a minute to load all
# systems, so it loads them only in the scenarios that switch it on.
PROBE_SETTINGS = ["[Graphics] frame_cap_sleep = true", "[Plugins] game =",
                  "[Plugins] server =", "[Server] preload_systems = false"]
# The game's log of this working copy's runs, in the owner's local application data folder, so a
# run of another working copy does not write the same file.
SPEW_FILE = f"fl_probe_spew_{hashlib.sha1(str(REPO_ROOT).lower().encode()).hexdigest()[:8]}.txt"
# A single-player run's user folder (saves, PerfOptions.ini): [Paths] folders_beside_game puts
# documents_folder/user_folder into the staging folder (the folder above bin).
SP_PROFILE_SETTINGS = ["[Paths] folders_beside_game = true"]


def probe_settings(multiplayer: bool) -> list[str]:
    """The settings lines the runner writes beside the staged EXE before the scenario's. A
    multiplayer run keeps the probe's own user folders (FL_PROBE_USER_DIR), which
    folders_beside_game would bypass."""
    lines = PROBE_SETTINGS + [f"[Log] spew_file = {SPEW_FILE}"]
    return lines if multiplayer else lines + SP_PROFILE_SETTINGS


def run_profile(lines: list[str], multiplayer: bool) -> dict[str, Any]:
    """Where a run's game keeps its files, from the settings lines (later lines win): `user_dir`
    (None: the probe's multiplayer folders), `redirect` (the folder that the probe answers in place
    of the owner's, None without a need for one), `user_folder` and `spew_file` (the log in the local
    application data folder), `fresh` (emptied per run) and `isolated` (nothing shared with a run of
    another working copy)."""
    values: dict[tuple[str, str], str] = {}
    for spec in lines:
        section, key, value = parse_settings_line(spec)
        values[(section.lower(), key.lower())] = value.strip()
    user_folder = values.get(("paths", "user_folder")) or "Freelancer"
    documents = values.get(("paths", "documents_folder")) or "My Games"
    spew_file = values.get(("log", "spew_file")) or "FLSpew.txt"
    beside = values.get(("paths", "folders_beside_game"), "").lower() in ("true", "1", "yes")
    redirect = None if beside or multiplayer else SP_USER_DIR
    if multiplayer:
        user_dir = None
    elif beside:
        user_dir = STAGING_DIR / documents / user_folder
    else:
        user_dir = SP_USER_DIR / "Documents" / documents / user_folder
    return {"user_dir": user_dir, "redirect": redirect, "user_folder": user_folder, "spew_file": spew_file,
            "fresh": redirect is not None
                     or (user_dir is not None and documents == "My Games" and user_folder == "Freelancer"),
            "isolated": spew_file.lower() != "flspew.txt"}


def resolve_settings_file(scenario_lines: list[str], cli_lines: list[str], ini_lines: list[tuple[str, str]],
                          exe_files: list[tuple[Path, Path]]) -> list[tuple[Path, Path]]:
    """`decomp_extended = [Section] key = value` lines of the scenario and --setting lines of the
    command (which replace a scenario line of the same section and key): written into a
    decomp_extended.ini beside the staged EXE under each name that the game and its server read
    (settings_file_names). Its values take precedence over the data folder's file."""
    if not scenario_lines and not cli_lines:
        return []
    merged: dict[tuple[str, str], tuple[str, str, str]] = {}
    for spec in scenario_lines + cli_lines:
        section, key, value = parse_settings_line(spec)
        merged[(section.lower(), key.lower())] = (section, key, value)
    targets = [(STAGING_DIR / "bin" / name).resolve() for name in settings_file_names(ini_lines)]
    for dst in targets:
        if any(existing == dst for _, existing in exe_files):
            raise ValueError(f"decomp_extended lines and an exe_file both write {dst.name} beside the EXE")
    sections: dict[str, list[str]] = {}
    for section, key, value in merged.values():
        sections.setdefault(section, []).append(f"{key} = {value}")
    text = "; Written by fl_probe for this run (scenario decomp_extended lines, --setting).\r\n"
    for section, lines in sections.items():
        text += f"[{section}]\r\n" + "".join(line + "\r\n" for line in lines)
    src = STAGING_DIR / "fl_probe_exe_settings.ini"
    STAGING_DIR.mkdir(parents=True, exist_ok=True)
    src.write_text(text, encoding="latin1", newline="")
    return [(src, dst) for dst in targets]


DataAnchor = tuple[str, str, str]  # (section, key, value) of a data_insert or data_replace, lower case


def _normalize_ini_value(value: str) -> str:
    """An INI value for comparison: lower case, no spaces around the commas."""
    return ",".join(part.strip() for part in value.strip().lower().split(","))


def parse_data_anchor(text: str) -> DataAnchor:
    """`[Section] key = value` of a data_insert or data_replace."""
    match = re.fullmatch(r"\s*\[([^\]]+)\]\s*([^=\s][^=]*?)\s*=\s*(.*?)\s*", text)
    if match is None:
        raise ValueError(f"data_insert anchor must read '[Section] key = value': {text!r}")
    return (match.group(1).strip().lower(), match.group(2).lower(), _normalize_ini_value(match.group(3)))


def insert_into_section(base: str, added: str, anchor: DataAnchor, replace: bool = False) -> str:
    """base with added after the last line of the first section that matches the anchor (header
    and a `key = value` line, case-insensitive), ahead of blank and comment lines before the
    next header; with replace, added in place of the first `key = value` line of that section."""
    section, key, value = anchor
    lines = base.splitlines()
    headers = [i for i, raw in enumerate(lines) if raw.strip().startswith("[")] + [len(lines)]
    for start, end in zip(headers, headers[1:]):
        if lines[start].split(";", 1)[0].strip().lower() != f"[{section}]":
            continue
        for raw in lines[start + 1:end]:
            line = raw.split(";", 1)[0]
            if "=" not in line:
                continue
            line_key, line_value = line.split("=", 1)
            if line_key.strip().lower() == key and _normalize_ini_value(line_value) == value:
                break
        else:
            continue
        if replace:
            index = lines.index(raw, start + 1)
            return "\r\n".join(lines[:index] + added.splitlines() + lines[index + 1:]) + "\r\n"
        while end > start + 1 and lines[end - 1].split(";", 1)[0].strip() == "":
            end -= 1
        return "\r\n".join(lines[:end] + added.splitlines() + lines[end:]) + "\r\n"
    raise ValueError(f"data_{'replace' if replace else 'insert'}: no section [{section}] with '{key} = {value}'")


def data_destination(text: str) -> tuple[str, ...]:
    """The parts of a path below DATA in lower case."""
    path = Path(text.replace("\\", "/"))
    parts = tuple(p.lower() for p in path.parts)
    if path.is_absolute() or not parts or ".." in parts or "." in parts:
        raise ValueError(f"data_file destination must be a plain path below DATA: {text!r}")
    if parts[0] == "data":
        parts = parts[1:]
    if not parts:
        raise ValueError(f"data_file destination names no file: {text!r}")
    return parts


def resolve_data_files(scenario_path: Path, entries: list[tuple[str, str]]
                       ) -> dict[tuple[str, ...], tuple[Path | None, str, DataAnchor | None]]:
    """Resolve `data_file`, `data_append`, `data_prepend = <src> -> <dst>` and
    `data_insert`, `data_replace = <src> -> <dst> @ [Section] key = value` entries: src relative
    to the scenario folder, dst a path below the game's DATA folder (case-insensitive). The staged
    copy reads src instead of the game's file (`data_file`), or the game's file in text form
    followed by src (`data_append`), after src (`data_prepend`), with src at the end of the first
    section that matches the anchor (`data_insert`) or with src in place of the anchor's line in
    that section (`data_replace`). `data_remove = <dst>` leaves the game's file out."""
    resolved: dict[tuple[str, ...], tuple[Path | None, str, DataAnchor | None]] = {}
    for kind, entry in entries:
        if kind == "data_remove":
            resolved[data_destination(entry)] = (None, kind, None)
            continue
        if "->" not in entry:
            raise ValueError(f"{kind} needs '<src> -> <dst>': {entry!r}")
        src_raw, dst_raw = (p.strip() for p in entry.split("->", 1))
        anchor = None
        if kind in ("data_insert", "data_replace"):
            if "@" not in dst_raw:
                raise ValueError(f"{kind} needs '<src> -> <dst> @ [Section] key = value': {entry!r}")
            dst_raw, anchor_raw = (p.strip() for p in dst_raw.split("@", 1))
            anchor = parse_data_anchor(anchor_raw)
        src = Path(src_raw)
        src = src if src.is_absolute() else (scenario_path.parent / src).resolve()
        if not src.is_file():
            raise FileNotFoundError(f"data_file source not found: {src}")
        parts = data_destination(dst_raw)
        if kind == "data_append" and parts in resolved and resolved[parts][1] == "data_append":
            # Several data_append lines of one destination add their sources in order (any other
            # repeated destination: the last line wins).
            earlier = resolved[parts][0]
            resolved[parts] = ((earlier if isinstance(earlier, list) else [earlier]) + [src], kind, None)
            continue
        resolved[parts] = (src, kind, anchor)
    return resolved


def remove_data_overlay(staging_data: Path) -> None:
    """Remove a staged DATA folder built by build_data_overlay: junctions are unlinked, never
    entered, so nothing of the game's DATA folder is touched."""
    def remove_tree(folder: Path) -> None:
        for entry in folder.iterdir():
            if os.path.isjunction(entry) or entry.is_symlink():
                os.rmdir(entry) if entry.is_dir() else entry.unlink()
            elif entry.is_dir():
                remove_tree(entry)
            else:
                entry.unlink()
        folder.rmdir()
    if staging_data.is_dir() and not os.path.isjunction(staging_data) and not staging_data.is_symlink():
        remove_tree(staging_data)


def build_data_overlay(staging_data: Path, target_data: Path,
                       overlay: dict[tuple[str, ...], tuple[Path | None, str, DataAnchor | None]]) -> None:
    """Replace the staged DATA junction with a folder that reads as the game's DATA folder except
    for the overlay files: along each overlay path the folders are real, every other entry is a
    junction (folders) or a copy (files) of the game's own."""
    import _winapi

    if os.path.isjunction(staging_data) or staging_data.is_symlink():
        os.rmdir(staging_data)
    else:
        remove_data_overlay(staging_data)
    folders = {parts[:i] for parts in overlay for i in range(1, len(parts))}

    def write_overlay(dst: Path, game_file: Path | None, key: tuple[str, ...]) -> None:
        src, kind, anchor = overlay[key]
        if kind == "data_file":
            shutil.copy2(src, dst)
            return
        base = bini_to_text(game_file.read_bytes()) if game_file is not None else ""
        added = "\r\n".join(path.read_text(encoding="latin1") for path in (src if isinstance(src, list) else [src]))
        if kind in ("data_insert", "data_replace"):
            text = insert_into_section(base, added, anchor, replace=kind == "data_replace")
        elif kind == "data_append":
            text = base + "\r\n" + added
        else:
            text = added + "\r\n" + base
        dst.write_bytes(text.encode("latin1"))

    def build(real: Path, source: Path, prefix: tuple[str, ...]) -> None:
        real.mkdir()
        seen: set[str] = set()
        for entry in source.iterdir() if source.is_dir() else []:
            key = prefix + (entry.name.lower(),)
            seen.add(entry.name.lower())
            dst = real / entry.name
            if key in overlay and overlay[key][1] == "data_remove":
                continue
            if key in overlay:
                write_overlay(dst, entry, key)
            elif key in folders:
                build(dst, entry, key)
            elif entry.is_dir():
                _winapi.CreateJunction(str(entry), str(dst))
            else:
                shutil.copy2(entry, dst)
        # Overlay files and folders that the game's DATA folder does not have.
        for key in overlay:
            if key[:-1] == prefix and key[-1] not in seen:
                if overlay[key][1] == "data_remove":
                    raise ValueError(f"data_remove: no file {'/'.join(key)}")
                write_overlay(real / key[-1], None, key)
        for key in folders:
            if key[:-1] == prefix and key[-1] not in seen:
                build(real / key[-1], source / key[-1], key)

    build(staging_data, target_data, ())


def remove_staged_files(staged: list[Path]) -> None:
    staging_root = STAGING_DIR.resolve()
    for dst in staged:
        if dst.exists():
            dst.unlink()
        parent = dst.parent
        while parent != staging_root and parent.is_dir() and not any(parent.iterdir()):
            parent.rmdir()
            parent = parent.parent


def _parse_number(text: Any) -> int | float | None:
    if isinstance(text, bool):
        return None
    if isinstance(text, (int, float)):
        return text
    if not isinstance(text, str):
        return None
    try:
        return int(text.strip(), 0)
    except ValueError:
        pass
    try:
        return float(text.strip())
    except ValueError:
        return None


def check_expectations(
    events: list[dict[str, Any]], checks: list[tuple[str, str]]
) -> list[dict[str, Any]]:
    """Evaluate `[expect]` entries against the probe events.

    A key is `<event>.<field>` or `<event>.<type>.<field>`; it selects the first event with
    that `event` name (and that `type` or `kind` value), or with `#<n>` after the name or the
    type the n-th of them (counted from 1), with `#last` the last.
    The fields `min_count` and `max_count` compare the number of matching events instead.
    Numbers compare as numbers (hex allowed), other values as case-insensitive text; a value
    that starts with `>=`, `<=`, `>` or `<` compares the observed number with the number after it."""
    results: list[dict[str, Any]] = []
    for key, expected in checks:
        parts = key.split(".")
        if len(parts) < 2:
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "key needs <event>.<field>"})
            continue
        # The ordinal may follow the event name or the type: `idle_connect#2.conn` and
        # `idle_connect.refused#2.conn` both count among the events the key selects.
        field = parts[-1]
        selector = parts[:-1]
        ordinal = None
        for index, part in enumerate(selector):
            if "#" in part:
                selector[index], _, ordinal = part.partition("#")
        position: int | None = 1
        if ordinal is not None:
            last = ordinal.strip().lower() == "last"
            position = None if last else _parse_number(ordinal)
            if not last and (not isinstance(position, int) or position < 1):
                results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                                "detail": "the ordinal after # must be 1 or more, or last"})
                continue
        name = selector[0]
        type_filter = ".".join(selector[1:]) or None
        matching = [
            ev for ev in events
            if ev.get("event") == name
            and (type_filter is None or type_filter in (ev.get("type"), ev.get("kind")))
        ]
        if field in ("min_count", "max_count"):
            want = _parse_number(expected)
            if want is None:
                ok = False
            elif field == "min_count":
                ok = len(matching) >= want
            else:
                ok = len(matching) <= want
            results.append({"key": key, "expected": expected, "observed": len(matching), "ok": ok})
            continue
        if not matching or (position is not None and len(matching) < position):
            results.append({"key": key, "expected": expected, "observed": None, "ok": False,
                            "detail": "no matching event"})
            continue
        observed = matching[-1 if position is None else position - 1].get(field)
        comparison = next((op for op in (">=", "<=", ">", "<") if expected.strip().startswith(op)), None)
        if comparison is not None:
            limit = _parse_number(expected.strip()[len(comparison):].strip())
            got = _parse_number(observed)
            ok = limit is not None and got is not None and {
                ">=": got >= limit, "<=": got <= limit, ">": got > limit, "<": got < limit}[comparison]
            results.append({"key": key, "expected": expected, "observed": observed, "ok": ok})
            continue
        want_num = _parse_number(expected)
        got_num = _parse_number(observed)
        if want_num is not None and got_num is not None:
            ok = want_num == got_num
        elif "*" in expected:
            ok = fnmatch.fnmatchcase(str(observed).lower(), expected.lower().replace("[", "[[]"))
        else:
            # A value in a scenario file cannot have blanks at its ends.
            ok = str(observed).strip().lower() == expected.strip().lower()
        results.append({"key": key, "expected": expected, "observed": observed, "ok": ok})
    return results


def check_spew(spew_file: Path, checks: list[tuple[str, str]]) -> list[dict[str, Any]]:
    """Evaluate `spew.contains = <pattern>` (some line of the run's FLSpew.txt matches),
    `spew.lacks = <pattern>` (no line matches) and `spew.once = <pattern>` (exactly one line
    matches). `spew.order = <pattern>`: a line behind the one of the `spew.order` before it
    matches. `spew.known = <pattern>`: each line with WARNING or ERROR matches one of the
    `spew.known` patterns, which give one result together. A pattern matches a line that contains
    it, with `*` for any text and `?` for one character, case ignored."""
    lines = (spew_file.read_text(encoding="latin1", errors="replace").splitlines()
             if spew_file.is_file() else [])
    results: list[dict[str, Any]] = []
    order_start = 0

    def line_glob(pattern: str) -> str:
        return f"*{pattern.lower().replace('[', '[[]')}*"

    known = [line_glob(pattern) for key, pattern in checks if key == "spew.known"]
    if known:
        unknown = [line.strip() for line in lines if re.search(r"\b(WARNING|ERROR)\b", line)
                   and not any(fnmatch.fnmatchcase(line.lower(), glob) for glob in known)]
        results.append({"key": "spew.known", "expected": f"no line besides {len(known)} known kinds",
                        "ok": spew_file.is_file() and not unknown, "lines": len(unknown),
                        "observed": (unknown[0] if unknown else None) if spew_file.is_file() else "no FLSpew.txt"})
    for key, pattern in checks:
        if key == "spew.known":
            continue
        glob = line_glob(pattern)
        first = order_start if key == "spew.order" else 0
        numbers = [i for i in range(first, len(lines)) if fnmatch.fnmatchcase(lines[i].lower(), glob)]
        hits = [lines[i] for i in numbers]
        if key == "spew.order" and numbers:
            order_start = numbers[0] + 1
        if key in ("spew.contains", "spew.order"):
            ok = bool(hits)
        elif key == "spew.once":
            ok = len(hits) == 1
        else:
            ok = not hits
        if not spew_file.is_file():
            ok = False
        result = {"key": key, "expected": pattern, "ok": ok,
                  "observed": hits[0].strip() if hits else (None if spew_file.is_file() else "no FLSpew.txt")}
        if key == "spew.once":
            result["lines"] = len(hits)
        results.append(result)
    return results


def check_saved_character(server_user: Path, name: str, checks: list[tuple[str, str]]) -> list[dict[str, Any]]:
    """Evaluate the `save.contains` and `save.lacks` entries of `checks` against the character file
    of `name` in a server's user folder. Without the file every check fails."""
    saves = sorted(server_user.rglob(f"{server_account_dir_name(name)}.fl"))
    results: list[dict[str, Any]] = []
    for key, pattern in checks:
        if key in SAVE_KEYS:
            found = check_spew(saves[0] if saves else Path("no save"), [(SAVE_KEYS[key], pattern)])[0]
            results.append(dict(found, key=key, observed=found["observed"] if saves else "no character file"))
    return results


def parse_user_file_check(key: str, value: str) -> tuple[str, str]:
    """The file and the pattern of `user_file.contains` or `user_file.lacks = <file> -> <pattern>`."""
    name, arrow, pattern = (part.strip() for part in value.partition("->"))
    if not arrow or not name or not pattern:
        raise ValueError(f"{key} needs '<file> -> <pattern>': {value!r}")
    return name, pattern


def check_user_files(user_dir: Path, checks: list[tuple[str, str]]) -> list[dict[str, Any]]:
    """Evaluate `user_file.contains` and `user_file.lacks` entries against files below `user_dir`.
    A check of a missing file fails."""
    results: list[dict[str, Any]] = []
    for key, value in checks:
        name, pattern = parse_user_file_check(key, value)
        path = user_dir / name
        found = check_spew(path, [(USER_FILE_KEYS[key], pattern)])[0]
        results.append(dict(found, key=key, expected=value,
                            observed=found["observed"] if path.is_file() else f"no {name}"))
    return results


def file_digest(path: Path) -> str | None:
    if not path.is_file():
        return None
    return hashlib.sha256(path.read_bytes()).hexdigest()[:16]


def ensure_data_junction(staging_data: Path, target_data: Path) -> None:
    if not target_data.is_dir():
        raise FileNotFoundError(f"Repo DATA directory not found: {target_data}")

    if staging_data.exists():
        # Check if already pointing to target_data
        try:
            if os.path.realpath(str(staging_data)).lower() == os.path.realpath(str(target_data)).lower():
                return
        except OSError:
            pass
        # A DATA folder with overlay files left by an aborted run (build_data_overlay).
        if not os.path.isjunction(staging_data) and not staging_data.is_symlink() and staging_data.is_dir():
            remove_data_overlay(staging_data)
        # Remove stale junction/directory
        elif staging_data.is_symlink() or os.path.isdir(staging_data):
            subprocess.run(
                ["cmd.exe", "/d", "/c", "rmdir", str(staging_data)],
                check=True,
                capture_output=True,
                text=True,
            )

    res = subprocess.run(
        ["cmd.exe", "/d", "/c", "mklink", "/J", str(staging_data), str(target_data)],
        capture_output=True,
        text=True,
        check=False,
    )
    if res.returncode != 0 or not staging_data.exists():
        raise RuntimeError(
            f"Failed to create DATA directory junction ({staging_data} -> {target_data}): "
            f"{res.stdout}\n{res.stderr}"
        )


def patch_dacom_ini(src_text: str, lockable: bool = True) -> str:
    """The staged DACOM.INI: fl_probe.dll in [Libraries] and LOCKABLE_BACKBUFFER = true in
    [RenderPipeline]; with lockable False the key is left out (RP9 then allows multisampling,
    and screenshots, frame dissections and clips cannot lock the back buffer)."""
    lines = src_text.splitlines()
    out: list[str] = []
    cur_section = ""
    has_probe_dll = False
    has_lockable = False
    last_lib_idx = -1

    def flush_section_tail(sec: str) -> None:
        nonlocal has_probe_dll, has_lockable
        if sec == "libraries" and not has_probe_dll:
            insert_at = last_lib_idx + 1 if last_lib_idx >= 0 else len(out)
            out.insert(insert_at, "fl_probe.dll")
            has_probe_dll = True
        elif sec == "renderpipeline" and not has_lockable and lockable:
            out.append("LOCKABLE_BACKBUFFER = true")
            has_lockable = True

    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            flush_section_tail(cur_section)
            cur_section = stripped[1:-1].strip().lower()
            out.append(raw_line)
            last_lib_idx = len(out) - 1
            continue

        if cur_section == "libraries":
            if stripped.lower() == "fl_probe.dll":
                has_probe_dll = True
            out.append(raw_line)
            if stripped and not stripped.startswith(";"):
                last_lib_idx = len(out) - 1
            continue

        if cur_section == "renderpipeline":
            key_part = stripped.split("=", 1)[0].strip().lower() if "=" in stripped else ""
            if key_part == "lockable_backbuffer" and not stripped.startswith(";"):
                if lockable:
                    out.append("LOCKABLE_BACKBUFFER = true")
                has_lockable = True
                continue

        out.append(raw_line)

    flush_section_tail(cur_section)
    return "\r\n".join(out) + "\r\n"


def patch_freelancer_ini(src_text: str, login_char: str | None, intro_movies: bool | str = False) -> str:
    """The staged freelancer.ini: [Login] replaced, the intro movies off (all kept with
    intro_movies True, the first one with "first"), run_when_inactive on, and [ListServer] (with
    its comments, which name outside hosts) reduced to 127.0.0.1."""
    lines = src_text.splitlines()
    out: list[str] = []
    cur_section = ""
    skip_section = False
    movies_kept = 0

    for raw_line in lines:
        stripped = raw_line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            cur_section = stripped[1:-1].strip().lower()
            if cur_section == "login":
                skip_section = True
                continue
            skip_section = cur_section == "listserver"
            out.append(raw_line)
            if skip_section:
                out.append(f"hostname = {LOOPBACK_HOST}")
                out.append("port = 2300")
            continue

        if skip_section:
            continue

        if cur_section == "startup":
            key_part = stripped.split("=", 1)[0].strip().lower() if "=" in stripped else ""
            if key_part == "movie_file" and not stripped.startswith(";"):
                if not intro_movies or (intro_movies == "first" and movies_kept >= 1):
                    out.append(f"; {raw_line}")
                    continue
                movies_kept += 1

        out.append(raw_line)

    if login_char:
        out.append("")
        out.append("[Login]")
        out.append("name = SinglePlayer")
        out.append(f"char = {login_char}")

    return apply_ini_lines("\r\n".join(out), ["[Developer] run_when_inactive = true",
                                               "[Developer] allow_multiple_instances = true"])


class _SocketAddress(ctypes.Structure):
    _fields_ = [("lpSockaddr", ctypes.c_void_p), ("iSockaddrLength", ctypes.c_int)]


class _UnicastAddress(ctypes.Structure):
    pass


_UnicastAddress._fields_ = [("Length", ctypes.c_ulong), ("Flags", ctypes.c_ulong),
                            ("Next", ctypes.POINTER(_UnicastAddress)), ("Address", _SocketAddress)]


class _AdapterAddresses(ctypes.Structure):
    pass


# IP_ADAPTER_ADDRESSES up to OperStatus.
_AdapterAddresses._fields_ = [
    ("Length", ctypes.c_ulong), ("IfIndex", ctypes.c_ulong), ("Next", ctypes.POINTER(_AdapterAddresses)),
    ("AdapterName", ctypes.c_char_p), ("FirstUnicastAddress", ctypes.POINTER(_UnicastAddress)),
    ("FirstAnycastAddress", ctypes.c_void_p), ("FirstMulticastAddress", ctypes.c_void_p),
    ("FirstDnsServerAddress", ctypes.c_void_p), ("DnsSuffix", ctypes.c_wchar_p),
    ("Description", ctypes.c_wchar_p), ("FriendlyName", ctypes.c_wchar_p),
    ("PhysicalAddress", ctypes.c_ubyte * 8), ("PhysicalAddressLength", ctypes.c_ulong),
    ("Flags", ctypes.c_ulong), ("Mtu", ctypes.c_ulong), ("IfType", ctypes.c_ulong),
    ("OperStatus", ctypes.c_int)]


def own_addresses() -> list[tuple[str, bool]]:
    """This machine's own unicast addresses other than loopback, as the network guard reads them
    (GetAdaptersAddresses), each with whether its adapter is up; IPv4 and IPv6 as text."""
    flags = 0x2 | 0x4 | 0x8  # GAA_FLAG_SKIP_ANYCAST, _SKIP_MULTICAST, _SKIP_DNS_SERVER
    size = ctypes.c_ulong(32 * 1024)
    for _ in range(3):
        buffer = ctypes.create_string_buffer(size.value)
        rc = ctypes.windll.iphlpapi.GetAdaptersAddresses(0, flags, None, buffer, ctypes.byref(size))
        if rc != 111:  # ERROR_BUFFER_OVERFLOW
            break
    if rc != 0:
        raise RuntimeError(f"GetAdaptersAddresses failed ({rc})")
    found: list[tuple[str, bool]] = []
    adapter = ctypes.cast(buffer, ctypes.POINTER(_AdapterAddresses))
    while adapter:
        up = adapter.contents.OperStatus == 1
        unicast = adapter.contents.FirstUnicastAddress
        while unicast:
            sockaddr = unicast.contents.Address.lpSockaddr
            family = ctypes.c_ushort.from_address(sockaddr).value
            text = ""
            if family == socket.AF_INET:
                text = socket.inet_ntop(socket.AF_INET, ctypes.string_at(sockaddr + 4, 4))
            elif family == socket.AF_INET6:
                text = socket.inet_ntop(socket.AF_INET6, ctypes.string_at(sockaddr + 8, 16))
            if text and not is_loopback_name(text) and all(text != t for t, _ in found):
                found.append((text, up))
            unicast = unicast.contents.Next
        adapter = adapter.contents.Next
    return found


def own_ipv4_for_clients() -> str:
    """The address a client on this machine connects to: the first IPv4 address of an adapter
    that is up, link-local addresses (169.254.0.0/16) excluded."""
    for text, up in own_addresses():
        if up and ":" not in text and not text.startswith("169.254."):
            return text
    raise RuntimeError("This machine has no IPv4 address besides loopback; the multiplayer client "
                       "has no address to connect to.")


_IPV4_RE = re.compile(r"(?<![\d.])(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})(?![\d.])")
_HOST_KEY_RE = re.compile(r"^[\s;]*(hostname|host|server|listserver|address|url|ip)\s*=\s*([^;\s]+)", re.I)
_DOMAIN_RE = re.compile(
    r"\b(?:[a-z0-9-]+\.)+(?:com|net|org|info|biz|io|de|uk|ru|fr|us|eu|co|gg|tv|cc|edu|gov)\b", re.I)
_URL_RE = re.compile(r"\b[a-z][a-z0-9+.-]*://", re.I)
_SECTION_RE = re.compile(r"^\s*\[([^\]]*)\]")


def is_loopback_name(name: str) -> bool:
    name = name.strip().strip("[]").lower().rstrip(".")
    if name in ("localhost", "::1"):
        return True
    match = _IPV4_RE.fullmatch(name)
    return bool(match) and int(match.group(1)) == 127


def is_local_name(name: str, own: set[str]) -> bool:
    """Loopback, or one of this machine's own addresses (exact text)."""
    return is_loopback_name(name) or name.strip().strip("[]").lower() in own


def find_outside_hosts(text: str, own: set[str] | None = None) -> list[str]:
    """Everything in a configuration text that can name a host other than loopback and this
    machine's own addresses: IPv4 literals, values of host-like keys (commented ones included),
    domain names and URLs. The keys of a [Plugins] section (decomp_extended.ini) name plugins,
    not hosts."""
    own = own or set()
    found: list[str] = []
    section = ""
    for number, line in enumerate(text.splitlines(), 1):
        header = _SECTION_RE.match(line)
        if header:
            section = header.group(1).strip().lower()
        for match in _IPV4_RE.finditer(line):
            if all(int(g) <= 255 for g in match.groups()) and not is_local_name(match.group(0), own):
                found.append(f"line {number}: {match.group(0)}")
        key = _HOST_KEY_RE.match(line)
        if key and section != "plugins" and not is_local_name(key.group(2), own):
            found.append(f"line {number}: {key.group(1)} = {key.group(2)}")
        found.extend(f"line {number}: {m.group(0)}" for m in _DOMAIN_RE.finditer(line))
        found.extend(f"line {number}: URL {line.strip()[:80]!r}" for _ in _URL_RE.finditer(line))
    return found


def check_staged_hosts(files: list[Path]) -> None:
    """Refuses to start a process while a staged configuration file names a host other than
    loopback and this machine's own addresses."""
    own = {text.lower() for text, _ in own_addresses()}
    problems: list[str] = []
    for path in files:
        if path.is_file():
            text = path.read_bytes().decode("latin1")
            problems.extend(f"{path.name} {item}" for item in find_outside_hosts(text, own))
    if problems:
        raise RuntimeError("The staged configuration names hosts other than loopback and this "
                           "machine's own addresses; nothing was started: "
                           + "; ".join(sorted(set(problems))))


def staged_config_files(staging_bin: Path) -> list[Path]:
    """The configuration files of the staged folder (.ini, .cfg). flconfigdatabase.txt holds
    display driver versions and is not part of the check."""
    suffixes = {".ini", ".cfg"}
    return sorted(p for p in staging_bin.iterdir() if p.is_file() and p.suffix.lower() in suffixes)


def split_net_allow(checks: list[tuple[str, str]], prefix: str = "") -> tuple[list[str], list[tuple[str, str]]]:
    """The patterns of `<prefix>net_blocked.allow` entries, and the other checks."""
    allow: list[str] = []
    rest: list[tuple[str, str]] = []
    for key, value in checks:
        if key == f"{prefix}net_blocked.allow":
            allow.extend(p.strip() for p in value.split(",") if p.strip())
        else:
            rest.append((key, value))
    return allow, rest


def destination_matches(dest: str, pattern: str) -> bool:
    """A `net_blocked.allow` pattern: `*` stands for any text, `?` for one character, everything
    else (brackets of IPv6 addresses included) for itself; case is ignored."""
    regex = "".join(".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pattern.lower())
    return re.fullmatch(regex, dest.lower()) is not None


# Windows checks certificate revocation through WinHTTP (webio.dll, from cryptnet.dll) inside the
# game process when its certificate cache runs out: lookups of the CA's CRL and OCSP hosts. The
# guard refuses them like any other; they count as expected in every scenario.
OS_REVOCATION_CALLERS = {"webio.dll", "cryptnet.dll"}
OS_REVOCATION_HOSTS = ("crl*", "ocsp*")


def is_os_revocation_lookup(entry: dict[str, Any]) -> bool:
    """A refused lookup of a certificate revocation host by the Windows certificate code."""
    host = str(entry.get("dest", "")).split(":", 1)[0]  # a name, with or without a port
    return (str(entry.get("caller", "")).lower() in OS_REVOCATION_CALLERS
            and any(destination_matches(host, p) for p in OS_REVOCATION_HOSTS))


# FLHook, which the server loads by default, looks up the host name of each player's address. The
# guard refuses the lookup; it counts as expected in every scenario.
PLAYER_NAME_LOOKUPS = "*.in-addr.arpa*"


def net_guard_result(events: list[dict[str, Any]], allow: list[str]) -> dict[str, Any]:
    """The network guard of one process: installed, the refused attempts by destination, and
    those no `net_blocked.allow` pattern expects."""
    guard = next((ev for ev in events if ev.get("event") == "net_guard"), None)
    summary = next((ev for ev in reversed(events) if ev.get("event") == "net_guard_summary"), None)
    # The summary counts every refused attempt per destination; without it (a process that was
    # killed) the logged net_blocked lines are all there is.
    if summary is not None and "destinations" in summary:
        entries = [(d, int(d.get("count", 0))) for d in summary["destinations"]]
        count = int(summary.get("blocked", 0))
    else:
        entries = [(ev, 1) for ev in events if ev.get("event") == "net_blocked"]
        count = len(entries)
    destinations: dict[str, int] = {}
    unexpected: set[str] = set()
    for entry, times in entries:
        key = f"{entry.get('api')} {entry.get('dest')} ({entry.get('caller')})"
        destinations[key] = destinations.get(key, 0) + times
        if not is_os_revocation_lookup(entry) and not any(
            destination_matches(str(entry.get("dest", "")), p) for p in [*allow, PLAYER_NAME_LOOKUPS]
        ):
            unexpected.add(key)
    installed = bool(guard and guard.get("ok"))
    unlogged = count > sum(destinations.values())
    return {
        "installed": installed,
        "hooked": guard.get("hooked") if guard else 0,
        "blocked": count,
        "destinations": destinations,
        "unexpected": sorted(unexpected),
        "unlogged": unlogged,
        "ok": installed and not unexpected and not unlogged,
    }


def copy_if_newer(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_file():
        src_st = src.stat()
        dst_st = dst.stat()
        if dst_st.st_size == src_st.st_size and int(dst_st.st_mtime) == int(src_st.st_mtime):
            return
    shutil.copy2(src, dst)


# A game build that writes bin/ while a run copies it: a file younger than BIN_QUIET_SECONDS, one
# that cannot be read or one that changes during the copy stops the copy; staging tries again every
# BIN_RETRY_PAUSE seconds for BIN_RETRY_SECONDS, then fails.
BIN_QUIET_SECONDS = 2.0
BIN_RETRY_SECONDS = 60.0
BIN_RETRY_PAUSE = 3.0
BIN_RUNTIME_SUFFIXES = {".exe", ".dll", ".pdb"}
BIN_RUNTIME_EXACT = {"flconfigdatabase.txt", "newplayer.fl", "mpnewcharacter.fl"}


class BinChanging(Exception):
    """A file of the game binaries folder is being written."""


def _bin_state(path: Path) -> tuple[int, int] | None:
    try:
        st = path.stat()
    except OSError:
        return None
    return st.st_size, st.st_mtime_ns


def copy_bin_once(repo_bin: Path, staging_bin: Path, same_source: bool) -> None:
    """Copies the runtime files of `repo_bin` to `staging_bin`; raises BinChanging when a source file is young, unreadable or changes."""
    copies: list[tuple[Path, Path, bool]] = []
    for entry in sorted(repo_bin.iterdir()):
        if not entry.is_file():
            continue
        low = entry.name.lower()
        if entry.suffix.lower() in BIN_RUNTIME_SUFFIXES or low in BIN_RUNTIME_EXACT:
            copies.append((entry, staging_bin / entry.name, same_source))
    before = {src: _bin_state(src) for src, _, _ in copies}
    now = time.time_ns()
    for src, state in before.items():
        if state is None:
            raise BinChanging(f"{src.name} disappeared")
        age = (now - state[1]) / 1e9
        if age < BIN_QUIET_SECONDS:
            raise BinChanging(f"{src.name} was written {max(age, 0.0):.1f} s ago")
    for src, dst, only_newer in copies:
        try:
            if only_newer:
                copy_if_newer(src, dst)
            else:
                shutil.copy2(src, dst)
        except OSError as exc:
            if exc.filename and Path(exc.filename) == dst:
                raise RuntimeError(f"The staged file {dst} cannot be written ({exc.strerror}): a "
                                   f"game process from the staging folder may still run.") from exc
            raise BinChanging(f"{src.name} cannot be read ({exc.strerror})") from exc
        if _bin_state(src) != before[src]:
            raise BinChanging(f"{src.name} changed while it was copied")
    for src, _, _ in copies:
        if _bin_state(src) != before[src]:
            raise BinChanging(f"{src.name} changed while the folder was copied")


def stage_bin_files(repo_bin: Path, staging_bin: Path, same_source: bool,
                    retry_seconds: float | None = None, pause: float | None = None) -> None:
    """copy_bin_once, tried again while the folder is being written (one line says so), up to
    `retry_seconds` (default BIN_RETRY_SECONDS); then a RuntimeError names the file."""
    retry_seconds = BIN_RETRY_SECONDS if retry_seconds is None else retry_seconds
    pause = BIN_RETRY_PAUSE if pause is None else pause
    t0 = time.monotonic()
    announced = False
    while True:
        try:
            copy_bin_once(repo_bin, staging_bin, same_source)
            return
        except BinChanging as exc:
            if time.monotonic() - t0 >= retry_seconds:
                raise RuntimeError(
                    f"The game binaries folder {repo_bin} is being written (a build?): {exc}; "
                    f"staging gave up after {retry_seconds:.0f} s. Run again when the build is done."
                ) from exc
            if not announced:
                print(f"{repo_bin} is being written ({exc}); staging tries again for up to "
                      f"{retry_seconds:.0f} s", file=sys.stderr, flush=True)
                announced = True
            time.sleep(pause)


def stage_plugin_folder(repo_bin: Path, staging_bin: Path) -> None:
    """The DLLs and PDBs of bin/plugins (FLHook's own plugins) into the staged bin/plugins; a
    staged DLL or PDB that bin/plugins no longer has is removed. Other files of the staged folder
    (a test's DLL is removed after its run) stay. The settings that the plugins of an earlier run
    wrote (bin/config) are removed, so each run starts with the defaults or its own files."""
    shutil.rmtree(staging_bin / "config", ignore_errors=True)
    source = repo_bin / "plugins"
    target = staging_bin / "plugins"
    wanted = {entry.name.lower(): entry for entry in source.iterdir()
              if entry.is_file() and entry.suffix.lower() in (".dll", ".pdb")} if source.is_dir() else {}
    if target.is_dir():
        for entry in target.iterdir():
            if entry.is_file() and entry.suffix.lower() in (".dll", ".pdb") and entry.name.lower() not in wanted:
                entry.unlink()
    if wanted:
        target.mkdir(parents=True, exist_ok=True)
        for entry in wanted.values():
            copy_if_newer(entry, target / entry.name)


def prepare_staging(probe_dll: Path, login_char: str | None, repo_bin: Path, intro_movies: bool | str = False,
                    lockable: bool = True) -> Path:
    if not (repo_bin / "freelancer.exe").is_file():
        raise FileNotFoundError(f"Game binaries folder has no freelancer.exe: {repo_bin}")
    STAGING_DIR.mkdir(parents=True, exist_ok=True)
    ensure_data_junction(STAGING_DIR / "DATA", REPO_ROOT / "DATA")

    for root_file in ("EBUEula.dll", "EULA.RTF"):
        src = REPO_ROOT / root_file
        if not src.is_file():
            raise FileNotFoundError(f"Required root file missing: {src}")
        copy_if_newer(src, STAGING_DIR / root_file)

    staging_bin = STAGING_DIR / "bin"
    staging_bin.mkdir(parents=True, exist_ok=True)

    # A change of the source folder copies every file, so two builds whose files share size
    # and time stamp cannot mix.
    source_marker = staging_bin / ".bin_source"
    source_text = str(repo_bin.resolve())
    same_source = source_marker.is_file() and source_marker.read_text(encoding="utf-8") == source_text

    # An interrupted copy must not let the next run reuse the files of another folder.
    if not same_source:
        source_marker.unlink(missing_ok=True)
    stage_bin_files(repo_bin, staging_bin, same_source)
    stage_plugin_folder(repo_bin, staging_bin)
    source_marker.write_text(source_text, encoding="utf-8")

    shutil.copy2(probe_dll, staging_bin / "fl_probe.dll")

    dacom_src = (repo_bin / "DACOM.INI").read_text(encoding="latin1")
    (staging_bin / "DACOM.INI").write_text(patch_dacom_ini(dacom_src, lockable), encoding="latin1")

    fl_ini_src = (repo_bin / "freelancer.ini").read_text(encoding="latin1")
    (staging_bin / "freelancer.ini").write_text(
        patch_freelancer_ini(fl_ini_src, login_char, intro_movies), encoding="latin1"
    )

    dacom_srv = repo_bin / "dacomsrv.ini"
    if dacom_srv.is_file():
        (staging_bin / "dacomsrv.ini").write_text(
            patch_dacom_ini(dacom_srv.read_text(encoding="latin1")), encoding="latin1")

    check_staged_hosts(staged_config_files(staging_bin))
    return staging_bin


# The original installation's server for the compatibility pass: a copy of its EXE, DLLS and
# DATA folders, never the installation itself.
ORIGINAL_STAGING_DIR = STAGING_DIR / "original"


def copy_original(probe_dll: Path, source: Path) -> Path:
    """Copies the original installation's EXE, DLLS (Content.dll) and DATA folders (`source`) to
    `.staging/original/` (files that changed since the last copy), with the probe and a
    freelancer.ini whose [ListServer] is 127.0.0.1. Returns the copy's EXE folder."""
    target = ORIGINAL_STAGING_DIR
    for folder in ("EXE", "DLLS", "DATA"):
        src_root = source / folder
        for src in src_root.rglob("*"):
            if not src.is_file() or src.suffix.lower() == ".lnk":
                continue
            copy_if_newer(src, target / folder / src.relative_to(src_root))
    exe = target / "EXE"
    shutil.copy2(probe_dll, exe / "fl_probe.dll")
    fl_ini = (source / "EXE" / "freelancer.ini").read_text(encoding="latin1")
    (exe / "freelancer.ini").write_text(patch_freelancer_ini(fl_ini, None), encoding="latin1")
    return exe


def prepare_original_client(probe_dll: Path, source: Path) -> Path:
    """The staged copy of the original installation (copy_original) with a client that loads the
    probe before any other DLL. Returns the client's path."""
    if not (source / "EXE" / "freelancer.exe").is_file() or not (source / "DATA").is_dir():
        raise FileNotFoundError(f"original_client needs EXE/Freelancer.exe and DATA in {source}")
    exe = copy_original(probe_dll, source)
    # The probe is loaded already when DACOM reads its line in [Libraries]; the back buffer that can be
    # locked is for the screenshots.
    (exe / "dacom.ini").write_text(patch_dacom_ini((source / "EXE" / "dacom.ini").read_text(encoding="latin1")),
                                   encoding="latin1")
    check_staged_hosts(staged_config_files(exe))
    # The name must stay: RemoteServer.dll imports functions of freelancer.exe.
    client = exe / "Freelancer.exe"
    client.write_bytes(original_client.with_first_import((source / "EXE" / "freelancer.exe").read_bytes(),
                                                         *original_client.PROBE_IMPORT))
    return client


def prepare_original_server(probe_dll: Path, source: Path, libraries_off: list[str]) -> Path:
    """The staged copy of the original installation (copy_original) with the probe in its
    dacomsrv.ini and without the DACOM libraries named in `libraries_off`. Returns the copy's EXE
    folder."""
    if not (source / "EXE" / "flserver.exe").is_file() or not (source / "DATA").is_dir():
        raise FileNotFoundError(f"original_server needs EXE/FLServer.exe and DATA in {source}")
    exe = copy_original(probe_dll, source)
    off = {name.strip().lower() for name in libraries_off if name.strip()}
    dacom_lines = (source / "EXE" / "dacomsrv.ini").read_text(encoding="latin1").splitlines()
    kept = [line for line in dacom_lines if line.split(";", 1)[0].strip().lower() not in off]
    # The probe is the first library: the original's DebugLib.dll imports WSOCK32.dll, and the
    # network guard is to be in place before any other library loads.
    libraries = next((i for i, line in enumerate(kept) if line.strip().lower() == "[libraries]"), None)
    if libraries is None:
        raise ValueError(f"{source / 'EXE' / 'dacomsrv.ini'} has no [Libraries] section")
    kept.insert(libraries + 1, "fl_probe.dll")
    (exe / "dacomsrv.ini").write_text(patch_dacom_ini("\r\n".join(kept)), encoding="latin1")
    check_staged_hosts(staged_config_files(exe))
    return exe


def verify_png_file(path: Path, min_bytes: int = 1024) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected screenshot file missing: {path}")
    data = path.read_bytes()
    if len(data) < min_bytes:
        raise RuntimeError(f"Screenshot file suspiciously small ({len(data)} bytes): {path}")
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError(f"File is not a valid PNG signature: {path}")


def verify_jpeg_file(path: Path, min_bytes: int = 64) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected JPEG file missing: {path}")
    data = path.read_bytes()
    if len(data) < min_bytes:
        raise RuntimeError(f"JPEG file suspiciously small ({len(data)} bytes): {path}")
    if data[:3] != b"\xff\xd8\xff":
        raise RuntimeError(f"File is not a valid JPEG signature: {path}")


def verify_mp4_file(path: Path) -> None:
    if not path.is_file():
        raise FileNotFoundError(f"Expected video file missing: {path}")
    data = path.read_bytes()
    if len(data) < 4096:
        raise RuntimeError(f"Video file suspiciously small ({len(data)} bytes): {path}")
    if len(data) < 12 or data[4:8] != b"ftyp":
        raise RuntimeError(f"File is not a valid MP4 (missing ftyp box): {path}")


def _find_absolute_paths_in_json(obj: Any, path_prefix: str = "$") -> list[str]:
    hits: list[str] = []
    if isinstance(obj, str):
        if (
            re.match(r"^[A-Za-z]:[/\\]", obj)
            or obj.startswith("\\\\")
            or obj.startswith("/")
        ):
            hits.append(f"{path_prefix}={obj!r}")
    elif isinstance(obj, list):
        for idx, item in enumerate(obj):
            hits.extend(_find_absolute_paths_in_json(item, f"{path_prefix}[{idx}]"))
    elif isinstance(obj, dict):
        for key, val in obj.items():
            hits.extend(_find_absolute_paths_in_json(val, f"{path_prefix}.{key}"))
    return hits


def _resolve_bundle_asset(bundle_dir: Path, rel_path: str) -> Path:
    if not isinstance(rel_path, str) or not rel_path:
        raise RuntimeError(f"Invalid empty asset path in frame.json: {rel_path!r}")
    p = Path(rel_path)
    if p.is_absolute():
        raise RuntimeError(f"Absolute asset path not allowed in frame.json: {rel_path!r}")
    resolved_bundle = bundle_dir.resolve()
    resolved_asset = (resolved_bundle / p).resolve()
    try:
        resolved_asset.relative_to(resolved_bundle)
    except ValueError as exc:
        raise RuntimeError(f"Asset path escapes bundle directory: {rel_path!r}") from exc
    if not resolved_asset.is_file():
        raise FileNotFoundError(f"Referenced asset missing in bundle: {resolved_asset}")
    return resolved_asset


# Size limit of a frame_dissect bundle: about 250 draws with 1280x720 thumbnails at JPEG quality
# 80 and their masks come to about 20 MB.
FRAME_DISSECT_MAX_BYTES = 32 * 1024 * 1024


def verify_drawn_pixels(bundle_dir: Path, setting: str) -> None:
    """expect_drawn = <function>, <pixels>: the draws with the function in their call stack must have
    changed at least so many pixels of the frame in total."""
    function, minimum = (part.strip() for part in setting.rsplit(",", 1))
    data = json.loads((bundle_dir / "frame.json").read_text(encoding="utf-8"))
    draws = [dr for dr in data["draws"]
             if any(function == frame.get("function") for frame in dr.get("stack", []))]
    changed = sum(int(dr.get("changedPixels") or 0) for dr in draws)
    if changed < int(minimum):
        raise RuntimeError(f"{function} changed {changed} pixels in {len(draws)} draws, expected {minimum} or more")


def verify_frame_dissect_bundle(bundle_dir: Path) -> dict[str, Any]:
    bundle_root = bundle_dir.resolve()
    frame_json_path = bundle_root / "frame.json"
    if not frame_json_path.is_file():
        raise FileNotFoundError(f"Missing frame.json in bundle: {frame_json_path}")

    data = json.loads(frame_json_path.read_text(encoding="utf-8"))
    if data.get("schemaVersion") != 1:
        raise RuntimeError(f"Unexpected frame.json schemaVersion: {data.get('schemaVersion')!r}")
    if data.get("kind") != "fl-frame-capture":
        raise RuntimeError(f"Unexpected frame.json kind: {data.get('kind')!r}")

    abs_hits = _find_absolute_paths_in_json(data)
    if abs_hits:
        raise RuntimeError(f"Absolute host paths found in frame.json: {abs_hits[:5]}")

    cap = data.get("capture")
    stages = data.get("stages")
    draws = data.get("draws")
    if not isinstance(cap, dict) or not isinstance(stages, list) or not isinstance(draws, list):
        raise RuntimeError("frame.json missing capture, stages, or draws")

    draw_count = cap.get("drawCount")
    stage_count = cap.get("stageCount")
    if not isinstance(draw_count, int) or draw_count <= 0 or draw_count != len(draws):
        raise RuntimeError(f"drawCount mismatch: capture={draw_count!r}, len(draws)={len(draws)}")
    if not isinstance(stage_count, int) or stage_count <= 0 or stage_count != len(stages):
        raise RuntimeError(f"stageCount mismatch: capture={stage_count!r}, len(stages)={len(stages)}")

    verify_png_file(_resolve_bundle_asset(bundle_root, cap.get("final", "")))
    if cap.get("assemblyVideo") is not None:
        verify_mp4_file(_resolve_bundle_asset(bundle_root, cap["assemblyVideo"]))

    for st in stages:
        st_img = _resolve_bundle_asset(bundle_root, st.get("image", ""))
        if st_img.suffix.lower() in (".jpg", ".jpeg"):
            verify_jpeg_file(st_img, min_bytes=1024)
        else:
            verify_png_file(st_img)
    for dr in draws:
        verify_jpeg_file(_resolve_bundle_asset(bundle_root, dr.get("thumb", "")))
        verify_png_file(_resolve_bundle_asset(bundle_root, dr.get("mask", "")), min_bytes=64)

    total_bytes = sum(f.stat().st_size for f in bundle_root.rglob("*") if f.is_file())
    if total_bytes > FRAME_DISSECT_MAX_BYTES:
        raise RuntimeError(
            f"Frame dissect bundle exceeds the {FRAME_DISSECT_MAX_BYTES // (1024 * 1024)} MB budget "
            f"({total_bytes} bytes): {bundle_root}"
        )

    try:
        display_dir = bundle_root.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        display_dir = bundle_root.name

    return {
        "dir": display_dir,
        "draw_count": draw_count,
        "stage_count": stage_count,
        "total_bytes": total_bytes,
        "total_mb": round(total_bytes / (1024.0 * 1024.0), 3),
    }


def describe_process_windows(pid: int) -> list[str]:
    """Visible top-level windows of a process with their child texts, e.g. a modal dialog that
    holds the game thread."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)

    def window_text(hwnd: int) -> str:
        buf = ctypes.create_unicode_buffer(512)
        user32.GetWindowTextW(ctypes.c_void_p(hwnd), buf, 512)
        return buf.value

    def class_name(hwnd: int) -> str:
        buf = ctypes.create_unicode_buffer(256)
        user32.GetClassNameW(ctypes.c_void_p(hwnd), buf, 256)
        return buf.value

    found: list[str] = []

    def on_top(hwnd: int, _: int) -> bool:
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
        if owner.value != pid or not user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            return True
        texts: list[str] = []

        def on_child(child: int, _: int) -> bool:
            text = window_text(child)
            if text:
                texts.append(text)
            return True

        user32.EnumChildWindows(ctypes.c_void_p(hwnd), enum_proc(on_child), None)
        line = f"[{class_name(hwnd)}] {window_text(hwnd)!r}"
        if texts:
            line += ": " + " | ".join(texts)
        found.append(line)
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return found


# A native dialog window (class #32770: a message box the probe does not answer, an assertion
# or crash dialog) of the game or the server that stays open this long ends the run.
DIALOG_POLL_SECONDS = 0.5
DIALOG_HOLD_SECONDS = 3.0


def process_dialogs(pid: int) -> list[str]:
    """The visible dialog windows (#32770) of a process, each as its title and child texts."""
    return [line for line in describe_process_windows(pid) if line.startswith("[#32770]")]


class DialogWatch:
    """Polls the dialogs of the game (and the server): the first one seen open for
    DIALOG_HOLD_SECONDS in a row is the reason to end the run."""

    def __init__(self) -> None:
        self.first_seen: dict[str, float] = {}

    def held(self, pids: list[int]) -> str | None:
        now = time.monotonic()
        seen: set[str] = set()
        for pid in pids:
            try:
                lines = process_dialogs(pid)
            except OSError:
                lines = []
            for line in lines:
                key = f"{pid}: {line}"
                seen.add(key)
                self.first_seen.setdefault(key, now)
                if now - self.first_seen[key] >= DIALOG_HOLD_SECONDS:
                    return line
        self.first_seen = {k: v for k, v in self.first_seen.items() if k in seen}
        return None


def read_probe_events(log_path: Path) -> list[dict[str, Any]]:
    events: list[dict[str, Any]] = []
    if not log_path.is_file():
        return events
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if line:
            events.append(json.loads(line))
    return events


def message_box_report(log_path: Path) -> str:
    boxes = [ev for ev in read_probe_events(log_path) if ev.get("event") == "message_box"]
    if not boxes:
        return ""
    return " Message boxes the probe answered: " + "; ".join(
        f"{ev.get('caption')!r}: {ev.get('text')!r} -> {ev.get('answer')}" for ev in boxes
    )


# ---------------------------------------------------------------------------
# Multiplayer runs: FLServer.exe and freelancer.exe on this machine, joined over 127.0.0.1
# ---------------------------------------------------------------------------

MP_DEFAULT_PORT = 2402
MP_ACCOUNT_SEED = "fl_probe_mp_account"
# Per-user folders of the two processes; created before and removed after every run.
MP_SERVER_USER_DIR = STAGING_DIR / "fl_probe_mp_server"
MP_CLIENT_USER_DIR = STAGING_DIR / "fl_probe_mp_client"
# User folders of a single-player run without [Paths] folders_beside_game.
SP_USER_DIR = STAGING_DIR / "fl_probe_sp_user"
# Seconds the server gets after the client's max_seconds before its own watchdog closes it.
MP_SERVER_EXTRA_SECONDS = 120.0
MP_SERVER_READY_TIMEOUT = 180.0
MP_SERVER_CLOSE_TIMEOUT = 60.0


def md5_account_text(data: bytes) -> str:
    """CMD5Hash::AsString: the four state words of the MD5 digest as "%08x-%08x-%08x-%08x"."""
    words = struct.unpack("<4I", hashlib.md5(data).digest())
    return "-".join(f"{w:08x}" for w in words)


def mp_account() -> tuple[str, str]:
    """The fixed multiplayer account of the client: MPAccountName and MPAccountNameSig (the MD5
    of the name text), the pair CPlayerAccount::VerifyAccount accepts."""
    name = md5_account_text(MP_ACCOUNT_SEED.encode("ascii"))
    return name, md5_account_text(name.encode("ascii"))


def mp_user_data_dir(user_dir: Path) -> Path:
    """<CSIDL_PERSONAL>\\My Games\\Freelancer as the probe's SHGetFolderPathA answer gives it."""
    return user_dir / "Documents" / "My Games" / "Freelancer"


def server_config_bytes(name: str, description: str, max_players: int) -> bytes:
    """FLServer.cfg version 3 (ServerConfigDlg.cpp), field by field: InternetAccessible is 0, so
    the server does not register with a list server."""
    def wide(text: str, chars: int) -> bytes:
        raw = text.encode("utf-16-le")[: (chars - 1) * 2]
        return raw + b"\0" * (chars * 2 - len(raw))
    return (struct.pack("<i", 3) + wide(name, 0x21) + wide(description, 0x81) + wide("", 0x11)
            + struct.pack("<??i?", True, False, max_players, True))


def port_is_free(port: int) -> bool:
    for kind in (socket.SOCK_DGRAM, socket.SOCK_STREAM):
        with socket.socket(socket.AF_INET, kind) as sock:
            try:
                sock.bind((LOOPBACK_HOST, port))
            except OSError:
                return False
    return True


def running_processes(names: set[str]) -> list[tuple[str, int]]:
    """(image name, pid) of the running processes with one of the given image names."""
    res = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True,
                         check=False)
    found: list[tuple[str, int]] = []
    for row in csv.reader(res.stdout.splitlines()):
        if len(row) >= 2 and row[0].lower() in names:
            found.append((row[0], int(row[1])))
    return found


GAME_PROCESS_NAMES = {"freelancer.exe", "flserver.exe"}
# How long a multiplayer run waits for the server of the run before to exit.
OTHER_SERVER_WAIT_S = 20.0
SW_SHOWNOACTIVATE = 4
SW_SHOWMINNOACTIVE = 7


def no_activate_startupinfo(show: int) -> subprocess.STARTUPINFO:
    """Start information whose first ShowWindow shows the window without activating it."""
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = show
    return info


def report_other_game_processes() -> list[dict[str, Any]]:
    """Game processes running before a run (the owner's games, or a run's left over): listed and
    left alone; the runner only ever ends processes it started."""
    found = [{"name": name, "pid": pid} for name, pid in running_processes(GAME_PROCESS_NAMES)]
    if found:
        listing = ", ".join(f"{p['name']} {p['pid']}" for p in found)
        print(f"note: game processes running before the run (not touched): {listing}", file=sys.stderr)
    return found


def refuse_other_servers(processes: list[dict[str, Any]], wait_s: float = OTHER_SERVER_WAIT_S) -> None:
    """A multiplayer scenario selects the first row of the server list. Another FLServer on this
    machine is in that list too, and the test would join it and create a character there. A server
    that is about to exit gets wait_s seconds."""
    servers = [p["pid"] for p in processes if p["name"].lower() == "flserver.exe"]
    deadline = time.monotonic() + wait_s
    while servers and time.monotonic() < deadline:
        time.sleep(0.5)
        servers = [pid for _, pid in running_processes({"flserver.exe"})]
    if servers:
        listing = ", ".join(str(pid) for pid in servers)
        raise RuntimeError(f"FLServer.exe is already running (process {listing}): the test "
                           "client could join it. Close it first; nothing was started.")


class InputDisturber:
    """--disturb: real-looking input aimed at the game's window during a run, to show that input
    isolation keeps it out. Posted messages (mouse moves, clicks, wheel, key presses of W, A, S,
    D, Space, Escape, Enter, F1, characters) to the game window every 15 ms and sent ones (from
    this thread, so they arrive as input sent from another thread) every 150 ms. No SendInput:
    real input goes to whatever window is in front, which may be another program."""

    WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x0100, 0x0101, 0x0102
    WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP = 0x0200, 0x0201, 0x0202
    WM_RBUTTONDOWN, WM_RBUTTONUP, WM_MOUSEWHEEL = 0x0204, 0x0205, 0x020A
    KEYS = [0x57, 0x41, 0x53, 0x44, 0x20, 0x1B, 0x0D, 0x70]

    def __init__(self, pid: int):
        import threading
        self.pid = pid
        self.stop_event = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.posted = 0
        self.sent = 0
        self.foreground_seen = 0
        self.window_found_s: float | None = None

    def start(self) -> None:
        self.thread.start()

    def stop(self) -> dict[str, Any]:
        self.stop_event.set()
        self.thread.join(timeout=5)
        return {"posted": self.posted, "sent": self.sent,
                "game_foreground_samples": self.foreground_seen, "window_found_s": self.window_found_s}

    def _game_window(self) -> int | None:
        user32 = ctypes.windll.user32
        enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
        best: list[tuple[int, int]] = []

        def on_top(hwnd: int, _: int) -> bool:
            owner = ctypes.c_ulong()
            user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
            if owner.value == self.pid and user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
                rect = (ctypes.c_long * 4)()
                user32.GetClientRect(ctypes.c_void_p(hwnd), rect)
                best.append(((rect[2] - rect[0]) * (rect[3] - rect[1]), hwnd))
            return True

        user32.EnumWindows(enum_proc(on_top), None)
        return max(best)[1] if best else None

    def _run(self) -> None:
        import random
        user32 = ctypes.windll.user32
        user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
        user32.SendMessageTimeoutW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t,
                                               ctypes.c_ssize_t, ctypes.c_uint, ctypes.c_uint,
                                               ctypes.c_void_p]
        user32.GetForegroundWindow.restype = ctypes.c_void_p
        rng = random.Random(5)
        t0 = time.monotonic()
        hwnd: int | None = None
        tick = 0
        while not self.stop_event.wait(0.015):
            if hwnd is None or not user32.IsWindow(ctypes.c_void_p(hwnd)):
                hwnd = self._game_window()
                if hwnd is None:
                    continue
                if self.window_found_s is None:
                    self.window_found_s = round(time.monotonic() - t0, 2)
            tick += 1
            x, y = rng.randrange(0, 1024), rng.randrange(0, 768)
            point = (y << 16) | x
            key = self.KEYS[tick % len(self.KEYS)]
            batch = [(self.WM_MOUSEMOVE, 0, point)]
            if tick % 4 == 0:
                batch += [(self.WM_KEYDOWN, key, 1), (self.WM_CHAR, ord("x"), 1), (self.WM_KEYUP, key, 0xC0000001)]
            if tick % 6 == 0:
                batch += [(self.WM_LBUTTONDOWN, 1, point), (self.WM_LBUTTONUP, 0, point)]
            if tick % 9 == 0:
                batch += [(self.WM_RBUTTONDOWN, 2, point), (self.WM_RBUTTONUP, 0, point),
                          (self.WM_MOUSEWHEEL, (120 << 16), point)]
            for message, wparam, lparam in batch:
                if user32.PostMessageW(ctypes.c_void_p(hwnd), message, wparam, lparam):
                    self.posted += 1
            if tick % 10 == 0:
                result = ctypes.c_size_t()
                for message, wparam, lparam in ((self.WM_MOUSEMOVE, 0, point), (self.WM_KEYDOWN, key, 1),
                                                (self.WM_KEYUP, key, 0xC0000001)):
                    if user32.SendMessageTimeoutW(ctypes.c_void_p(hwnd), message, wparam, lparam, 0x0002, 200,
                                                  ctypes.byref(result)):
                        self.sent += 1
            if user32.GetForegroundWindow() == hwnd:
                self.foreground_seen += 1


def post_close_to_process(pid: int) -> int:
    """Posts WM_CLOSE to the visible top-level windows of one process, except a console window,
    whose end would end the process without its own shutdown; returns their number."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    posted = 0

    def on_top(hwnd: int, _: int) -> bool:
        nonlocal posted
        owner = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            class_name = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(ctypes.c_void_p(hwnd), class_name, 64)
            if class_name.value in ("ConsoleWindowClass", "PseudoConsoleWindow"):
                return True
            user32.PostMessageW(ctypes.c_void_p(hwnd), 0x0010, None, None)
            posted += 1
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return posted


def security_alert_windows() -> list[str]:
    """Titles of visible top-level windows of a Windows Firewall prompt ("Windows Security
    Alert"), which a program receiving on a network address can raise."""
    user32 = ctypes.windll.user32
    enum_proc = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    titles: list[str] = []

    def on_top(hwnd: int, _: int) -> bool:
        if user32.IsWindowVisible(ctypes.c_void_p(hwnd)):
            buffer = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(ctypes.c_void_p(hwnd), buffer, 256)
            if "security alert" in buffer.value.lower() or "firewall" in buffer.value.lower():
                titles.append(buffer.value)
        return True

    user32.EnumWindows(enum_proc(on_top), None)
    return titles


def read_probe_events_partial(log_path: Path) -> list[dict[str, Any]]:
    """The complete lines of a log another process is still writing."""
    events: list[dict[str, Any]] = []
    if not log_path.is_file():
        return events
    for line in log_path.read_text(encoding="utf-8", errors="replace").splitlines():
        try:
            events.append(json.loads(line))
        except json.JSONDecodeError:
            pass
    return events


class MultiplayerServer:
    """FLServer.exe started by the runner with the probe (role server) on 127.0.0.1:<port>."""

    def __init__(self, staging_bin: Path, scenario_path: Path, log_path: Path, trace_path: Path,
                 port: int, max_seconds: float, overrides: list[tuple[str, str]]):
        self.staging_bin = staging_bin
        self.scenario_path = scenario_path
        self.log_path = log_path
        self.trace_path = trace_path
        self.console_path = log_path.with_name(log_path.name.replace(".server.log.jsonl", ".server_console.txt"))
        self.port = port
        self.max_seconds = max_seconds
        self.overrides = overrides
        self.proc: subprocess.Popen | None = None
        self.exit_code: int | None = None
        self.killed = False
        self.windows_at_kill: list[str] = []
        self.ready_seconds: float | None = None
        self.close_seconds: float | None = None
        # The server's own freelancer.ini (freelancer_ini_server / freelancer_ini_client lines).
        self.freelancer_ini: Path | None = None
        # FLServer.cfg's player limit (mp_max_players).
        self.max_players = 4

    def start(self) -> None:
        exe = self.staging_bin / "FLServer.exe"
        if not exe.is_file():
            raise FileNotFoundError(f"Staged FLServer.exe missing: {exe}")
        accts = mp_user_data_dir(MP_SERVER_USER_DIR) / "Accts" / "MultiPlayer"
        accts.mkdir(parents=True, exist_ok=True)
        cfg = server_config_bytes("fl_probe", "fl_probe test server", self.max_players)
        (accts / "FLServer.cfg").write_bytes(cfg)
        texts = [cfg[4:4 + 0x42].decode("utf-16-le"), cfg[0x46:0x46 + 0x102].decode("utf-16-le")]
        problems = [p for t in texts for p in find_outside_hosts(t)]
        if problems:
            raise RuntimeError(f"FLServer.cfg names hosts other than loopback: {problems}")
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
        env["FL_PROBE_ROLE"] = "server"
        env["FL_PROBE_SCENARIO"] = str(self.scenario_path)
        env["FL_PROBE_LOG"] = str(self.log_path)
        env["FL_PROBE_TRACE"] = str(self.trace_path)
        env["FL_PROBE_USER_DIR"] = str(MP_SERVER_USER_DIR)
        if self.freelancer_ini is not None:
            env["FL_PROBE_FREELANCER_INI"] = str(self.freelancer_ini)
        settings = [f"{k}={v}" for k, v in self.overrides if k != "max_seconds"]
        settings.append(f"max_seconds={self.max_seconds + MP_SERVER_EXTRA_SECONDS:.0f}")
        env["FL_PROBE_SET"] = ";".join(settings)
        # The server starts minimised without activation; server_window = shown (the scenario's
        # [probe] or --set) shows it without activation instead.
        shown = getattr(self, "shown", False) or any(
            k == "server_window" and v.lower() == "shown" for k, v in self.overrides)
        show = SW_SHOWNOACTIVATE if shown else SW_SHOWMINNOACTIVE
        # /c: the configuration above without the dialog; /p: the port; /l: the console log.
        self.proc = subprocess.Popen([str(exe), "/c", f"/p{self.port}", f"/l{self.console_path}"],
                                     cwd=str(self.staging_bin), env=env,
                                     startupinfo=no_activate_startupinfo(show))

    def wait_ready(self) -> None:
        """Waits for the probe's dplay_host event (the DirectPlay session is hosted)."""
        assert self.proc is not None
        t0 = time.monotonic()
        while time.monotonic() - t0 < MP_SERVER_READY_TIMEOUT:
            code = self.proc.poll()
            events = read_probe_events_partial(self.log_path)
            guard = next((ev for ev in events if ev.get("event") == "net_guard"), None)
            if guard is not None and not guard.get("ok"):
                raise RuntimeError(f"The server's network guard is incomplete. Log: {self.log_path}")
            host = next((ev for ev in events if ev.get("event") == "dplay_host"), None)
            if host is not None:
                if not host.get("ok"):
                    raise RuntimeError(f"The server could not host the session ({host.get('hr')}). "
                                       f"Log: {self.log_path}")
                self.ready_seconds = round(time.monotonic() - t0, 1)
                return
            if code is not None:
                self.exit_code = code
                raise RuntimeError(f"FLServer.exe ended with code {code} before hosting."
                                   f"{message_box_report(self.log_path)} Log: {self.log_path}")
            time.sleep(0.1)
        raise RuntimeError(f"FLServer.exe did not host within {MP_SERVER_READY_TIMEOUT:.0f} s. "
                           f"Windows: {describe_process_windows(self.proc.pid)} Log: {self.log_path}")

    def stop(self) -> None:
        """WM_CLOSE to the server's window, then a wait; a server that does not end is killed
        (only this process, which the runner started)."""
        if self.proc is None or self.proc.poll() is not None:
            if self.proc is not None:
                self.exit_code = self.proc.returncode
            return
        post_close_to_process(self.proc.pid)
        t0 = time.monotonic()
        try:
            self.exit_code = self.proc.wait(timeout=MP_SERVER_CLOSE_TIMEOUT)
            self.close_seconds = round(time.monotonic() - t0, 2)
            return
        except subprocess.TimeoutExpired:
            pass
        self.windows_at_kill = describe_process_windows(self.proc.pid)
        self.killed = True
        self.proc.kill()
        self.exit_code = self.proc.wait(timeout=10)


# The server's log lines about connections without login (decomp_extended.ini [Connections]).
SERVER_LIMIT_LINES = [
    ("refused", re.compile(r"connect from \S+ refused", re.I)),
    ("login_timeout", re.compile(r"closed: no login within", re.I)),
    ("pending_evicted", re.compile(r"closed: pending limit", re.I)),
    ("blocked", re.compile(r"address \S+ blocked for", re.I)),
    ("unblocked", re.compile(r"address \S+ unblocked", re.I)),
]
IDLE_MAX_CONNECTIONS = 16


class IdleConnections:
    """idle_connect.exe beside a multiplayer run: `idle_connections` DirectPlay connections to
    the server that send nothing, held for `idle_hold_seconds` after the last connect."""

    def __init__(self, probe_meta: dict[str, str], log_dir: Path, file_stem: str, port: int):
        self.count = int(probe_meta.get("idle_connections", "0"))
        if not 1 <= self.count <= IDLE_MAX_CONNECTIONS:
            raise ValueError(f"idle_connections must be 1..{IDLE_MAX_CONNECTIONS}: {self.count}")
        self.hold_seconds = float(probe_meta.get("idle_hold_seconds", "30"))
        if not 0 <= self.hold_seconds <= 600:
            raise ValueError(f"idle_hold_seconds must be 0..600: {self.hold_seconds}")
        self.spacing_ms = int(probe_meta.get("idle_spacing_ms", "200"))
        self.source = probe_meta.get("idle_source", "").strip()
        if self.source and not re.fullmatch(r"127\.\d{1,3}\.\d{1,3}\.\d{1,3}", self.source):
            raise ValueError(f"idle_source must be in 127.0.0.0/8: {self.source}")
        self.port = port
        self.log_path = log_dir / f"{file_stem}.idle.jsonl"
        self.probe_log_path = log_dir / f"{file_stem}.idle_probe.log.jsonl"
        self.output_path = log_dir / f"{file_stem}.idle_output.txt"
        self.proc: subprocess.Popen | None = None
        self.exit_code: int | None = None
        self.killed = False
        self.started_at: float | None = None

    def start(self, probe_dll: Path) -> None:
        exe = build_idle_connect()
        for stale in (self.log_path, self.probe_log_path):
            if stale.exists():
                stale.unlink()
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
        env["FL_PROBE_LOG"] = str(self.probe_log_path)
        args = [str(exe), str(probe_dll), str(self.port), str(self.count), f"{self.hold_seconds:g}",
                str(self.spacing_ms), str(self.log_path)]
        if self.source:
            args.append(self.source)
        self.started_at = time.monotonic()
        with self.output_path.open("wb") as out:
            self.proc = subprocess.Popen(args, cwd=str(BUILD_DIR), env=env, stdout=out,
                                         stderr=subprocess.STDOUT,
                                         creationflags=subprocess.CREATE_NO_WINDOW)

    def finish(self) -> None:
        """Waits for the helper's end (its hold time and closes); kills it past that."""
        if self.proc is None:
            return
        budget = self.count * 11.0 + self.spacing_ms * self.count / 1000.0 + self.hold_seconds + 20.0
        remaining = max(5.0, budget - (time.monotonic() - (self.started_at or time.monotonic())))
        try:
            self.exit_code = self.proc.wait(timeout=remaining)
        except subprocess.TimeoutExpired:
            self.killed = True
            self.proc.kill()
            self.exit_code = self.proc.wait(timeout=10)

    def summarize(self, server: MultiplayerServer, checks: list[tuple[str, str]],
                  net_allow: list[str]) -> dict[str, Any]:
        """The helper's events and the server's limit lines (`server_limit` with kind), checked
        against the `idle.` keys of [expect]."""
        events = read_probe_events_partial(self.log_path) if self.log_path.is_file() else []
        lines: list[dict[str, Any]] = []
        if server.console_path.is_file():
            for text in server.console_path.read_bytes().decode("utf-8", errors="replace").splitlines():
                for kind, pattern in SERVER_LIMIT_LINES:
                    if pattern.search(text):
                        lines.append({"event": "server_limit", "kind": kind, "text": text.strip()})
                        break
        expect_results = check_expectations(events + lines, checks)
        probe_events = read_probe_events_partial(self.probe_log_path) if self.probe_log_path.is_file() else []
        guard = net_guard_result(probe_events, net_allow)
        summary = next((ev for ev in events if ev.get("event") == "idle_summary"), None)
        return {
            "log": str(self.log_path),
            "probe_log": str(self.probe_log_path),
            "count": self.count,
            "hold_seconds": self.hold_seconds,
            "source": self.source or None,
            "exit_code": self.exit_code,
            "killed": self.killed,
            "summary": summary,
            "connections": [ev for ev in events if ev.get("event") in ("idle_connect", "idle_closed")
                            and ev.get("kind") != "started"],
            "server_limit_lines": lines,
            "expect": expect_results,
            "net_guard_installed": guard["installed"],
            "net_blocked_unexpected": guard["unexpected"],
            "passed": (self.exit_code == 0 and not self.killed and summary is not None
                       and guard["installed"] and all(r["ok"] for r in expect_results)),
        }


def second_player_steps(steps: list[dict[str, str]], default_name: str) -> str:
    """The [second_step_N] or [third_step_N] sections as the steps file of second_player.exe: one line
    per step, the action, then key=value fields, separated by tabs. select_character gets the default
    name."""
    lines = []
    for number, step in enumerate(steps):
        action = step.get("action", "").strip()
        if not re.fullmatch(r"[a-z_]+", action):
            raise ValueError(f"second player step {number}: action must be a name: {action!r}")
        fields = {key: value for key, value in step.items() if key not in ("action", "info")}
        if action == "select_character":
            fields.setdefault("name", default_name)
        for key, value in fields.items():
            if "\t" in value:
                raise ValueError(f"second player step {number}: {key} has a tab")
        lines.append("\t".join([action, *(f"{key}={value}" for key, value in fields.items())]))
    return "".join(line + "\n" for line in lines)


class SecondPlayer:
    """second_player.exe beside a multiplayer run: a logged-in player that carries out the
    [<role>_step_N] sections of the scenario."""

    def __init__(self, probe_meta: dict[str, str], steps: list[dict[str, str]], scenario_dir: Path,
                 log_dir: Path, file_stem: str, port: int, server_log: Path, client_log: Path,
                 role: str = "second"):
        self.role = role
        self.name = probe_meta.get(f"{role}_name", f"fl_probe_{role}").strip()
        if not 1 <= len(self.name) <= 23:
            raise ValueError(f"{role}_name must have 1 to 23 letters: {self.name!r}")
        self.admin = parse_flag(probe_meta, f"{role}_admin")
        self.until_shutdown = parse_flag(probe_meta, f"{role}_until_shutdown")
        self.character: Path | None = None
        character = probe_meta.get(f"{role}_character", "").strip()
        if character:
            self.character = (scenario_dir / character).resolve()
            if not self.character.is_file():
                raise FileNotFoundError(f"{role}_character not found: {self.character}")
        # Made as mp_account makes the client's.
        self.account = md5_account_text(f"fl_probe {role} player".encode("ascii"))
        self.steps_text = second_player_steps(steps, self.name)
        self.port = port
        self.server_log = server_log
        self.client_log = client_log
        self.steps_path = log_dir / f"{file_stem}.{role}_steps.txt"
        self.log_path = log_dir / f"{file_stem}.{role}.jsonl"
        self.probe_log_path = log_dir / f"{file_stem}.{role}_probe.log.jsonl"
        self.output_path = log_dir / f"{file_stem}.{role}_output.txt"
        self.proc: subprocess.Popen | None = None
        self.exit_code: int | None = None
        self.killed = False
        for stale in (self.log_path, self.probe_log_path):
            if stale.exists():
                stale.unlink()

    def stage(self, user_dir: Path | None = None) -> None:
        """The account in the server's user folder, when the scenario gives it a character or
        admin rights; otherwise the login creates it."""
        if self.character is None and not self.admin:
            return
        account_dir = stage_account_folder(self.account, user_dir)
        if self.character is not None:
            text = rename_mp_character(self.character.read_text(encoding="latin1"), self.name)
            target = account_dir / f"{server_account_dir_name(self.name)}.fl"
            target.write_text(text, encoding="latin1", newline="\r\n")
        if self.admin:
            (account_dir / "admin").write_bytes(b"")

    def start(self, staging_bin: Path) -> None:
        exe, module = build_second_player()
        # Windows finds remoteserver.dll and the DLLs it needs in the folder of the program. A program
        # that runs cannot be replaced: the third player uses the copy of the second.
        staged_exe = staging_bin / exe.name
        if self.role == PLAYER_ROLES[0] or not staged_exe.is_file():
            shutil.copy2(exe, staged_exe)
        self.steps_path.write_text(self.steps_text, encoding="utf-8", newline="\n")
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("FL_PROBE_")}
        env["FL_PROBE_LOG"] = str(self.probe_log_path)
        # The staged fl_probe.dll: DACOMsrv.ini names it, so the program must not load another copy.
        args = [str(staged_exe), str(staging_bin / "fl_probe.dll"), str(module), str(self.port), str(self.steps_path),
                str(self.log_path), self.account, str(self.server_log), str(self.client_log)]
        with self.output_path.open("wb") as out:
            self.proc = subprocess.Popen(args, cwd=str(staging_bin), env=env, stdin=subprocess.PIPE,
                                         stdout=out, stderr=subprocess.STDOUT,
                                         creationflags=subprocess.CREATE_NO_WINDOW)

    def finish(self) -> None:
        """Ends the program (its standard input closes) and waits for it; kills it after 15 s. With
        <role>_until_shutdown the server is gone already and the steps end by themselves."""
        if self.proc is None:
            return
        if self.until_shutdown:
            try:
                self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                pass
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.exit_code = self.proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            self.killed = True
            self.proc.kill()
            self.exit_code = self.proc.wait(timeout=10)

    def summarize(self, checks: list[tuple[str, str]], net_allow: list[str]) -> dict[str, Any]:
        """The program's events, checked against the `<role>.` keys of [expect]. The run passes
        only when every step was carried out."""
        events = read_probe_events_partial(self.log_path) if self.log_path.is_file() else []
        probe_events = read_probe_events_partial(self.probe_log_path) if self.probe_log_path.is_file() else []
        guard = net_guard_result(probe_events, net_allow)
        expect_results = check_expectations(events, [(k, v) for k, v in checks if k not in SAVE_KEYS])
        expect_results += check_saved_character(self.log_path.parent / "server_user", self.name, checks)
        summary = next((ev for ev in events if ev.get("event") == "summary"), None)
        return {
            "role": self.role,
            "log": str(self.log_path),
            "probe_log": str(self.probe_log_path),
            "output": str(self.output_path),
            "name": self.name,
            "exit_code": self.exit_code,
            "killed": self.killed,
            "summary": summary,
            "step_failed": next((ev for ev in events if ev.get("event") == "step_failed"), None),
            "expect": expect_results,
            "net_guard_installed": guard["installed"],
            "net_blocked_unexpected": guard["unexpected"],
            "passed": (self.exit_code == 0 and not self.killed and summary is not None
                       and guard["installed"] and not guard["unexpected"]
                       and all(r["ok"] for r in expect_results)),
        }


def describe_second_player(second: dict[str, Any]) -> str:
    """One line: how far the player came."""
    total = second.get("summary") or {}
    text = (f"{second['role']} player: {total.get('steps_done')} of {total.get('steps')} steps, "
            f"{total.get('kind', 'no summary')}, exit code {second['exit_code']}")
    failed = second.get("step_failed")
    if failed:
        text += f"; step {failed.get('step')} ({failed.get('kind')}): {failed.get('reason')}"
    return text


def print_idle_connections(idle: dict[str, Any]) -> None:
    """One line per connection of idle_connect.exe and the server's limit lines."""
    total = idle.get("summary") or {}
    print(f"idle connections: {idle['count']} (accepted {total.get('accepted')}, refused {total.get('refused')}, "
          f"no answer {total.get('no_answer')}, closed by the server {total.get('closed_by_server')}, "
          f"held to the end {total.get('held_to_end')})")
    for ev in idle.get("connections", []):
        if ev.get("event") == "idle_connect":
            print(f"  connection {ev.get('conn')}: {ev.get('kind')} at {ev.get('t_ms')} ms (hr {ev.get('hr')})")
        else:
            print(f"  connection {ev.get('conn')}: closed by the {ev.get('kind')} at {ev.get('t_ms')} ms, "
                  f"held {ev.get('held_ms')} ms (hr {ev.get('hr')})")
    for line in idle.get("server_limit_lines", []):
        print(f"  server: {line['text']}")


def print_net_blocked(summary: dict[str, Any]) -> None:
    """The `net_blocked: <n>` lines of a run summary (client and, in multiplayer, server)."""
    sides = [("", summary)]
    if summary.get("server"):
        sides.append(("server ", summary["server"]))
    for label, side in sides:
        print(f"{label}net_blocked: {side['net_blocked']}")
        for key, count in sorted(side["net_blocked_destinations"].items()):
            mark = "not expected" if key in side["net_blocked_unexpected"] else "expected"
            print(f"  {count:4d} x {key} [{mark}]")


def foreground_frames(events: list[dict[str, Any]]) -> list[list[int | None]]:
    """The frame ranges `[first, last]` in which a game window was the real foreground window
    (`foreground` events; `last` is None when the run ended in front)."""
    ranges: list[list[int | None]] = []
    for ev in events:
        if ev.get("event") != "foreground":
            continue
        if ev.get("value"):
            ranges.append([ev.get("frame"), None])
        elif ranges and ranges[-1][1] is None:
            ranges[-1][1] = ev.get("frame")
    return ranges


def summarize_mp_server(server: MultiplayerServer, checks: list[tuple[str, str]],
                        allow: list[str]) -> dict[str, Any]:
    """The server side of a multiplayer run: exit, network guard (net_blocked.allow of [expect]
    and server.net_blocked.allow), the `server.` checks and the trace."""
    events = read_probe_events_partial(server.log_path)
    server_allow, checks = split_net_allow(checks)
    guard = net_guard_result(events, allow + server_allow)
    # server.spew.contains / lacks / once: lines of FLServer's console log (the server's log
    # lines, plugin lines included).
    spew_checks = [(k, v) for k, v in checks if k in SPEW_KEYS]
    checks = [(k, v) for k, v in checks if k not in SPEW_KEYS]
    expect_results = check_expectations(events, checks)
    expect_results += [dict(result, key="server." + result["key"])
                       for result in check_spew(server.console_path, spew_checks)]
    kinds = {ev.get("event") for ev in events}
    missing = [name for name in ("dll_attach", "net_guard", "dplay_host", "server_first_frame")
               if name not in kinds]
    trace: dict[str, Any] | None = None
    if server.trace_path.is_file():
        trace_events = read_probe_events_partial(server.trace_path)
        counts: dict[str, int] = {}
        for ev in trace_events:
            counts[ev.get("event", "?")] = counts.get(ev.get("event", "?"), 0) + 1
        trace = {"path": str(server.trace_path), "lines": len(trace_events), "events": counts}
    clean_exit = server.exit_code == 0 and not server.killed
    faults, heap_errors = fault_events(events)
    return {
        "log": str(server.log_path),
        "console_log": str(server.console_path),
        "trace": trace,
        "port": server.port,
        "ready_s": server.ready_seconds,
        "close_s": server.close_seconds,
        "foreground_frames": foreground_frames(events),
        "exit_code": server.exit_code,
        "killed": server.killed,
        "windows_at_kill": server.windows_at_kill,
        "missing_events": missing,
        "message_boxes": [ev for ev in events if ev.get("event") == "message_box"],
        "registry_writes": [ev for ev in events if ev.get("event") == "registry_write"],
        "expect": expect_results,
        "faults": faults,
        "heap_errors": heap_errors,
        "net_blocked": guard["blocked"],
        "net_blocked_destinations": guard["destinations"],
        "net_blocked_unexpected": guard["unexpected"],
        "passed": (clean_exit and not missing and guard["ok"] and not faults and not heap_errors
                   and all(r["ok"] for r in expect_results)),
    }


def fault_events(events: list[dict[str, Any]]) -> tuple[list[dict[str, Any]], list[dict[str, Any]]]:
    """The `fault` events (fault_log) and the failed heap checks (heap_check) of a probe log."""
    faults = [ev for ev in events if ev.get("event") == "fault"]
    heap_errors = [ev for ev in events if ev.get("event") in ("heap_check", "heap_check_quit")
                   and not ev.get("ok", True)]
    return faults, heap_errors


def parse_window_size(text: str | None) -> tuple[int, int] | None:
    """[probe] window_size = <width>, <height>: the game's window size for one run."""
    if not text or not text.strip():
        return None
    parts = [p.strip() for p in text.replace("x", ",").split(",") if p.strip()]
    if len(parts) != 2 or not all(p.isdigit() for p in parts):
        raise ValueError(f"window_size needs <width>, <height>: {text!r}")
    width, height = int(parts[0]), int(parts[1])
    if width < 640 or height < 480:
        raise ValueError(f"window_size below 640 x 480: {text!r}")
    return width, height


def write_window_size(perf_path: Path, base: bytes | None, size: tuple[int, int]) -> None:
    """Writes PerfOptions.ini with `[Display] size` replaced by the run's window size (the rest of
    the file as `base` has it; without a file only the [Display] section)."""
    text = base.decode("latin1") if base is not None else ""
    lines = text.splitlines()
    out: list[str] = []
    section = ""
    written = False
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("[") and stripped.endswith("]"):
            if section == "display" and not written:
                out.append(f"size= {size[0]}, {size[1]}")
                written = True
            section = stripped[1:-1].strip().lower()
        elif section == "display" and stripped.lower().split("=", 1)[0].strip() == "size":
            if not written:
                out.append(f"size= {size[0]}, {size[1]}")
                written = True
            continue
        out.append(line)
    if not written:
        if section != "display":
            out.append("[Display]")
        out.append(f"size= {size[0]}, {size[1]}")
    perf_path.parent.mkdir(parents=True, exist_ok=True)
    perf_path.write_bytes(("\r\n".join(out) + "\r\n").encode("latin1"))


def prepare_mp_user_dirs() -> None:
    """Fresh per-user folders for server and client; the client gets a copy of the owner's
    PerfOptions.ini (read only), so it renders as in single-player runs."""
    for folder in (MP_SERVER_USER_DIR, MP_CLIENT_USER_DIR):
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir(parents=True)
    owner_perf = get_user_freelancer_dir() / "PerfOptions.ini"
    if owner_perf.is_file():
        client_data = mp_user_data_dir(MP_CLIENT_USER_DIR)
        client_data.mkdir(parents=True, exist_ok=True)
        shutil.copy2(owner_perf, client_data / "PerfOptions.ini")


# mp_character: a prepared character for the runner's server. The server's accounts.cfg holds
# the server id, from which the client's account (the fixed MP_ACCOUNT_SEED one) gets the
# account name it logs in with; with this fixture accounts.cfg that name is MP_FIXTURE_ACCOUNT.
MP_FIXTURE_DIR = Path(__file__).resolve().parent / "scenarios" / "mpchar"
MP_FIXTURE_ACCOUNT = "9c22227a-79bcaa4a-afe1c775-1cf27827"
# The items of li_fighter_li01.fl, the least that mp_item_characters can give a character.
MP_ITEM_CHARACTER_MIN = 18
# The account of mp_offline_character, on which nobody logs in.
MP_OFFLINE_ACCOUNT = "0f0f0f0f-0f0f0f0f-0f0f0f0f-0f0f0f0f"
# The account folder's "name" file: the name's UTF-16 units XOR this key (AccountNameFileXorKey).
MP_ACCOUNT_NAME_KEY = 0x2E6E


def _account_crc_table() -> list[int]:
    """Server_AccountCRC's table (AccountFiles.cpp): crc width 31, poly 0x8005, reflected."""
    def reflect(value: int, bits: int) -> int:
        result = value
        for i in range(bits):
            mask = 1 << (bits - i - 1)
            result = (result | mask) if (value >> i) & 1 else (result & ~mask)
        return result & 0xFFFFFFFF
    top = 1 << 30
    mask = ((top - 1) * 2 + 1) | 1
    table = []
    for index in range(256):
        work = (reflect(index, 8) & 0xFF) << 23
        for _ in range(8):
            work = (((work << 1) ^ 0x8005) if work & top else (work << 1)) & 0xFFFFFFFF
        table.append(reflect(work, 31) & mask)
    return table


_ACCOUNT_CRC_TABLE = _account_crc_table()


def server_account_dir_name(name: str) -> str:
    """Server_HashedName: "%02x-%08x" of the name's length and the byte-swapped CRC of the
    lowercased UTF-16 name; the name of an account folder and of a character file."""
    crc = 0
    for b in name.lower().encode("utf-16-le"):
        crc = _ACCOUNT_CRC_TABLE[(crc & 0xFF) ^ b] ^ (crc >> 8)
    crc &= 0x7FFFFFFF
    return "%02x-%08x" % (len(name), int.from_bytes(crc.to_bytes(4, "little"), "big"))


def mp_character_name(text: str) -> str:
    """The character name of a plain-text character file: the [Player] `name` line, UTF-16
    units as four hex digits each."""
    for line in text.splitlines():
        key, sep, value = line.partition("=")
        if sep and key.strip().lower() == "name":
            raw = value.strip()
            if not raw or len(raw) % 4 or any(c not in "0123456789abcdefABCDEF" for c in raw):
                raise ValueError(f"mp_character: the name line is not hex UTF-16: {raw!r}")
            return "".join(chr(int(raw[i:i + 4], 16)) for i in range(0, len(raw), 4))
    raise ValueError("mp_character: the file has no name line")


def rename_mp_character(text: str, name: str) -> str:
    """The plain-text character file with another character name."""
    mp_character_name(text)
    lines = text.splitlines()
    for index, line in enumerate(lines):
        if line.partition("=")[0].strip().lower() == "name":
            lines[index] = "name = " + "".join(f"{ord(c):04x}" for c in name)
            break
    return "\n".join(lines) + "\n"


def stage_account_folder(account: str, user_dir: Path | None = None) -> Path:
    """The folder of an account with its "name" file in the server's user folder."""
    root = mp_user_data_dir(user_dir or MP_SERVER_USER_DIR) / "Accts" / "MultiPlayer"
    account_dir = root / server_account_dir_name(account)
    account_dir.mkdir(parents=True, exist_ok=True)
    (account_dir / "name").write_bytes(b"".join(
        struct.pack("<H", ord(c) ^ MP_ACCOUNT_NAME_KEY) for c in account))
    return account_dir


def parse_flag(probe_meta: dict[str, str], key: str) -> bool:
    """[probe] <key> = true | false (default false)."""
    value = probe_meta.get(key, "").strip().lower()
    if value not in ("", "true", "false"):
        raise ValueError(f"{key} must be true or false: {value!r}")
    return value == "true"


def stage_mp_account(user_dir: Path | None = None, account: str = MP_FIXTURE_ACCOUNT) -> Path:
    """Writes an account (by default the one of the client) into the server's user folder before
    the server starts: the fixture accounts.cfg and the account folder with its "name" file.
    Returns the account folder."""
    account_dir = stage_account_folder(account, user_dir)
    shutil.copy2(MP_FIXTURE_DIR / "accounts.cfg", account_dir.parent / "accounts.cfg")
    return account_dir


def stage_mp_character(src: Path, user_dir: Path | None = None, account: str = MP_FIXTURE_ACCOUNT) -> Path:
    """The account of stage_mp_account and the prepared character's file (plain text, which the
    server reads as it reads its own FLS1 files) under its Server_HashedName file name."""
    text = src.read_text(encoding="latin1")
    char_name = mp_character_name(text)
    account_dir = stage_mp_account(user_dir, account)
    target = account_dir / f"{server_account_dir_name(char_name)}.fl"
    shutil.copy2(src, target)
    return target


def parse_item_counts(value: str) -> list[int]:
    """mp_item_characters: the number of items of each character."""
    counts = [int(part) for part in value.split(",")] if value.strip() else []
    if len(counts) > 5 or any(count < MP_ITEM_CHARACTER_MIN for count in counts):
        raise ValueError(f"mp_item_characters needs up to 5 numbers from {MP_ITEM_CHARACTER_MIN}: {value!r}")
    return counts


def stage_mp_item_characters(counts: list[int], user_dir: Path | None = None) -> None:
    """mp_item_characters: copies of li_fighter_li01.fl named Probe_Miner1 and so on, each filled up
    with single units of its first commodity. The server lists the first one first."""
    account_dir = stage_mp_account(user_dir)
    base = (MP_FIXTURE_DIR / "li_fighter_li01.fl").read_text(encoding="latin1")
    high, low = re.search(r"(?m)^tstamp = (\d+),(\d+)$", base).groups()
    cargo = re.search(r"(?m)^cargo = (\d+), .*\n", base)
    items = len(re.findall(r"(?m)^(?:equip|cargo) = ", base))
    for index, count in enumerate(counts):
        name = f"Probe_Miner{index + 1}"
        text = base.replace(cargo.group(0),
                            cargo.group(0) + f"cargo = {cargo.group(1)}, 1, , , 0\n" * (count - items), 1)
        text = text.replace(f"tstamp = {high},{low}", f"tstamp = {int(high) - index},{low}", 1)
        (account_dir / f"{server_account_dir_name(name)}.fl").write_text(
            rename_mp_character(text, name), encoding="latin1")


def stage_mp_admin(user_dir: Path | None = None) -> Path:
    """mp_admin = true: the account of stage_mp_account with the empty "admin" marker file,
    which CAccount::InitFromFolder reads as admin rights (the chat command /teleport)."""
    marker = stage_mp_account(user_dir) / "admin"
    marker.write_bytes(b"")
    return marker


def stage_mp_account_files(files: list[tuple[Path, str]], user_dir: Path | None = None) -> None:
    """account_file: copies the files into the account folder of stage_mp_account."""
    account_dir = stage_mp_account(user_dir)
    for src, name in files:
        shutil.copy2(src, account_dir / name)


def parse_mp_admin(probe_meta: dict[str, str], multiplayer: bool) -> bool:
    """[probe] mp_admin = true | false (default false); true needs a multiplayer scenario."""
    value = probe_meta.get("mp_admin", "").strip().lower()
    if value in ("", "false"):
        return False
    if value != "true":
        raise ValueError(f"mp_admin must be true or false: {value!r}")
    if not multiplayer:
        raise ValueError("mp_admin needs multiplayer = true")
    if probe_meta.get("original_server", "").strip():
        raise ValueError("mp_admin needs the decomp's server (no original_server)")
    return True


def remove_mp_user_dirs(keep_in: Path | None) -> None:
    """Copies both user folders (accounts, FLServer.cfg, the game's FLSpew.txt logs) to
    keep_in/server_user and keep_in/client_user (when given), then removes them."""
    for folder, name in ((MP_SERVER_USER_DIR, "server_user"), (MP_CLIENT_USER_DIR, "client_user")):
        if keep_in is not None:
            target = keep_in / name
            if target.exists():
                shutil.rmtree(target)
            if folder.is_dir():
                shutil.copytree(folder, target)
        if folder.exists():
            shutil.rmtree(folder, ignore_errors=True)


def run_scenario(scenario_path: Path, *args: Any, **kwargs: Any) -> dict[str, Any]:
    """Runs a scenario (see _run_scenario) while holding the tree lock and, when the run needs it,
    the machine lock; `lock_wait_s` in the summary is the time spent waiting for them."""
    global LAST_LOCK_WAIT_S
    try:
        what = f"run {Path(scenario_path).resolve().relative_to(REPO_ROOT).as_posix()}"
    except ValueError:
        what = f"run {Path(scenario_path).name}"
    with probe_locks(what):
        while True:
            try:
                summary = _run_scenario(scenario_path, *args, lock_what=what, **kwargs)
                break
            except OtherGameInstance as exc:
                # A game that refuses a second instance (one staged by a runner from before
                # allow_multiple_instances, or a build without the key) runs: wait for it, then
                # run again.
                LAST_LOCK_WAIT_S += wait_for_other_game(
                    exc.pids, max(0.0, LOCK_WAIT_SECONDS - LAST_LOCK_WAIT_S))
    summary["lock_wait_s"] = round(LAST_LOCK_WAIT_S, 1)
    return summary


# freelancer.exe refuses a second instance on the machine (the named mutex "FreelancerClient" of
# Client/Core/Main.cpp) and exits at once with code 1, unless its freelancer.ini has [Developer]
# allow_multiple_instances = true, which the runner writes into every staged freelancer.ini.
OTHER_INSTANCE_SECONDS = 5.0


class OtherGameInstance(RuntimeError):
    """The client exited with code 1 at its start while another freelancer.exe ran (a game of a
    runner or build without allow_multiple_instances)."""

    def __init__(self, pids: list[int]):
        self.pids = pids
        super().__init__(f"another game instance is running (freelancer.exe {', '.join(map(str, pids))})")


def other_game_clients(own_pid: int | None = None) -> list[int]:
    return [pid for _, pid in running_processes({"freelancer.exe"}) if pid != own_pid]


def wait_for_other_game(pids: list[int], wait_seconds: float) -> float:
    """Waits until no other freelancer.exe runs (one line says so); returns the seconds waited,
    raises ProbeLockTimeout after `wait_seconds`."""
    t0 = time.monotonic()
    print(f"another game instance is running (freelancer.exe {', '.join(map(str, pids))}) and the "
          f"game refused to start (that game's freelancer.ini has no [Developer] "
          f"allow_multiple_instances = true, or the build lacks the key); waiting for it to end, up "
          f"to {wait_seconds / 60:.0f} min, then running again", file=sys.stderr, flush=True)
    while other_game_clients():
        if time.monotonic() - t0 >= wait_seconds:
            raise probe_lock.ProbeLockTimeout(
                f"Another game instance (freelancer.exe {', '.join(map(str, other_game_clients()))}) "
                f"still runs after {wait_seconds / 60:.1f} min; the game refuses a second instance.")
        time.sleep(1.0)
    return time.monotonic() - t0


def original_folder(value: str) -> Path:
    """The folder of an original installation (original_server, original_client). A work tree of git
    without this folder uses the one of the main working copy."""
    path = Path(value)
    if path.is_absolute():
        return path.resolve()
    git_file = REPO_ROOT / ".git"
    if not (REPO_ROOT / path).exists() and git_file.is_file():
        git_dir = Path(git_file.read_text(encoding="utf-8").partition("gitdir:")[2].strip())
        return (git_dir.parents[2] / path).resolve()
    return (REPO_ROOT / path).resolve()


def start_client(args: list[str], cwd: Path, env: dict[str, str], low_integrity: bool) -> Any:
    """Starts the client, its window shown without activation; the original client with the low
    integrity level, so that it can write only to the folders marked for the run."""
    if low_integrity:
        return original_client.LowIntegrityProcess(args, str(cwd), env, SW_SHOWNOACTIVATE)
    return subprocess.Popen(args, cwd=str(cwd), env=env, startupinfo=no_activate_startupinfo(SW_SHOWNOACTIVATE))


def _run_scenario(
    scenario_path: Path,
    out_dir: Path | None = None,
    force_build: bool = False,
    timeout_override: float | None = None,
    bin_dir: Path | None = None,
    expect_set: str | None = None,
    run_label: str | None = None,
    probe_overrides: list[str] | None = None,
    disturb: bool = False,
    settings: list[str] | None = None,
    window_flag: bool = True,
    lock_what: str | None = None,
) -> dict[str, Any]:
    scenario_path = scenario_path.resolve()
    other_processes = report_other_game_processes()
    if not scenario_path.is_file():
        raise FileNotFoundError(f"Scenario file not found: {scenario_path}")

    parsed = parse_scenario(scenario_path)
    probe_meta: dict[str, str] = parsed["probe"]
    # --set key=value: [probe] settings that replace the scenario's (runner and probe).
    overrides: list[tuple[str, str]] = []
    for item in probe_overrides or []:
        key, sep, value = item.partition("=")
        if not sep or not key.strip() or ";" in item:
            raise ValueError(f"--set needs key=value without ';': {item!r}")
        if key.strip().lower() == "test_plugin":  # one more plugin; only the runner reads the key
            parsed["test_plugins"].append(value.strip())
            continue
        overrides.append((key.strip().lower(), value.strip()))
        probe_meta[key.strip().lower()] = value.strip()
    steps: list[dict[str, str]] = parsed["steps"]
    expect_sets: dict[str, list[tuple[str, str]]] = parsed["expect_sets"]
    if expect_set and expect_set.lower() not in expect_sets:
        raise ValueError(
            f"Scenario has no [expect.{expect_set}] section; sets: {sorted(k for k in expect_sets if k)}"
        )
    checks = list(expect_sets.get("", []))
    if expect_set:
        checks += expect_sets[expect_set.lower()]
    # Multiplayer: `server.<event>.<field>` checks apply to the server's log.
    server_checks = [(k[len("server."):], v) for k, v in checks if k.startswith("server.")]
    # `idle.<event>.<field>` checks apply to idle_connect.exe's log and the server's limit lines.
    idle_checks = [(k[len("idle."):], v) for k, v in checks if k.startswith("idle.")]
    # `socket.<event>.<field>` checks apply to the answers of the server's port (server_socket).
    socket_checks = [(k[len("socket."):], v) for k, v in checks if k.startswith("socket.")]
    # `second.<event>.<field>` and `third....` checks apply to the log of this player's second_player.exe.
    player_checks = {role: [(k[len(role) + 1:], v) for k, v in checks if k.startswith(f"{role}.")]
                     for role in PLAYER_ROLES}
    checks = [(k, v) for k, v in checks
              if not k.startswith(("server.", "idle.", "socket.", *(f"{role}." for role in PLAYER_ROLES)))]
    multiplayer = probe_meta.get("multiplayer", "").strip().lower() == "true"
    mp_port = int(probe_meta.get("mp_port", str(MP_DEFAULT_PORT)))
    if multiplayer and any(probe_meta.get(key, "").strip() for key in ("save_file", "save_from", "story_start")):
        raise ValueError("A multiplayer scenario has no save_file, save_from or story_start; the server holds the "
                         "character.")
    # mp_character = <file>: a prepared character the server finds in the client's account.
    mp_character: Path | None = None
    mp_character_rel = probe_meta.get("mp_character", "").strip()
    if mp_character_rel:
        if not multiplayer:
            raise ValueError("mp_character needs multiplayer = true")
        cand = Path(mp_character_rel)
        mp_character = cand if cand.is_absolute() else (scenario_path.parent / cand).resolve()
        if not mp_character.is_file():
            raise FileNotFoundError(f"mp_character not found: {mp_character}")
        mp_character_name(mp_character.read_text(encoding="latin1"))
    # mp_offline_character = <file>: a second character in an account of its own.
    mp_offline_character: Path | None = None
    mp_offline_rel = probe_meta.get("mp_offline_character", "").strip()
    if mp_offline_rel:
        if mp_character is None:
            raise ValueError("mp_offline_character needs mp_character")
        mp_offline_character = (scenario_path.parent / mp_offline_rel).resolve()
        if not mp_offline_character.is_file():
            raise FileNotFoundError(f"mp_offline_character not found: {mp_offline_character}")
        if mp_character_name(mp_offline_character.read_text(encoding="latin1")).lower() == \
                mp_character_name(mp_character.read_text(encoding="latin1")).lower():
            raise ValueError("mp_offline_character needs another name than mp_character")
    # mp_item_characters = <n>, <n>...: characters with that many items in the client's account.
    mp_item_counts = parse_item_counts(probe_meta.get("mp_item_characters", ""))
    if mp_item_counts and not multiplayer:
        raise ValueError("mp_item_characters needs multiplayer = true")
    # mp_admin = true: the client's account has admin rights on the runner's server.
    mp_admin = parse_mp_admin(probe_meta, multiplayer)
    account_files = resolve_account_files(scenario_path, parsed["account_files"])
    if (account_files or probe_meta.get("server_socket")) and not multiplayer:
        raise ValueError("account_file and server_socket need multiplayer = true")
    stage_files = resolve_stage_files(scenario_path, parsed["stage_files"])
    stage_files += resolve_exe_files(scenario_path, parsed["exe_files"])
    # --set data_files=off: the run with the game's own data (no data_file / data_append /
    # data_prepend / data_insert / data_replace / data_remove of the scenario), for a comparison
    # with the stock data.
    data_entries = parsed["data_files"]
    if probe_meta.get("data_files", "").strip().lower() == "off":
        data_entries = []
    data_files = resolve_data_files(scenario_path, data_entries)
    ini_lines: list[tuple[str, str]] = parsed["ini_lines"]
    # --set freelancer_ini=off: the run without the scenario's freelancer_ini lines.
    if probe_meta.get("freelancer_ini", "").strip().lower() == "off":
        ini_lines = []
    # --set freelancer_ini_drop=<key>,<key>: the run without the scenario's lines of those keys;
    # <key>:<text> drops only the lines of that key whose value starts with the text
    # (option:AMBIENT drops `option = AMBIENT, 60` and keeps the other option lines).
    drop = {k.strip().lower() for k in probe_meta.get("freelancer_ini_drop", "").split(",") if k.strip()}
    if drop:
        def ini_key(spec: str) -> str:
            return spec.partition("]")[2].partition("=")[0].strip().lstrip("-").rstrip("+").strip().lower()

        def ini_value(spec: str) -> str:
            return spec.partition("]")[2].partition("=")[2].strip().lower()

        def dropped(spec: str) -> bool:
            for entry in drop:
                key, _, prefix = entry.partition(":")
                if ini_key(spec) == key.strip() and ini_value(spec).startswith(prefix.strip()):
                    return True
            return False
        ini_lines = [(kind, spec) for kind, spec in ini_lines if not dropped(spec)]
    for _, spec in ini_lines:
        parse_ini_line(spec)
    exe_staged = resolve_exe_files(scenario_path, parsed["exe_files"])
    settings_dst = [(STAGING_DIR / "bin" / name).resolve() for name in settings_file_names(ini_lines)]
    # The runner's settings file isolates the run from other working copies: its own spew file
    # name and, in single player, the user folder in the staging folder (run_profile). A scenario
    # that brings its own settings file (exe_file) gets neither: the probe redirects its user folder,
    # and it runs under the machine lock, because its log is the FLSpew.txt of all runs.
    own_settings_file = any(dst in settings_dst for _, dst in exe_staged)
    base_lines = [] if own_settings_file else probe_settings(multiplayer)
    stage_files += resolve_settings_file(base_lines + parsed["settings_lines"], list(settings or []), ini_lines,
                                         exe_staged)
    profile = run_profile(base_lines + parsed["settings_lines"] + list(settings or []), multiplayer)
    if multiplayer or not profile["isolated"]:
        take_machine_lock(lock_what or f"run {scenario_path.name}")
    if not multiplayer and any(kind != "freelancer_ini" for kind, _ in ini_lines):
        raise ValueError("freelancer_ini_client and freelancer_ini_server need multiplayer = true; "
                         "a single-player run has one freelancer.ini (freelancer_ini)")
    # `spew.contains` / `spew.lacks`: lines of the game's FLSpew.txt; `exit_code`: the exit code
    # of a run that is to end with a fatal message.
    spew_checks = [(k, v) for k, v in checks if k in SPEW_KEYS]
    exit_checks = [v for k, v in checks if k == "exit_code"]
    autosave_checks = [(k, v) for k, v in checks if k in AUTOSAVE_KEYS]
    story_checks = [(k, v) for k, v in checks if k.startswith("story.")]
    save_checks = [(k, v) for k, v in checks if k in SAVE_KEYS]
    user_file_checks = [(k, v) for k, v in checks if k in USER_FILE_KEYS]
    if save_checks and not multiplayer:
        raise ValueError("save.contains and save.lacks need multiplayer = true (user_file.contains reads the "
                         "files of a single-player run)")
    if user_file_checks and (multiplayer or not profile["isolated"]):
        raise ValueError("user_file.contains and user_file.lacks need a single-player run with its user "
                         "folder in the staging folder")
    for key, value in user_file_checks:
        parse_user_file_check(key, value)
    trace_check_lines = [(k, v) for k, v in checks if k in trace_checks.TRACE_KEYS]
    for key, value in trace_check_lines:
        trace_checks.parse_trace_check(key, value)
    checks = [(k, v) for k, v in checks
              if k not in SPEW_KEYS + ("exit_code",) and not k.startswith("story.")
              and k not in SAVE_KEYS and k not in USER_FILE_KEYS and k not in AUTOSAVE_KEYS
              and k not in trace_checks.TRACE_KEYS]
    expected_exit = _parse_number(exit_checks[-1]) if exit_checks else 0

    if bin_dir is None:
        repo_bin = REPO_ROOT / "bin"
    else:
        repo_bin = (bin_dir if bin_dir.is_absolute() else (Path.cwd() / bin_dir)).resolve()
    stage_files += resolve_test_plugins(parsed["test_plugins"], force_build, uses_debug_runtime(repo_bin))
    stage_files += resolve_resource_dlls(scenario_path, parsed["resource_dlls"], repo_bin)

    if out_dir is None:
        if "out_dir" in probe_meta and probe_meta["out_dir"]:
            raw_out = Path(probe_meta["out_dir"])
            out_dir = raw_out if raw_out.is_absolute() else (REPO_ROOT / raw_out)
        else:
            out_dir = DEFAULT_OUT_ROOT / scenario_path.stem
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    probe_dll = build_probe(force=force_build)

    save_file_rel = probe_meta.get("save_file", "").strip()
    char_name: str | None = None
    save_src: Path | None = None
    staged_save_name = probe_meta.get("staged_save_name", "fl_probe_pilot.fl").strip()
    # save_from: that scenario runs first, and this run loads the AutoSave.fl that it has left.
    save_from = probe_meta.get("save_from", "").strip()
    first_run: dict[str, Any] | None = None
    if save_from:
        if save_file_rel or probe_meta.get("story_start", "").strip():
            raise ValueError("save_from brings its own save; it cannot be used together with save_file or story_start")
        first_run = _run_scenario((scenario_path.parent / save_from).resolve(), bin_dir=bin_dir,
                                  probe_overrides=probe_overrides, lock_what=lock_what)
        first_stem = Path(save_from).stem
        save_file_rel = str(DEFAULT_OUT_ROOT / first_stem / f"{first_stem}.AutoSave.fl")
    # story_start: the save STORY_START_SAVE, changed so that this mission starts with it.
    story_start = probe_meta.get("story_start", "").strip()
    if story_start:
        if save_file_rel:
            raise ValueError("story_start brings its own save; it cannot be used together with save_file")
        save_file_rel = str(STORY_START_SAVE)
    if save_file_rel:
        cand = Path(save_file_rel)
        save_src = cand if cand.is_absolute() else (scenario_path.parent / cand).resolve()
        if not save_src.is_file():
            raise FileNotFoundError(f"Scenario save_file not found: {save_src}")
        if not staged_save_name.lower().startswith("fl_probe_") or not staged_save_name.lower().endswith(".fl"):
            raise ValueError(
                f"staged_save_name must start with 'fl_probe_' and end with '.fl': {staged_save_name}"
            )
        char_name = probe_meta.get("char_name", "fl_probe_pilot").strip()

    intro_value = probe_meta.get("intro_movies", "").strip().lower()
    intro_movies: bool | str = "first" if intro_value == "first" else intro_value == "true"
    lockable = probe_meta.get("lockable_backbuffer", "true").strip().lower() != "false"
    # mute: the game's sessions in the Windows volume mixer are muted for the run.
    mute = probe_meta.get("mute", "").strip().lower() == "true"
    staging_bin = prepare_staging(probe_dll, char_name, repo_bin, intro_movies, lockable)
    # freelancer_ini lines: the staged freelancer.ini (the client's, in multiplayer also the
    # server's) and, with lines for one side only, the server's own file.
    server_ini: Path | None = None
    staged_server_ini = staging_bin / SERVER_FREELANCER_INI
    if staged_server_ini.exists():
        staged_server_ini.unlink()
    if ini_lines:
        base_ini = (staging_bin / "freelancer.ini").read_text(encoding="latin1")
        common = [spec for kind, spec in ini_lines if kind == "freelancer_ini"]
        client_only = [spec for kind, spec in ini_lines if kind == "freelancer_ini_client"]
        server_only = [spec for kind, spec in ini_lines if kind == "freelancer_ini_server"]
        (staging_bin / "freelancer.ini").write_text(apply_ini_lines(base_ini, common + client_only),
                                                    encoding="latin1")
        if client_only or server_only:
            server_ini = staged_server_ini
            server_ini.write_text(apply_ini_lines(base_ini, common + server_only), encoding="latin1")
        check_staged_hosts(staged_config_files(staging_bin))
    freelancer_exe = staging_bin / "freelancer.exe"
    if not freelancer_exe.is_file():
        raise FileNotFoundError(f"Staged freelancer.exe missing: {freelancer_exe}")

    log_dir = DEFAULT_OUT_ROOT / scenario_path.stem
    log_dir.mkdir(parents=True, exist_ok=True)
    file_stem = scenario_path.stem if not run_label else f"{scenario_path.stem}.{run_label}"
    log_path = log_dir / f"{file_stem}.log.jsonl"
    trace_path = log_dir / f"{file_stem}.trace.jsonl"
    autosave_out = log_dir / f"{file_stem}.AutoSave.fl"
    for stale in (log_path, trace_path, autosave_out):
        if stale.exists():
            stale.unlink()

    owner_fl_dir = get_user_freelancer_dir()
    user_fl_dir = profile["user_dir"] or owner_fl_dir
    if profile["fresh"]:
        # The runner's own user folder in the staging folder: emptied, with a copy of the owner's
        # PerfOptions.ini (display settings), as the multiplayer client's.
        shutil.rmtree(user_fl_dir, ignore_errors=True)
        user_fl_dir.mkdir(parents=True, exist_ok=True)
        if (owner_fl_dir / "PerfOptions.ini").is_file():
            shutil.copy2(owner_fl_dir / "PerfOptions.ini", user_fl_dir / "PerfOptions.ini")
    sp_dir = user_fl_dir / "Accts" / "SinglePlayer"
    perf_path = user_fl_dir / "PerfOptions.ini"
    autosave_path = sp_dir / "AutoSave.fl"

    # A multiplayer client and server use their own user folders and never touch the owner's.
    perf_backup: bytes | None = None
    autosave_backup: bytes | None = None
    if not multiplayer:
        perf_backup = perf_path.read_bytes() if perf_path.is_file() else None
        autosave_backup = autosave_path.read_bytes() if autosave_path.is_file() else None
    staged_save_path: Path | None = None

    window_size = parse_window_size(probe_meta.get("window_size"))

    max_seconds = float(probe_meta.get("max_seconds", "35"))
    if max_seconds > MAX_RUN_SECONDS:
        raise ValueError(f"max_seconds {max_seconds} exceeds the {MAX_RUN_SECONDS:.0f} s ceiling")
    hard_timeout = (
        timeout_override
        if timeout_override is not None
        else min(max(max_seconds + 15.0, 20.0), MAX_RUN_SECONDS + 15.0)
    )

    try:
        scenario_rel = scenario_path.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        scenario_rel = scenario_path.name

    env = os.environ.copy()
    env["FL_PROBE_SCENARIO"] = str(scenario_path)
    # With the steps of another scenario the probe reads a file that has them all.
    if any(key in probe_meta for key in STEPS_FROM_KEYS):
        joined_path = log_dir / f"{file_stem}.joined.ini"
        joined_path.write_text(joined_scenario(scenario_path), encoding="utf-8")
        env["FL_PROBE_SCENARIO"] = str(joined_path)
    env["FL_PROBE_SCENARIO_REL"] = scenario_rel
    env["FL_PROBE_LOG"] = str(log_path)
    env["FL_PROBE_TRACE"] = str(trace_path)
    env["FL_PROBE_SET"] = ";".join(f"{k}={v}" for k, v in overrides)
    env["FL_PROBE_OUT_DIR"] = str(out_dir)
    # -w: the framed window (the harness's default); without it the game opens in its [Display] mode.
    # original_client = <folder>: the original installation's freelancer.exe (a copy of it) joins the
    # decomp's server.
    use_original_client = bool(probe_meta.get("original_client", "").strip())
    if use_original_client:
        if not multiplayer or probe_meta.get("original_server", "").strip():
            raise ValueError("original_client needs multiplayer = true and the decomp's server")
        freelancer_exe = prepare_original_client(probe_dll, original_folder(probe_meta["original_client"].strip()))
        env["FL_PROBE_ORIGINAL_CLIENT"] = "1"
        # The probe in it writes the log, the pictures and the client's user folder.
        for folder in {log_dir, out_dir}:
            original_client.mark_low_integrity(folder)
    client_args = [str(freelancer_exe)] + (["-w"] if window_flag else [])
    server: MultiplayerServer | None = None
    idle: IdleConnections | None = None
    server_lines: server_socket.ServerSocket | None = None
    if probe_meta.get("server_socket"):
        server_lines = server_socket.ServerSocket(int(probe_meta["server_socket"]), parsed["socket_lines"],
                                                  log_dir / f"{file_stem}.socket.jsonl")
    elif parsed["socket_lines"]:
        raise ValueError("server_socket_line needs server_socket = <port>")
    if int(probe_meta.get("idle_connections", "0") or "0") > 0 and not multiplayer:
        raise ValueError("idle_connections needs a multiplayer scenario (the runner's server).")
    players: list[SecondPlayer] = []
    for role in PLAYER_ROLES:
        if parsed["player_steps"][role] and not multiplayer:
            raise ValueError(f"[{role}_step_N] needs a multiplayer scenario (the runner's server).")
        if player_checks[role] and not parsed["player_steps"][role]:
            raise ValueError(f"`{role}.` checks need [{role}_step_N] sections")
    if profile["redirect"] is not None:
        env["FL_PROBE_USER_DIR"] = str(profile["redirect"])
    if multiplayer:
        account_name, account_sig = mp_account()
        env["FL_PROBE_ROLE"] = "client"
        env["FL_PROBE_USER_DIR"] = str(MP_CLIENT_USER_DIR)
        env["FL_PROBE_MP_ACCOUNT"] = f"{account_name},{account_sig}"
        # The client connects to this machine's own address by default; mp_host names another
        # local address, 127.0.0.1 included.
        mp_host = probe_meta.get("mp_host", "own").strip()
        if mp_host.lower() == "own":
            mp_host = own_ipv4_for_clients()
        elif not is_local_name(mp_host, {text.lower() for text, _ in own_addresses()}):
            raise ValueError(f"mp_host must be loopback or one of this machine's addresses: {mp_host}")
        client_args.append(f"-s{mp_host}:{mp_port}")
        # original_server = <folder>: the original installation's FLServer.exe (a copy of it)
        # serves the decomp's client.
        server_bin = staging_bin
        original = probe_meta.get("original_server", "").strip()
        if original:
            if server_ini is not None:
                raise ValueError("freelancer_ini_client / freelancer_ini_server do not apply to original_server")
            server_bin = prepare_original_server(
                probe_dll, original_folder(original),
                probe_meta.get("original_server_libraries_off", "").split(","))
        server = MultiplayerServer(server_bin, scenario_path, log_dir / f"{file_stem}.server.log.jsonl",
                                   log_dir / f"{file_stem}.server.trace.jsonl", mp_port, max_seconds,
                                   overrides)
        server.freelancer_ini = server_ini
        server.shown = probe_meta.get("server_window", "").lower() == "shown"
        server.max_players = int(probe_meta.get("mp_max_players", "4"))
        if not 1 <= server.max_players <= 128:
            raise ValueError(f"mp_max_players must be 1..128: {server.max_players}")
        if int(probe_meta.get("idle_connections", "0") or "0") > 0:
            idle = IdleConnections(probe_meta, log_dir, file_stem, mp_port)
        players = [SecondPlayer(probe_meta, parsed["player_steps"][role], scenario_path.parent, log_dir,
                                file_stem, mp_port, server.log_path, log_path, role)
                   for role in PLAYER_ROLES if parsed["player_steps"][role]]
        # The client's steps can wait for events of the second player.
        for player in players:
            if player.role == "second":
                env["FL_PROBE_SECOND_LOG"] = str(player.log_path)
        # The client's overlay counts server events from the server's log.
        env["FL_PROBE_SERVER_LOG"] = str(server.log_path)
        for stale in (server.log_path, server.trace_path):
            if stale.exists():
                stale.unlink()
        refuse_other_servers(other_processes)
        if not port_is_free(mp_port):
            raise RuntimeError(f"Port {mp_port} on {LOOPBACK_HOST} is in use; nothing was started.")

    t0 = time.monotonic()
    returncode: int | None = None
    timed_out = False
    dialog_held: str | None = None
    windows_at_timeout: list[str] = []
    firewall_prompts: list[str] = []
    staged_extra: list[Path] = []
    disturber: InputDisturber | None = None
    disturbance: dict[str, Any] | None = None
    muter: probe_mute.GameMuter | None = None
    audio_sessions_muted: int | None = None
    client_seconds: float | None = None

    spew_path = Path(os.environ.get("LOCALAPPDATA", "")) / profile["user_folder"] / profile["spew_file"]
    spew_out = log_dir / f"{file_stem}.FLSpew.txt"
    if spew_out.exists():
        spew_out.unlink()
    spew_before = spew_path.stat().st_mtime_ns if spew_path.is_file() else None

    try:
        for src, dst in stage_files:
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
            staged_extra.append(dst)

        if data_files:
            build_data_overlay(STAGING_DIR / "DATA", REPO_ROOT / "DATA", data_files)

        if save_src is not None:
            sp_dir.mkdir(parents=True, exist_ok=True)
            staged_save_path = sp_dir / staged_save_name
            if story_start:
                save_text = mission_script.start_save(save_src.read_text(encoding="latin1"), story_start)
                staged_save_path.write_text(save_text, encoding="latin1", newline="")
                # At a save point the player has this save as the automatic one.
                if "," in story_start:
                    autosave_path.write_text(save_text, encoding="latin1", newline="")
            else:
                shutil.copy2(save_src, staged_save_path)

        if window_size is not None and server is None:
            write_window_size(perf_path, perf_backup, window_size)

        if server is not None:
            prepare_mp_user_dirs()
            if use_original_client:
                original_client.mark_low_integrity(MP_CLIENT_USER_DIR)
            if window_size is not None:
                client_perf = mp_user_data_dir(MP_CLIENT_USER_DIR) / "PerfOptions.ini"
                write_window_size(client_perf,
                                  client_perf.read_bytes() if client_perf.is_file() else None,
                                  window_size)
            if mp_character is not None:
                stage_mp_character(mp_character)
            if mp_item_counts:
                stage_mp_item_characters(mp_item_counts)
            if mp_offline_character is not None:
                stage_mp_character(mp_offline_character, account=MP_OFFLINE_ACCOUNT)
            if mp_admin:
                stage_mp_admin()
            if account_files:
                stage_mp_account_files(account_files)
            for player in players:
                player.stage()
            server.start()
            note_child(server.proc.pid)
            server.wait_ready()
            if idle is not None:
                idle.start(probe_dll)
                note_child(idle.proc.pid)
            if server_lines is not None:
                server_lines.start()
            for player in players:
                player.start(staging_bin)
                note_child(player.proc.pid)

        client_t0 = time.monotonic()
        proc = start_client(client_args, freelancer_exe.parent, env, use_original_client)
        note_child(proc.pid)
        if mute:
            muter = probe_mute.GameMuter(proc.pid)
            muter.start()
        disturber = InputDisturber(proc.pid) if disturb else None
        if disturber is not None:
            disturber.start()
        # The wait polls the processes' dialog windows: one that stays open ends the run at once
        # instead of at the hard timeout.
        watch = DialogWatch()
        deadline = client_t0 + hard_timeout
        while True:
            try:
                returncode = proc.wait(timeout=DIALOG_POLL_SECONDS)
                client_seconds = time.monotonic() - client_t0
                break
            except subprocess.TimeoutExpired:
                pass
            pids = [proc.pid]
            if server is not None and server.proc is not None and server.proc.poll() is None:
                pids.append(server.proc.pid)
            dialog_held = watch.held(pids)
            if dialog_held is None and time.monotonic() < deadline:
                continue
            timed_out = dialog_held is None
            try:
                windows_at_timeout = describe_process_windows(proc.pid)
            except OSError:
                windows_at_timeout = []
            proc.kill()
            proc.wait(timeout=5)
            break
    finally:
        if disturber is not None:
            disturbance = disturber.stop()
        if muter is not None:
            audio_sessions_muted = muter.stop()
        # Before the staged files go and PerfOptions.ini gets its old text back.
        user_file_results = check_user_files(user_fl_dir, user_file_checks)
        # FLServer may hold a staged file (a plugin DLL) until it has stopped.
        if server is None:
            remove_staged_files(staged_extra)
        if server_ini is not None and server_ini.exists():
            shutil.copy2(server_ini, log_dir / f"{file_stem}.server_freelancer.ini")
            server_ini.unlink()
        if data_files:
            ensure_data_junction(STAGING_DIR / "DATA", REPO_ROOT / "DATA")
        # The game rewrites FLSpew.txt at every start; a file changed since the start of the run
        # is this run's.
        if spew_path.is_file() and spew_path.stat().st_mtime_ns != spew_before:
            shutil.copy2(spew_path, spew_out)
        if autosave_checks and autosave_path.is_file():
            shutil.copy2(autosave_path, autosave_out)

        if staged_save_path is not None and staged_save_path.exists():
            staged_save_path.unlink()

        if idle is not None:
            idle.finish()
        if server_lines is not None:
            server_lines.finish()
        if server is not None and any(player.until_shutdown for player in players):
            server.stop()
        for player in players:
            player.finish()
        if server is not None:
            firewall_prompts = security_alert_windows()
            server.stop()
            remove_staged_files(staged_extra)
            remove_mp_user_dirs(log_dir)
        elif perf_backup is not None:
            perf_path.parent.mkdir(parents=True, exist_ok=True)
            perf_path.write_bytes(perf_backup)
        elif perf_path.exists():
            perf_path.unlink()

        if autosave_backup is not None:
            autosave_path.parent.mkdir(parents=True, exist_ok=True)
            autosave_path.write_bytes(autosave_backup)

    elapsed = time.monotonic() - t0

    if dialog_held is not None:
        raise RuntimeError(
            f"A dialog stayed open for {DIALOG_HOLD_SECONDS:.0f} s; the run was ended: {dialog_held}."
            f"{message_box_report(log_path)} Log: {log_path}"
        )
    if timed_out:
        windows_text = (
            " Windows of the game at the timeout: " + "; ".join(windows_at_timeout)
            if windows_at_timeout
            else ""
        )
        raise RuntimeError(
            f"freelancer.exe exceeded hard timeout ({hard_timeout:.1f}s) and was killed."
            f"{windows_text}{message_box_report(log_path)} Log: {log_path}"
        )
    if returncode == NET_GUARD_FAILED_EXIT_CODE:
        cause = ("The network guard could not be installed, or a call of the original client does not lead into the "
                 "probe (events original_client, original_module)" if use_original_client
                 else "The network guard could not be installed")
        raise RuntimeError(f"{cause}; the probe ended the game. Log: {log_path}")
    if (returncode == 1 and expected_exit != 1 and client_seconds is not None
            and client_seconds < OTHER_INSTANCE_SECONDS):
        others = other_game_clients(proc.pid)
        if others:
            raise OtherGameInstance(others)
    if returncode != expected_exit:
        raise RuntimeError(
            f"freelancer.exe exited with non-zero code {returncode}."
            f"{message_box_report(log_path)} Log: {log_path}"
        )
    if not log_path.is_file():
        raise RuntimeError(f"Probe log was not written: {log_path}")

    events = read_probe_events(log_path)
    net_allow, checks = split_net_allow(checks)
    guard = net_guard_result(events, net_allow)
    if not guard["installed"]:
        raise RuntimeError(f"The network guard is not installed (no net_guard event with ok). Log: {log_path}")
    server_summary: dict[str, Any] | None = None
    if server is not None:
        server_summary = summarize_mp_server(server, server_checks, net_allow)
    idle_summary: dict[str, Any] | None = None
    if idle is not None and server is not None:
        idle_summary = idle.summarize(server, idle_checks, net_allow)
    socket_summary: dict[str, Any] | None = None
    if server_lines is not None:
        socket_results = check_expectations(server_lines.events, socket_checks)
        socket_summary = {"log": str(server_lines.log_path), "expect": socket_results,
                          "passed": all(r["ok"] for r in socket_results)}
        for result in socket_results:
            if not result["ok"]:
                print(f"  socket.{result['key']}: expected {result['expected']!r}, observed {result['observed']!r}")
    player_summaries = [player.summarize(player_checks[player.role], net_allow) for player in players]
    render_device = next((ev for ev in events if ev.get("event") == "render_device"), None)

    # Picture steps that could not run because the session has no D3D9 display adapter: a
    # screenshot step with `optional = true` is skipped, any other such step fails the run.
    picture_events = {"screenshot", "frame_dissect", "video_start"}
    unavailable = [
        ev for ev in events
        if ev.get("event") in picture_events and ev.get("error") == "no_display_adapter"
    ]
    optional_steps = {
        st.get("_section", "")[len("step_"):]
        for st in steps
        if st.get("action", "").lower() == "screenshot" and st.get("optional", "").lower() == "true"
    }
    skipped_pictures = [ev for ev in unavailable if str(ev.get("step")) in optional_steps]
    blocking = [ev for ev in unavailable if str(ev.get("step")) not in optional_steps]
    if blocking:
        names = ", ".join(f"{ev['event']} step {ev.get('step')}" for ev in blocking)
        raise RuntimeError(
            f"{names} cannot run: {blocking[0].get('detail')}. Run the scenario in a session with "
            f"a display (an interactive or connected remote session), or mark screenshot steps "
            f"that only document the run with optional = true. Log: {log_path}"
        )
    skipped_steps = {ev.get("step") for ev in skipped_pictures}

    event_types = {ev.get("event") for ev in events}
    if "watchdog_timeout" in event_types:
        raise RuntimeError(f"Probe hit internal watchdog timeout. Log: {log_path}")
    # A run with an expected exit code (a fatal message, or the game's own exit) ends before
    # the quit step.
    required_events = ("dll_attach", "vtable_hooked", "create_buffers", "first_3d_scene_frame", "quit_requested")
    if exit_checks:
        required_events = ("dll_attach", "vtable_hooked", "create_buffers")
    for required in required_events:
        if required not in event_types:
            raise RuntimeError(f"Missing expected probe event '{required}' in {log_path}")

    expected_shots = [st for st in steps if st.get("action", "").lower() == "screenshot"]
    logged_shots = [ev for ev in events if ev.get("event") == "screenshot"]
    # A scenario stopped at a failed step (on_failure = quit) skips the screenshots after it.
    stopped_early = "scenario_stopped" in event_types
    if (len(logged_shots) > len(expected_shots)
            or (len(logged_shots) < len(expected_shots) and not stopped_early)):
        raise RuntimeError(
            f"Expected {len(expected_shots)} screenshot events, got {len(logged_shots)} in {log_path}"
        )

    for shot in logged_shots:
        if shot.get("step") in skipped_steps:
            continue
        if not shot.get("ok"):
            raise RuntimeError(f"Screenshot failed in probe log: {shot}")
        if int(shot.get("non_black_pixels", 0)) <= 0:
            raise RuntimeError(f"Screenshot is completely black: {shot}")
        verify_png_file(Path(shot["path"]))

    expected_videos = [st for st in steps if st.get("action", "").lower() == "video_start"]
    logged_video_starts = [ev for ev in events if ev.get("event") == "video_start"]
    logged_video_stops = [ev for ev in events if ev.get("event") == "video_stop"]
    if len(logged_video_starts) != len(expected_videos):
        raise RuntimeError(
            f"Expected {len(expected_videos)} video_start events, got {len(logged_video_starts)} in {log_path}"
        )
    if len(logged_video_stops) < len(expected_videos):
        raise RuntimeError(
            f"Expected at least {len(expected_videos)} video_stop events, got {len(logged_video_stops)} in {log_path}"
        )
    for vst in logged_video_starts:
        if not vst.get("ok"):
            raise RuntimeError(f"video_start failed in probe log: {vst}")
    for vsp in logged_video_stops:
        if not vsp.get("ok"):
            raise RuntimeError(f"video_stop failed in probe log: {vsp}")
        if int(vsp.get("frames_written", 0)) <= 0:
            raise RuntimeError(f"Video has zero frames written: {vsp}")
        if vsp.get("format") == "frames":
            # A clip as PNG frames: the folder holds as many frames as the probe wrote.
            frames = list(Path(vsp["path"]).glob("frame_*.png"))
            if len(frames) != int(vsp.get("frames_written", 0)):
                raise RuntimeError(f"Expected {vsp.get('frames_written')} frames in {vsp['path']}, found {len(frames)}")
        else:
            verify_mp4_file(Path(vsp["path"]))

    expected_dissects = [st for st in steps if st.get("action", "").lower() == "frame_dissect"]
    logged_dissects = [ev for ev in events if ev.get("event") == "frame_dissect"]
    if len(logged_dissects) != len(expected_dissects):
        raise RuntimeError(
            f"Expected {len(expected_dissects)} frame_dissect events, got {len(logged_dissects)} in {log_path}"
        )
    dissect_summaries: list[dict[str, Any]] = []
    for st, ev in zip(expected_dissects, logged_dissects):
        if not ev.get("ok"):
            raise RuntimeError(f"frame_dissect failed in probe log: {ev}")
        raw_p = st.get("path", "").strip()
        bundle_dir = out_dir if raw_p in ("", ".") else (Path(raw_p) if Path(raw_p).is_absolute() else (out_dir / raw_p))
        dissect_summaries.append(verify_frame_dissect_bundle(bundle_dir))
        if st.get("expect_drawn", "").strip():
            verify_drawn_pixels(bundle_dir, st["expect_drawn"])

    if staged_save_path is not None and staged_save_path.exists():
        raise RuntimeError(f"Staged save cleanup failed; still exists: {staged_save_path}")
    leftover = [str(p) for p in staged_extra if p.exists()]
    if leftover:
        raise RuntimeError(f"Staged file cleanup failed; still exist: {leftover}")

    wait_timeouts = [ev for ev in events
                     if ev.get("event") in ("wait_event_timeout", "wait_control_timeout", "wait_state_timeout")]
    # light_count = true: the most lights on at one draw over the run, as the event light_summary.
    light_lines = [ev for ev in events if ev.get("event") == "light_count"]
    max_enabled_lights = max((int(ev.get("max_on", 0)) for ev in light_lines), default=None)
    if max_enabled_lights is not None:
        events.append({"event": "light_summary", "max_enabled_lights": max_enabled_lights,
                       "lines": len(light_lines)})
    expect_results = check_expectations(events, checks)
    if first_run is not None:
        expect_results.append({"key": "save_from", "expected": save_from,
                               "observed": "passed" if first_run["passed"] else "failed", "ok": first_run["passed"]})
    expect_results += check_spew(spew_out, spew_checks)
    expect_results += trace_checks.check_trace(trace_path, trace_check_lines)
    for key, pattern in autosave_checks:
        line = f"trigger = {mission_script.nickname_id(pattern)}" if key == "autosave.trigger" else pattern
        found = check_spew(autosave_out, [(AUTOSAVE_KEYS[key], line)])[0]
        expect_results.append(dict(found, key=key, expected=pattern))
    clock = next((ev for ev in events if ev.get("event") == "virtual_clock"), None)
    if story_checks:
        script_name = mission_script.checked_mission(events, story_checks)
        script_file = mission_script.find_script(REPO_ROOT / "DATA", script_name)
        script_text = bini_to_text(script_file.read_bytes()) if script_file is not None else ""
        script = mission_script.parse_mission(script_text, script_name)
        mission_script.add_corrections(script, mission_script.corrections_source(REPO_ROOT))
        mission_script.name_added_triggers(script, events)
        fps = float((clock or {}).get("fps") or 60.0)
        expect_results += mission_script.check_story(events, story_checks, script, fps, first_run is not None)
    expect_results += user_file_results
    if save_checks:
        expect_results += check_saved_character(
            log_dir / "server_user", probe_meta.get("char_name", "fl_probe_pilot").strip(), save_checks)
    if exit_checks:
        expect_results.append({"key": "exit_code", "expected": exit_checks[-1], "observed": returncode,
                               "ok": returncode == expected_exit})
    controls_missing = [ev for ev in events if ev.get("event") == "control_not_found"]
    stopped = next((ev for ev in events if ev.get("event") == "scenario_stopped"), None)
    prompts_open = [ev for ev in events if ev.get("event") == "prompt_open"]
    faults, heap_errors = fault_events(events)
    passed = (not wait_timeouts and not controls_missing and stopped is None and not prompts_open
              and not faults and not heap_errors
              and all(r["ok"] for r in expect_results)
              and guard["ok"] and (server_summary is None or server_summary["passed"])
              and (idle_summary is None or idle_summary["passed"])
              and (socket_summary is None or socket_summary["passed"])
              and all(player["passed"] for player in player_summaries))
    traced = [ev for ev in events if ev.get("event") in GAME_EVENTS_IN_SUMMARY]

    try:
        bin_display = repo_bin.relative_to(REPO_ROOT).as_posix()
    except ValueError:
        bin_display = str(repo_bin)

    srand_calls = [ev for ev in events if ev.get("event") == "srand"]
    trace_summary: dict[str, Any] | None = None
    if trace_path.is_file():
        trace_events = read_probe_events(trace_path)
        kinds: dict[str, int] = {}
        for ev in trace_events:
            kinds[ev.get("event", "?")] = kinds.get(ev.get("event", "?"), 0) + 1
        trace_summary = {"path": str(trace_path), "lines": len(trace_events), "events": kinds}

    return {
        "scenario": scenario_rel,
        "overrides": [f"{k}={v}" for k, v in overrides],
        "freelancer_ini": [f"{kind} = {spec}" for kind, spec in ini_lines],
        "log": str(log_path),
        "spew": str(spew_out) if spew_out.is_file() else None,
        "trace": trace_summary,
        "virtual_clock": (
            {k: clock.get(k) for k in ("enabled", "fps", "paced", "seed_fixed", "seed")}
            if clock else None
        ),
        "srand": [{k: ev.get(k) for k in ("frame", "module", "requested", "applied")}
                  for ev in srand_calls],
        "bin": bin_display,
        "content_dll_sha256": file_digest(repo_bin / "Content.dll"),
        "elapsed_s": round(elapsed, 3),
        "client_s": round(client_seconds, 3) if client_seconds is not None else None,
        "quit_to_exit_ms": next((ev.get("quit_to_exit_ms") for ev in events if ev.get("event") == "dll_detach"), None),
        "quit_forced": next((ev for ev in events if ev.get("event") == "quit_forced"), None),
        "frame_rate": next((ev for ev in events if ev.get("event") == "frame_rate"), None),
        "input_isolation": next((ev for ev in events if ev.get("event") == "input_isolation"), None),
        "disturbance": disturbance,
        "audio_sessions_muted": audio_sessions_muted,
        "animations": {name: sum(1 for ev in events if ev.get("event") == name)
                       for name in ("animation_started", "animation_skip", "animation_ended")},
        "other_game_processes": other_processes,
        "exit_code": returncode,
        "render_device": render_device.get("mode") if render_device else None,
        "skipped_screenshots": [
            {"step": ev.get("step"), "path": ev.get("path"), "reason": ev.get("detail")}
            for ev in skipped_pictures
        ],
        "message_boxes": [ev for ev in events if ev.get("event") == "message_box"],
        "foreground_frames": foreground_frames(events),
        "screenshots": [ev for ev in logged_shots if ev.get("step") not in skipped_steps],
        "videos": logged_video_stops,
        "frame_dissects": dissect_summaries,
        "events_count": len(events),
        "game_events": traced,
        "wait_event_timeouts": wait_timeouts,
        "controls_not_found": controls_missing,
        "scenario_stopped": stopped,
        "prompts_open": [{k: ev.get(k) for k in ("when", "step", "name", "text")} for ev in prompts_open],
        "faults": faults,
        "heap_errors": heap_errors,
        "expect_set": expect_set or "",
        "expect": expect_results,
        "net_blocked": guard["blocked"],
        "net_blocked_destinations": guard["destinations"],
        "net_blocked_unexpected": guard["unexpected"],
        "server": server_summary,
        "server_bin": str(server.staging_bin) if server is not None else None,
        "idle_connections": idle_summary,
        "server_socket": socket_summary,
        "players": player_summaries,
        "max_enabled_lights": max_enabled_lights,
        "server_net_blocked_unexpected": server_summary["net_blocked_unexpected"] if server_summary else [],
        "firewall_prompts": firewall_prompts,
        "passed": passed,
    }


def _first_difference_path(a: Any, b: Any, path: str = "") -> str | None:
    """The path of the first value that differs between two parsed JSON values."""
    if isinstance(a, dict) and isinstance(b, dict):
        for key in list(a.keys()) + [k for k in b.keys() if k not in a]:
            if key not in a or key not in b:
                return f"{path}.{key}"
            sub = _first_difference_path(a[key], b[key], f"{path}.{key}")
            if sub is not None:
                return sub
        return None
    if isinstance(a, list) and isinstance(b, list):
        # Objects with an "id" (state samples) are matched by id, so a missing ship is named.
        if all(isinstance(x, dict) and "id" in x for x in a + b):
            ids_a = [x["id"] for x in a]
            ids_b = [x["id"] for x in b]
            if ids_a != ids_b:
                only_a = [i for i in ids_a if i not in ids_b]
                only_b = [i for i in ids_b if i not in ids_a]
                return f"{path}[ids: only in A {only_a}, only in B {only_b}]"
            for x, y in zip(a, b):
                sub = _first_difference_path(x, y, f"{path}[id {x['id']}]")
                if sub is not None:
                    return sub
            return None
        for i, (x, y) in enumerate(zip(a, b)):
            sub = _first_difference_path(x, y, f"{path}[{i}]")
            if sub is not None:
                return sub
        return None if len(a) == len(b) else f"{path}[length {len(a)} vs {len(b)}]"
    return None if a == b else (path or "$")


def _numbers_close(a: Any, b: Any, tol: float) -> bool:
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return abs(a - b) <= tol
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(_numbers_close(x, y, tol) for x, y in zip(a, b))
    return a == b


def _state_objects_close(a: dict[str, Any], b: dict[str, Any], tol: dict[str, float]) -> str | None:
    objs_a = {o["id"]: o for o in a.get("objs", [])}
    objs_b = {o["id"]: o for o in b.get("objs", [])}
    if set(objs_a) != set(objs_b):
        return (f"objs[ids: only in A {sorted(set(objs_a) - set(objs_b))}, "
                f"only in B {sorted(set(objs_b) - set(objs_a))}]")
    field_tol = {"pos": tol["pos"], "vel": tol["vel"], "rot": tol["rot"], "hull": tol["hull"],
                 "shield": tol["hull"]}
    for oid in sorted(objs_a):
        for field, value in objs_a[oid].items():
            other = objs_b[oid].get(field)
            if field == "rot" and value is not None and other is not None:
                if _rotation_angle(value, other) > tol["rot"]:
                    return f"objs[id {oid}].rot"
                continue
            if not _numbers_close(value, other, field_tol.get(field, 0.0)):
                return f"objs[id {oid}].{field}"
    return None


def _euler_matrix(rot: list[float]) -> list[list[float]]:
    """Rz(roll) * Ry(yaw) * Rx(pitch) for a trace `rot` of [pitch, yaw, roll] in degrees."""
    px, py, pz = (math.radians(v) for v in rot)
    cx, sx = math.cos(px), math.sin(px)
    cy, sy = math.cos(py), math.sin(py)
    cz, sz = math.cos(pz), math.sin(pz)
    return [
        [cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx],
        [sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx],
        [-sy, cy * sx, cy * cx],
    ]


def _rotation_angle(rot_a: list[float], rot_b: list[float]) -> float:
    """Angle in degrees between two orientations; equal rotations with other Euler angles give 0."""
    ma = _euler_matrix(rot_a)
    mb = _euler_matrix(rot_b)
    trace = sum(ma[k][i] * mb[k][i] for i in range(3) for k in range(3))
    return math.degrees(math.acos(max(-1.0, min(1.0, (trace - 1.0) / 2.0))))


DEFAULT_TOLERANCE = {"frames": 0.0, "pos": 0.0, "vel": 0.0, "rot": 0.0, "hull": 0.0}


def parse_tolerance(text: str | None) -> dict[str, float] | None:
    """`frames=30,pos=50,vel=5,rot=5,hull=1` -> tolerance dict; None for exact comparison."""
    if not text:
        return None
    tol = dict(DEFAULT_TOLERANCE)
    for part in text.split(","):
        if not part.strip():
            continue
        key, _, value = part.partition("=")
        key = key.strip().lower()
        if key not in tol:
            raise ValueError(f"Unknown tolerance {key!r}; known: {sorted(tol)}")
        tol[key] = float(value)
    return tol


def compare_traces(
    path_a: Path,
    path_b: Path,
    tolerance: dict[str, float] | None = None,
    ignore_events: set[str] | None = None,
) -> dict[str, Any]:
    """Compare two gameplay traces.

    Exact (no tolerance): every line must be equal, frame numbers included. With a tolerance,
    each event kind is compared as its own sequence (so interleaving may differ): the fields
    must be equal except `f`, `t` and `frame`, whose frame numbers may differ by `frames`; the
    `state` samples are paired in order and their objects compared within `pos` (metres per
    axis), `vel`, `rot` (degrees) and `hull` (hull and shield points)."""
    ignore_events = set(ignore_events or ())
    lines_a = [ev for ev in read_probe_events(path_a) if ev.get("event") not in ignore_events]
    lines_b = [ev for ev in read_probe_events(path_b) if ev.get("event") not in ignore_events]
    result: dict[str, Any] = {
        "a": str(path_a),
        "b": str(path_b),
        "lines_a": len(lines_a),
        "lines_b": len(lines_b),
        "mode": "exact" if tolerance is None else "tolerance",
        "tolerance": tolerance,
    }

    def differ(index_a: int | None, index_b: int | None, detail: str) -> dict[str, Any]:
        ev_a = lines_a[index_a] if index_a is not None and index_a < len(lines_a) else None
        ev_b = lines_b[index_b] if index_b is not None and index_b < len(lines_b) else None
        result.update({
            "same": False,
            "detail": detail,
            "line_a": None if index_a is None else index_a + 1,
            "line_b": None if index_b is None else index_b + 1,
            "a_event": ev_a,
            "b_event": ev_b,
        })
        return result

    if tolerance is None:
        for i, (ev_a, ev_b) in enumerate(zip(lines_a, lines_b)):
            if ev_a != ev_b:
                return differ(i, i, f"first different field: {_first_difference_path(ev_a, ev_b)}")
        if len(lines_a) != len(lines_b):
            n = min(len(lines_a), len(lines_b))
            return differ(n, n, f"one trace ends at line {n}")
        result["same"] = True
        return result

    # Tolerance mode: per event kind, in order.
    def by_kind(lines: list[dict[str, Any]]) -> dict[str, list[int]]:
        kinds: dict[str, list[int]] = {}
        for idx, ev in enumerate(lines):
            kinds.setdefault(ev.get("event", "?"), []).append(idx)
        return kinds

    kinds_a = by_kind(lines_a)
    kinds_b = by_kind(lines_b)
    first: tuple[int, int | None, int | None, str] | None = None
    for kind in sorted(set(kinds_a) | set(kinds_b)):
        seq_a = kinds_a.get(kind, [])
        seq_b = kinds_b.get(kind, [])
        problem: tuple[int | None, int | None, str] | None = None
        for ia, ib in zip(seq_a, seq_b):
            ev_a, ev_b = lines_a[ia], lines_b[ib]
            if abs(ev_a.get("f", 0) - ev_b.get("f", 0)) > tolerance["frames"]:
                problem = (ia, ib, f"{kind}: frame {ev_a.get('f')} vs {ev_b.get('f')}")
                break
            rest_a = {k: v for k, v in ev_a.items() if k not in ("f", "t", "frame", "objs", "rand")}
            rest_b = {k: v for k, v in ev_b.items() if k not in ("f", "t", "frame", "objs", "rand")}
            if rest_a != rest_b:
                problem = (ia, ib, f"{kind}: field {_first_difference_path(rest_a, rest_b)}")
                break
            if kind == "state":
                bad = _state_objects_close(ev_a, ev_b, tolerance)
                if bad:
                    problem = (ia, ib, f"state: {bad} beyond tolerance")
                    break
        if problem is None and len(seq_a) != len(seq_b):
            n = min(len(seq_a), len(seq_b))
            problem = (seq_a[n] if n < len(seq_a) else None, seq_b[n] if n < len(seq_b) else None,
                       f"{kind}: {len(seq_a)} events in A, {len(seq_b)} in B")
        if problem is not None:
            order = min(x for x in (problem[0], problem[1]) if x is not None)
            if first is None or order < first[0]:
                first = (order, problem[0], problem[1], problem[2])
    if first is not None:
        return differ(first[1], first[2], first[3])
    result["same"] = True
    return result


def format_comparison(cmp: dict[str, Any]) -> str:
    if cmp.get("same"):
        return f"same ({cmp['mode']}, {cmp['lines_a']} trace lines)"
    out = [
        f"differ ({cmp['mode']}): {cmp['detail']}",
        f"  A line {cmp.get('line_a')}: {json.dumps(cmp.get('a_event'))}",
        f"  B line {cmp.get('line_b')}: {json.dumps(cmp.get('b_event'))}",
        f"  A: {cmp['a']}",
        f"  B: {cmp['b']}",
    ]
    return "\n".join(out)


# The player's server trace events a multiplayer comparison takes, values only.
MP_PLAYER_EVENTS = ("player", "money", "cargo")
# Message ids whose number and content follow real time (server ticks, client frames on a
# real-time server) and differ from run to run; compared by presence only.
MP_VARYING_PACKETS: tuple[int, ...] = ()


def packet_kinds(paths: list[Path]) -> dict[str, list[tuple[Any, Any]]]:
    """The `packet` lines of traces per kind `<side> 0x<id>`: (size, hash) in order."""
    kinds: dict[str, list[tuple[Any, Any]]] = {}
    for path in paths:
        if not path.is_file():
            continue
        for ev in read_probe_events(path):
            if ev.get("event") == "packet":
                kind = f"{ev.get('side')} 0x{int(ev.get('id', 0)):04x}"
                kinds.setdefault(kind, []).append((ev.get("size"), ev.get("hash")))
    return kinds


def compare_mp_runs(run_a: dict[str, Any], run_b: dict[str, Any],
                    tolerance: dict[str, float] | None, ignore_events: set[str],
                    varying: set[int]) -> dict[str, Any]:
    """Two multiplayer runs: the game's trace without packets (as compare_traces does), the
    player's `player`, `money` and `cargo` events of the server trace in order (values only: the
    server runs on real time), and the packets of both sides per kind as the sequence of size
    and payload hash; kinds in `varying` only have to occur in both runs."""
    client = compare_traces(Path(run_a["trace"]["path"]), Path(run_b["trace"]["path"]),
                            tolerance, set(ignore_events) | {"packet"})
    server_paths = []
    for run in (run_a, run_b):
        server_trace = (run.get("server") or {}).get("trace") or {}
        server_paths.append(Path(server_trace["path"]) if server_trace.get("path") else None)

    def player_events(path: Path | None) -> list[dict[str, Any]]:
        if path is None or not path.is_file():
            return []
        return [{k: v for k, v in ev.items() if k not in ("f", "t")}
                for ev in read_probe_events(path) if ev.get("event") in MP_PLAYER_EVENTS]

    player_a, player_b = player_events(server_paths[0]), player_events(server_paths[1])
    player_detail = None
    for index, (ev_a, ev_b) in enumerate(zip(player_a, player_b)):
        if ev_a != ev_b:
            player_detail = f"event {index + 1}: {json.dumps(ev_a)} / {json.dumps(ev_b)}"
            break
    if player_detail is None and len(player_a) != len(player_b):
        player_detail = f"{len(player_a)} / {len(player_b)} events"

    def side_paths(run: dict[str, Any], server_path: Path | None) -> list[Path]:
        return [Path(run["trace"]["path"])] + ([server_path] if server_path else [])

    kinds_a = packet_kinds(side_paths(run_a, server_paths[0]))
    kinds_b = packet_kinds(side_paths(run_b, server_paths[1]))
    packet_diffs = []
    for kind in sorted(set(kinds_a) | set(kinds_b)):
        seq_a, seq_b = kinds_a.get(kind, []), kinds_b.get(kind, [])
        if int(kind.split()[1], 16) in varying:
            if bool(seq_a) != bool(seq_b):
                packet_diffs.append(f"{kind}: {len(seq_a)} / {len(seq_b)} messages")
            continue
        if seq_a == seq_b:
            continue
        if len(seq_a) != len(seq_b):
            packet_diffs.append(f"{kind}: {len(seq_a)} / {len(seq_b)} messages")
        else:
            first = next(i for i, (x, y) in enumerate(zip(seq_a, seq_b)) if x != y)
            packet_diffs.append(f"{kind}: message {first + 1} of {len(seq_a)} differs")
    return {
        "same": client["same"] and player_detail is None and not packet_diffs,
        "client": client,
        "player_events": len(player_a),
        "player_detail": player_detail,
        "packet_kinds": len(set(kinds_a) | set(kinds_b)),
        "packets": (sum(len(v) for v in kinds_a.values()), sum(len(v) for v in kinds_b.values())),
        "packet_diffs": packet_diffs,
        "varying": sorted(varying),
    }


def format_mp_comparison(cmp: dict[str, Any]) -> str:
    lines = [f"{'same' if cmp['same'] else 'differ'} (multiplayer)",
             "  game trace without packets: " + format_comparison(cmp["client"]).replace("\n", "\n  "),
             f"  server player events: " + ("same" if cmp["player_detail"] is None else
                                            f"differ, {cmp['player_detail']}")
             + f" ({cmp['player_events']} events)",
             f"  packets: {cmp['packets'][0]} / {cmp['packets'][1]} in {cmp['packet_kinds']} kinds, "
             + (f"{len(cmp['packet_diffs'])} kinds differ" if cmp["packet_diffs"] else "same")
             + (f" (by presence only: {', '.join(f'0x{i:04x}' for i in cmp['varying'])})"
                if cmp["varying"] else "")]
    lines += [f"    {d}" for d in cmp["packet_diffs"]]
    return "\n".join(lines)


def compare_runs(run_a: dict[str, Any], run_b: dict[str, Any], tolerance: dict[str, float] | None,
                 ignore_events: set[str], varying: set[int]) -> tuple[bool, str]:
    """`compare_traces` for single-player runs, `compare_mp_runs` for multiplayer ones: whether
    they are the same, and the text to print. Single-player traces with `local_packet` lines
    (local_packet_trace) also get the packet comparison of local_packets.py."""
    if run_a.get("server") and run_b.get("server"):
        cmp = compare_mp_runs(run_a, run_b, tolerance, ignore_events, varying)
        return cmp["same"], format_mp_comparison(cmp)
    path_a, path_b = Path(run_a["trace"]["path"]), Path(run_b["trace"]["path"])
    cmp = compare_traces(path_a, path_b, tolerance, ignore_events)
    text = format_comparison(cmp)
    packets = None
    if local_packets.LOCAL_PACKET_EVENT not in ignore_events:
        packets = local_packets.compare_local_packet_files(path_a, path_b, frames=tolerance is None)
    if packets is None:
        return cmp["same"], text
    return (cmp["same"] and packets["same"],
            text + "\n" + local_packets.format_local_packet_comparison(packets))


def parse_packet_ids(values: list[str] | None) -> set[int]:
    """`--packet-vary` values (hex or decimal ids, comma lists allowed); default MP_VARYING_PACKETS."""
    if not values:
        return set(MP_VARYING_PACKETS)
    ids = set()
    for value in values:
        for part in value.split(","):
            if part.strip():
                ids.add(int(part.strip(), 0))
    return ids


def run_for_trace(scenario: Path, bin_dir: Path | None, label: str, expect_set: str | None,
                  force_build: bool = False, overrides: list[str] | None = None) -> dict[str, Any]:
    summary = run_scenario(
        scenario_path=scenario,
        force_build=force_build,
        bin_dir=bin_dir,
        expect_set=expect_set,
        run_label=label,
        probe_overrides=overrides,
    )
    if not summary.get("trace"):
        raise RuntimeError(f"Run {label} wrote no trace: the scenario needs [probe] trace = true")
    return summary


SCENARIO_DIR = PACKAGE_DIR / "scenarios"
# A docked ship with two guns, the start of `story_start`.
STORY_START_SAVE = SCENARIO_DIR / "rmzone" / "li01_docked_save.fl"


def select_regression_scenarios(names: list[str]) -> list[Path]:
    """`scenarios/regress_*.ini`, sorted; with names only those whose stem matches a name (the
    stem, the stem without `regress_`, or a glob pattern on either). The crash offset scenarios
    (`scenarios/crash_*.ini`) run only when a name selects them."""
    regression = sorted(SCENARIO_DIR.glob("regress_*.ini"))
    if not names:
        return regression
    available = regression + sorted(SCENARIO_DIR.glob("crash_*.ini"))

    def matches(path: Path, name: str) -> bool:
        stem = path.stem.lower()
        pattern = name.lower().removesuffix(".ini")
        return (fnmatch.fnmatchcase(stem, pattern) or
                fnmatch.fnmatchcase(stem[len("regress_"):], pattern))

    unknown = [n for n in names if not any(matches(p, n) for p in available)]
    if unknown:
        raise ValueError(
            f"No regression scenario matches {unknown}; known: {[p.stem for p in available]}")
    return [p for p in available if any(matches(p, n) for n in names)]


def describe_stop(event: dict[str, Any]) -> str:
    """One line for a `scenario_stopped` event: the step, its action, the reason, the control."""
    selector = ", ".join(f"{key} {event[key]}" for key in ("control", "control_parent", "wait_for")
                         if event.get(key))
    return (f"scenario stopped at step {event.get('step')} ({event.get('action')}): "
            f"{event.get('reason')}" + (f" ({selector})" if selector else ""))


def describe_failed_checks(summary: dict[str, Any]) -> str:
    """The reasons a run did not pass, from its summary."""
    reasons = [f"{c['key']} = {c['observed']!r} (expected {c['expected']})"
               for c in summary["expect"] if not c["ok"]]
    if summary.get("scenario_stopped"):
        reasons.append(describe_stop(summary["scenario_stopped"]))
    for prompt in summary.get("prompts_open") or []:
        reasons.append(f"prompt open at the end ({prompt.get('name')}): {prompt.get('text')!r}")
    for key in ("wait_event_timeouts", "controls_not_found", "faults", "heap_errors"):
        if summary.get(key):
            reasons.append(f"{key} {len(summary[key])}")
    for key in ("net_blocked_unexpected", "server_net_blocked_unexpected"):
        if summary.get(key):
            reasons.append(f"{key}: {'; '.join(summary[key])}")
    idle = summary.get("idle_connections")
    if idle and not idle["passed"]:
        reasons += [f"idle {c['key']} = {c['observed']!r} (expected {c['expected']})"
                    for c in idle["expect"] if not c["ok"]]
        if idle["exit_code"] != 0 or idle["killed"]:
            reasons.append(f"idle_connect exit code {idle['exit_code']}{' (killed)' if idle['killed'] else ''}")
    for player in summary.get("players", []):
        if player["passed"]:
            continue
        reasons += [f"{player['role']} {c['key']} = {c['observed']!r} (expected {c['expected']})"
                    for c in player["expect"] if not c["ok"]]
        if player["exit_code"] != 0 or player["killed"] or not player["summary"]:
            reasons.append(describe_second_player(player))
        if player["net_blocked_unexpected"]:
            reasons.append(f"{player['role']} player net_blocked_unexpected: "
                           f"{'; '.join(player['net_blocked_unexpected'])}")
    server = summary.get("server")
    if server and not server["passed"]:
        reasons += [f"server {c['key']} = {c['observed']!r} (expected {c['expected']})"
                    for c in server["expect"] if not c["ok"]]
        for key in ("faults", "heap_errors"):
            if server.get(key):
                reasons.append(f"server {key} {len(server[key])}")
        if server["exit_code"] != 0 or server["killed"]:
            reasons.append(f"server exit code {server['exit_code']}{' (killed)' if server['killed'] else ''}")
        if server["missing_events"]:
            reasons.append(f"server events missing: {', '.join(server['missing_events'])}")
    return ", ".join(reasons) or "not passed"


def run_suite(bins: list[Path | None], names: list[str], expect_set: str | None,
              tolerance: dict[str, float] | None, ignore_events: set[str],
              overrides: list[str], force_build: bool = False, exact: bool = False) -> int:
    """Runs every selected regression scenario on one folder or on two (A, then B); one line per
    scenario, then the verdict. A scenario passes when every run passes its checks (it runs to
    the end, its [expect] events occur, no fault, no failed heap check, no unexpected
    net_blocked). With `exact` and two folders the traces must also be the same (as `compare`)."""
    scenarios = select_regression_scenarios(names)
    two = len(bins) == 2
    exact = exact and two
    counts = {"same": 0, "differ": 0, "passed": 0, "failed": 0}
    started = time.monotonic()
    for scenario in scenarios:
        label = scenario.stem
        runs: list[dict[str, Any]] = []
        error = None
        for run_label, bin_dir in zip(("A", "B") if two else ("suite",), bins):
            try:
                runs.append(run_for_trace(scenario, bin_dir, run_label, expect_set, force_build,
                                          overrides))
            except (RuntimeError, OSError, ValueError) as exc:
                error = f"run {run_label}: {str(exc).splitlines()[0]}"
                break
            force_build = False
        times = ", ".join(f"{r['elapsed_s']:.1f} s" for r in runs)
        if runs:
            times += f", net_blocked {sum(r['net_blocked'] for r in runs)}"
            in_front = [lbl for lbl, r in zip(("A", "B") if two else ("1",), runs)
                        if r.get("foreground_frames")]
            if in_front:
                times += f", window in the foreground in run {', '.join(in_front)}"
        if error is not None:
            counts["failed"] += 1
            print(f"{label}: failed ({error})", flush=True)
            continue
        failed_checks = [
            f"run {lbl}: {describe_failed_checks(r)}"
            for lbl, r in zip(("A", "B") if two else ("1",), runs) if not r["passed"]
        ]
        if failed_checks:
            counts["failed"] += 1
            print(f"{label}: failed ({'; '.join(failed_checks)}; {times})", flush=True)
            continue
        if not exact:
            counts["passed"] += 1
            print(f"{label}: passed ({runs[0]['trace']['lines']} trace lines, {times})", flush=True)
            continue
        cmp = compare_traces(Path(runs[0]["trace"]["path"]), Path(runs[1]["trace"]["path"]),
                             tolerance, ignore_events)
        if cmp["same"]:
            counts["same"] += 1
            print(f"{label}: same ({cmp['mode']}, {cmp['lines_a']} trace lines, {times})",
                  flush=True)
        else:
            counts["differ"] += 1
            print(f"{label}: " + format_comparison(cmp).replace("\n", "\n  ") + f"\n  ({times})",
                  flush=True)
    total = time.monotonic() - started
    if exact:
        ok = counts["same"] == len(scenarios)
        print(f"suite: {'same' if ok else 'not same'}: {counts['same']} same, {counts['differ']} "
              f"differ, {counts['failed']} failed of {len(scenarios)} ({total:.0f} s)")
    else:
        ok = counts["passed"] == len(scenarios)
        print(f"suite: {'passed' if ok else 'failed'}: {counts['passed']} passed, "
              f"{counts['failed']} failed of {len(scenarios)} ({total:.0f} s)")
    return 0 if ok else 1


# Test tiers: `[probe] tier = <name>, ...` names the passes a scenario belongs to. An area pass
# (and `smoke`) runs the quick pass and the scenarios of its area; the full pass runs every
# scenario with a tier except one whose tiers are all in FULL_EXCLUDED (`smoke` picks scenarios of
# the areas, so a scenario only in `smoke` repeats checks the full pass has elsewhere) and one with
# `in_full = false`, which only the passes of its own tiers run; `engine`
# runs alone or in `full`; `story` (the original missions), `story_paths` (their failures, refused offers,
# reminders and saves), `menus_mp` (the menus that need a server), `flhook` (needs the build of
# plugins/flhook), `compat`, `release` (slow scenarios of `missions` and `mp`), `guide` and `measure`
# run only on their own.
PASS_AREAS = ("crash", "missions", "settings", "menus", "mp")
PASS_OWN = ("engine", "story", "story_paths", "menus_mp", "flhook", "compat", "release", "guide", "measure")
FULL_EXCLUDED = ("smoke", "story", "story_paths", "menus_mp", "flhook", "compat", "release", "guide",
                 "measure")
PASS_NAMES = ("quick", "smoke") + PASS_AREAS + ("full",) + PASS_OWN
# The expectation set a pass applies where a scenario has it: the checks of the current build
# (a scenario's `pass_expect` names another).
PASS_EXPECT_SET = "after"


def scenario_tiers(path: Path) -> list[str]:
    """The `tier` names of a scenario's [probe] section (comma-separated, lower case)."""
    try:
        meta = parse_scenario(path)["probe"]
    except ValueError:
        return []
    return [name.strip().lower() for name in meta.get("tier", "").split(",") if name.strip()]


def left_out_of_full(path: Path) -> bool:
    """True with `in_full = false` in the scenario's [probe] section."""
    try:
        meta = parse_scenario(path)["probe"]
    except ValueError:
        return False
    return meta.get("in_full", "").strip().lower() == "false"


def select_pass_scenarios(names: list[str]) -> list[Path]:
    """The scenarios of the passes `names`, the quick ones first, then `smoke`, then by area in the
    order of PASS_AREAS (fast areas first), then `full` and the own passes, each sorted by name."""
    unknown = [n for n in names if n not in PASS_NAMES]
    if unknown:
        raise ValueError(f"Unknown pass {unknown}; passes: {', '.join(PASS_NAMES)}")
    tiers = {path: scenario_tiers(path) for path in sorted(SCENARIO_DIR.glob("*.ini"))}
    not_in_full = {path for path in tiers if left_out_of_full(path)}
    wanted: list[str] = []
    for name in names:
        if name in PASS_OWN:
            wanted.append(name)
        elif name == "full":
            wanted += ["quick", *PASS_AREAS, "full", "engine"]
        else:
            wanted += ["quick", name]
    order = ["quick", "smoke", *PASS_AREAS, "full", *PASS_OWN]
    selected: list[Path] = []
    for tier in order:
        if tier not in wanted:
            continue
        for path, path_tiers in tiers.items():
            if path in selected:
                continue
            if "full" in names and tier not in names and path in not_in_full:
                continue
            if tier == "full":
                hit = path not in not_in_full and any(t not in FULL_EXCLUDED for t in path_tiers)
            else:
                hit = tier in path_tiers
            if hit:
                selected.append(path)
    return selected


def run_pass(names: list[str], bin_dir: Path | None, expect_set: str, overrides: list[str],
             force_build: bool = False, before_scenario: Callable[[Path], None] | None = None) -> int:
    """Runs the scenarios of the passes one after the other; one line per scenario with its
    result and wall time, then the verdict with the total. Writes `.out/pass_<names>.json`.
    `before_scenario` is called with each scenario before its run."""
    global LAST_LOCK_WAIT_S
    scenarios = select_pass_scenarios(names)
    if not scenarios:
        print(f"pass {' '.join(names)}: no scenario has the tier")
        return 1
    results: list[dict[str, Any]] = []
    started = time.monotonic()
    lock_waited = 0.0
    for scenario in scenarios:
        parsed = parse_scenario(scenario)
        expect_sets = parsed["expect_sets"]
        # `pass_expect = <set>`: the set the passes apply to this scenario (a check whose current
        # build is not the `after` case, such as a switch that is off by default).
        own_set = parsed["probe"].get("pass_expect", "").strip().lower()
        wanted_set = own_set or expect_set
        applied = wanted_set if wanted_set and wanted_set in expect_sets else None
        t0 = time.monotonic()
        entry: dict[str, Any] = {"scenario": scenario.stem, "expect": applied}
        LAST_LOCK_WAIT_S = 0.0
        stop = None
        if before_scenario is not None:
            before_scenario(scenario)
        try:
            summary = run_scenario(scenario, force_build=force_build, bin_dir=bin_dir,
                                   expect_set=applied, probe_overrides=overrides)
            entry["passed"] = bool(summary["passed"])
            entry["reason"] = None if summary["passed"] else describe_failed_checks(summary)
            entry["net_blocked"] = summary["net_blocked"]
        except (RuntimeError, OSError, ValueError) as exc:
            entry["passed"] = False
            entry["reason"] = str(exc).splitlines()[0]
        except probe_lock.ProbeLockTimeout as exc:
            entry["passed"] = False
            entry["reason"] = str(exc)
            stop = exc
        force_build = False
        # The time waited for the locks belongs to another run, not to this scenario.
        entry["wall_s"] = round(time.monotonic() - t0 - LAST_LOCK_WAIT_S, 1)
        if LAST_LOCK_WAIT_S >= 0.5:
            entry["lock_wait_s"] = round(LAST_LOCK_WAIT_S, 1)
        lock_waited += LAST_LOCK_WAIT_S
        results.append(entry)
        if stop is not None:
            print(f"{scenario.stem}: not run ({stop})", flush=True)
            break
        tag = f" [expect.{applied}]" if applied else ""
        if entry["passed"]:
            print(f"{scenario.stem}{tag}: passed ({entry['wall_s']:.1f} s)", flush=True)
        else:
            print(f"{scenario.stem}{tag}: failed ({entry['reason']}; {entry['wall_s']:.1f} s)", flush=True)
    total = time.monotonic() - started - lock_waited
    passed = sum(1 for r in results if r["passed"])
    ok = passed == len(results) == len(scenarios)
    label = "+".join(names)
    not_run = len(scenarios) - len(results)
    waited = f", {lock_waited:.0f} s waited for the locks not counted" if lock_waited >= 1 else ""
    print(f"pass {label}: {'passed' if ok else 'failed'}: {passed} passed, {len(results) - passed} "
          f"failed{f', {not_run} not run' if not_run else ''} of {len(scenarios)} ({total:.0f} s{waited})")
    DEFAULT_OUT_ROOT.mkdir(parents=True, exist_ok=True)
    (DEFAULT_OUT_ROOT / f"pass_{label}.json").write_text(json.dumps(
        {"pass": names, "bin": str(bin_dir or REPO_ROOT / "bin"), "total_s": round(total, 1),
         "lock_wait_s": round(lock_waited, 1), "passed": ok, "scenarios": results}, indent=2),
        encoding="utf-8")
    return 0 if ok else 1


def main(argv: list[str] | None = None) -> int:
    global LOCK_WAIT_SECONDS
    parser = argparse.ArgumentParser(
        prog="python -m tools.harnesses.fl_probe",
        description="Build and run automated Freelancer in-game probe scenarios.",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_build = sub.add_parser("build", help="Compile fl_probe.dll (32-bit x86).")
    p_build.add_argument("--force", action="store_true", help="Rebuild even if up to date.")

    p_run = sub.add_parser("run", help="Stage and execute a scenario .ini against freelancer.exe -w.")
    p_run.add_argument("scenario", type=Path, help="Path to scenario .ini file.")
    p_run.add_argument("--out-dir", type=Path, default=None, help="Output directory for logs and screenshots.")
    p_run.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_run.add_argument("--timeout", type=float, default=None, help="Hard process timeout in seconds.")
    p_run.add_argument(
        "--bin",
        type=Path,
        default=None,
        help="Folder the game binaries are staged from (default: <repo>/bin).",
    )
    p_run.add_argument(
        "--expect",
        default=None,
        help="Name of an [expect.<name>] section checked in addition to [expect].",
    )
    p_run.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")
    p_run.add_argument("--disturb", action="store_true",
                       help="Aim posted and sent mouse and keyboard messages at the game window during the "
                            "run (input isolation test).")
    p_run.add_argument("--label", default=None, help="Run label in the log file names.")
    p_run.add_argument("--setting", action="append", default=[], metavar="'[SECTION] KEY = VALUE'",
                       help="A decomp_extended.ini line for this run, written beside the staged EXE (replaces "
                            "a scenario decomp_extended line of the same key; repeatable).")
    p_run.add_argument("--no-w", dest="window_flag", action="store_false",
                       help="Start freelancer.exe without -w: the game opens in its [Display] mode "
                            "(default: with -w, the framed window).")

    tolerance_help = (
        "Compare within tolerances instead of exactly, e.g. frames=30,pos=50,vel=5,rot=5,hull=1."
    )
    p_cmp = sub.add_parser(
        "compare",
        help="Run a scenario on two binary folders and compare the gameplay traces.",
    )
    p_cmp.add_argument("scenario", type=Path, help="Path to scenario .ini file (with trace = true).")
    p_cmp.add_argument("--bin", type=Path, action="append", default=[],
                       help="The two binary folders, A and B.")
    p_cmp.add_argument("--expect", default=None, help="[expect.<name>] set applied to both runs.")
    p_cmp.add_argument("--tolerance", default=None, help=tolerance_help)
    p_cmp.add_argument("--ignore-event", action="append", default=[],
                       help="Trace event kind left out of the comparison (repeatable).")
    p_cmp.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_cmp.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")

    p_rep = sub.add_parser(
        "repeat",
        help="Run a scenario several times on one binary folder and compare each trace with the first.",
    )
    p_rep.add_argument("scenario", type=Path, help="Path to scenario .ini file (with trace = true).")
    p_rep.add_argument("--bin", type=Path, default=None, help="Binary folder (default: <repo>/bin).")
    p_rep.add_argument("--runs", type=int, default=3, help="Number of runs (default 3).")
    p_rep.add_argument("--expect", default=None, help="[expect.<name>] set applied to every run.")
    p_rep.add_argument("--tolerance", default=None, help=tolerance_help)
    p_rep.add_argument("--ignore-event", action="append", default=[],
                       help="Trace event kind left out of the comparison (repeatable).")
    p_rep.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                       help="[probe] setting that replaces the scenario's, e.g. virtual_clock=0 (repeatable).")
    for p in (p_cmp, p_rep):
        p.add_argument("--packet-vary", action="append", default=[], metavar="ID",
                       help="Multiplayer: message id (e.g. 0x0101) compared by presence only "
                            "(repeatable; default: the ids that follow real time).")

    p_suite = sub.add_parser(
        "suite",
        help="Run every scenarios/regress_*.ini on one or two binary folders; a scenario passes "
             "when every run passes its checks.",
    )
    p_suite.add_argument("--bin", type=Path, action="append", default=[],
                         help="Binary folder; once or twice (A, then B). Default: <repo>/bin once.")
    p_suite.add_argument("--exact", action="store_true",
                         help="With two folders: the traces of A and B must also be the same.")
    p_suite.add_argument("--pace", choices=("none", "realtime"), default=None,
                         help="virtual_clock_pace for every run (the scenarios use none); realtime "
                              "for checks of critical changes.")
    p_suite.add_argument("--only", action="append", default=[], metavar="NAME",
                         help="Scenario to run (stem, stem without regress_, or a glob); repeatable.")
    p_suite.add_argument("--expect", default=None, help="[expect.<name>] set applied to every run.")
    p_suite.add_argument("--tolerance", default=None, help=tolerance_help)
    p_suite.add_argument("--ignore-event", action="append", default=[],
                         help="Trace event kind left out of the comparison (repeatable).")
    p_suite.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_suite.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                         help="[probe] setting that replaces the scenarios', e.g. virtual_clock_pace=none (repeatable).")

    p_pass = sub.add_parser(
        "pass",
        help="Run the scenarios of a test tier: quick, smoke, an area (crash, missions, settings, menus, mp; "
             "each with the quick pass), full (the areas and engine), engine, compat, guide or measure.",
    )
    p_pass.add_argument("tier", nargs="+", choices=PASS_NAMES, help="Pass name; several are joined.")
    p_pass.add_argument("--bin", type=Path, default=None, help="Binary folder (default: <repo>/bin).")
    p_pass.add_argument("--expect", default=PASS_EXPECT_SET,
                        help=f"[expect.<name>] set applied where a scenario has it (default {PASS_EXPECT_SET}).")
    p_pass.add_argument("--list", action="store_true", help="List the scenarios of the pass and stop.")
    p_pass.add_argument("--force-build", action="store_true", help="Force rebuild of fl_probe.dll.")
    p_pass.add_argument("--set", action="append", default=[], metavar="KEY=VALUE",
                        help="[probe] setting that replaces the scenarios' (repeatable).")

    p_guard = sub.add_parser(
        "net-guard-test",
        help="Prove the network guard without the game: net_guard_test.exe with fl_probe.dll.",
    )
    p_guard.add_argument("--force-build", action="store_true", help="Rebuild the probe and the test.")

    p_ct = sub.add_parser("compare-traces", help="Compare two existing trace files.")
    p_ct.add_argument("trace_a", type=Path)
    p_ct.add_argument("trace_b", type=Path)
    p_ct.add_argument("--tolerance", default=None, help=tolerance_help)
    p_ct.add_argument("--ignore-event", action="append", default=[],
                      help="Trace event kind left out of the comparison (repeatable).")

    p_clp = sub.add_parser(
        "compare-local-packets",
        help="Compare the local_packet lines (local_packet_trace) of two traces or baselines.")
    p_clp.add_argument("trace_a", type=Path)
    p_clp.add_argument("trace_b", type=Path)
    p_clp.add_argument("--no-frames", dest="frames", action="store_false",
                       help="Leave the frame numbers out of the comparison.")
    p_clp.add_argument("--values-only", action="store_true",
                       help="Compare the member values in order, without the class and member names.")
    p_slp = sub.add_parser(
        "save-local-packets",
        help="Write the local_packet lines of a trace to a file (a baseline).")
    p_slp.add_argument("trace", type=Path)
    p_slp.add_argument("out", type=Path)

    for p in (p_build, p_run, p_cmp, p_rep, p_suite, p_pass, p_guard):
        p.add_argument("--lock-wait", type=float, default=None, metavar="MINUTES",
                       help=f"How long to wait for another probe run to end (default "
                            f"{LOCK_WAIT_SECONDS / 60:g} min; also FL_PROBE_LOCK_WAIT).")

    args = parser.parse_args(argv)
    if getattr(args, "lock_wait", None) is not None:
        if args.lock_wait < 0:
            parser.error("--lock-wait takes minutes >= 0")
        LOCK_WAIT_SECONDS = args.lock_wait * 60.0
    try:
        return _main(args, parser)
    except probe_lock.ProbeLockTimeout as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2


def _main(args: argparse.Namespace, parser: argparse.ArgumentParser) -> int:

    if args.command == "compare-traces":
        cmp = compare_traces(args.trace_a, args.trace_b, parse_tolerance(args.tolerance),
                             set(args.ignore_event))
        print(format_comparison(cmp))
        packets = None
        if local_packets.LOCAL_PACKET_EVENT not in args.ignore_event:
            packets = local_packets.compare_local_packet_files(args.trace_a, args.trace_b,
                                                               frames=args.tolerance is None)
        if packets is not None:
            print(local_packets.format_local_packet_comparison(packets))
        return 0 if cmp["same"] and (packets is None or packets["same"]) else 1

    if args.command == "compare-local-packets":
        packets = local_packets.compare_local_packet_files(args.trace_a, args.trace_b, args.frames,
                                                           args.values_only)
        if packets is None:
            print("local packets: neither file has local_packet lines")
            return 1
        print(local_packets.format_local_packet_comparison(packets))
        return 0 if packets["same"] else 1

    if args.command == "save-local-packets":
        count = local_packets.save_local_packets(args.trace, args.out)
        print(f"{count} local packets written to {args.out}")
        return 0 if count else 1

    if args.command == "net-guard-test":
        with probe_locks("net-guard-test", machine=False):
            return run_net_guard_test(args.force_build)

    if args.command == "pass":
        names = list(dict.fromkeys(args.tier))
        if args.list:
            for path in select_pass_scenarios(names):
                print(f"{path.stem}: {', '.join(scenario_tiers(path))}")
            return 0
        return run_pass(names, args.bin, args.expect, args.set, args.force_build)

    if args.command == "suite":
        if len(args.bin) > 2:
            parser.error("suite takes --bin once or twice")
        bins: list[Path | None] = list(args.bin) or [None]
        try:
            select_regression_scenarios(args.only)
        except ValueError as exc:
            parser.error(str(exc))
        overrides = list(args.set) + ([f"virtual_clock_pace={args.pace}"] if args.pace else [])
        return run_suite(bins, args.only, args.expect, parse_tolerance(args.tolerance),
                         set(args.ignore_event), overrides, args.force_build, args.exact)

    if args.command == "compare":
        if len(args.bin) != 2:
            parser.error("compare needs --bin twice (A and B)")
        tolerance = parse_tolerance(args.tolerance)
        runs = []
        for label, bin_dir in (("A", args.bin[0]), ("B", args.bin[1])):
            summary = run_for_trace(args.scenario, bin_dir, label, args.expect, args.force_build,
                                    args.set)
            runs.append(summary)
            print(f"run {label}: bin {summary['bin']} (Content.dll {summary['content_dll_sha256']}), "
                  f"{summary['elapsed_s']:.1f} s, passed {summary['passed']}, "
                  f"trace {summary['trace']['lines']} lines")
        same, text = compare_runs(runs[0], runs[1], tolerance, set(args.ignore_event),
                                  parse_packet_ids(args.packet_vary))
        print(text)
        return 0 if same and all(r["passed"] for r in runs) else 1

    if args.command == "repeat":
        tolerance = parse_tolerance(args.tolerance)
        runs = []
        all_same = True
        for index in range(1, max(args.runs, 1) + 1):
            summary = run_for_trace(args.scenario, args.bin, f"run{index}", args.expect,
                                    overrides=args.set)
            runs.append(summary)
            line = (f"run {index}: {summary['elapsed_s']:.1f} s, passed {summary['passed']}, "
                    f"trace {summary['trace']['lines']} lines")
            if index > 1:
                same, text = compare_runs(runs[0], summary, tolerance, set(args.ignore_event),
                                          parse_packet_ids(args.packet_vary))
                all_same = all_same and same
                line += "\n  vs run 1: " + text.replace("\n", "\n  ")
            print(line, flush=True)
        return 0 if all_same and all(r["passed"] for r in runs) else 1

    if args.command == "build":
        with probe_locks("build", machine=False):
            dll = build_probe(force=args.force)
        print(f"Built {dll}")
        return 0

    if args.command == "run":
        summary = run_scenario(
            scenario_path=args.scenario,
            out_dir=args.out_dir,
            force_build=args.force_build,
            timeout_override=args.timeout,
            bin_dir=args.bin,
            expect_set=args.expect,
            probe_overrides=args.set,
            disturb=args.disturb,
            run_label=args.label,
            settings=args.setting,
            window_flag=args.window_flag,
        )
        print(json.dumps(summary, indent=2))
        if summary.get("quit_forced"):
            forced = summary["quit_forced"]
            print(f"the game did not exit after the quit; the probe ended it after {forced.get('after_ms')} ms "
                  f"({forced.get('reason')})")
        if summary.get("scenario_stopped"):
            print(describe_stop(summary["scenario_stopped"]))
        for prompt in summary.get("prompts_open") or []:
            print(f"prompt open at the end ({prompt.get('name')}): {prompt.get('text')!r}")
        print_net_blocked(summary)
        if summary.get("idle_connections"):
            print_idle_connections(summary["idle_connections"])
        for player in summary.get("players", []):
            print(describe_second_player(player))
        for first, last in summary.get("foreground_frames", []):
            print(f"game window in the foreground from frame {first} to "
                  f"{'the end' if last is None else f'frame {last}'}")
        for title in summary.get("firewall_prompts", []):
            print(f"firewall prompt open after the run: {title!r} (left as it is)")
        return 0 if summary["passed"] else 1

    return 1


if __name__ == "__main__":
    sys.exit(main())
