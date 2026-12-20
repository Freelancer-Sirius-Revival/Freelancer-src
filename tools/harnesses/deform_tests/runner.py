"""Build and run the Deformable2 tests (deform_test.exe):

  ik   one character instance; IK aims over a synthetic joint chain, driven the way EngBase's
       mixer drives them (SolveChain, SolveSingleJoint); joint quaternions and poses
       per step.
  dfm  every .dfm under DATA: Create, then per LOD a forced and an incremental draw through fake
       vertex and index buffers; the loaded tables, the skinned vertex stream, the index stream,
       the face group submits, GetMeshStats and GetBoundSphere.

The program loads dacom.dll, x86math.dll, ReadFile.dll and Deformable2.dll from a staged copy
(.out/bins/<label>/), never from bin/ directly. --bin names the folder of the first three
(default bin/), --dll-dir the folder of Deformable2.dll (default: the --bin folder). The log of
each mode is split into groups (one per IK case, one per .dfm file) and each group hashed; the
reference hashes in reference/ belong to one staged build. The test calls IDeformable as the decomp declares it; the original's
Deformable2.dll has more methods and no longer fits."""

from __future__ import annotations

import argparse
import difflib
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path


PACKAGE_DIR = Path(__file__).resolve().parent
REPO_ROOT = PACKAGE_DIR.parent.parent.parent
BUILD_DIR = PACKAGE_DIR / "build"
OUT_DIR = PACKAGE_DIR / ".out"
BINS_DIR = OUT_DIR / "bins"
REFERENCE_DIR = PACKAGE_DIR / "reference"
DATA_DIR = REPO_ROOT / "DATA"
MODES = ("ik", "dfm")
# The binaries the program loads, and their symbol files when present.
SUPPORT_FILES = ("dacom.dll", "x86math.dll", "ReadFile.dll", "dacom.pdb", "x86math.pdb", "ReadFile.pdb")
MODULE_FILES = ("Deformable2.dll", "Deformable2.pdb")
# A run that takes longer than this is killed and counted as a hang.
RUN_TIMEOUT_S = 600


def reference_path(mode: str) -> Path:
    return REFERENCE_DIR / f"{mode}_hashes.txt"


# ------------------------------------------------------------------------------------------
# Build
# ------------------------------------------------------------------------------------------

def find_vcvars32() -> Path:
    """vcvars32.bat of the newest Visual Studio with the C++ tools (as fl_probe finds it)."""
    roots = [os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")]
    for root in roots:
        if not root:
            continue
        vswhere = Path(root) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
        if not vswhere.is_file():
            continue
        result = subprocess.run(
            [str(vswhere), "-latest", "-products", "*", "-requires",
             "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
            capture_output=True, text=True, check=False)
        for line in result.stdout.splitlines():
            candidate = Path(line.strip()) / "VC" / "Auxiliary" / "Build" / "vcvars32.bat"
            if candidate.is_file():
                return candidate
    raise RuntimeError("vcvars32.bat not found (Visual Studio with the C++ x86 tools is needed)")


def build(force: bool = False) -> Path:
    """Compiles deform_test.exe when a source is newer than the exe.

    /arch:IA32 keeps the test's own float handling on x87, like the game's modules; the program
    sets the client's x87 state (24-bit precision) before the module runs."""
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    sources = [PACKAGE_DIR / "deform_abi.h", PACKAGE_DIR / "deform_common.h", PACKAGE_DIR / "deform_test.cpp"]
    exe = BUILD_DIR / "deform_test.exe"
    newest = max(p.stat().st_mtime for p in sources)
    if force or not exe.is_file() or exe.stat().st_mtime < newest:
        script = BUILD_DIR / "_build.cmd"
        script.write_text(
            "@echo off\r\n"
            f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
            "cl /nologo /std:c++17 /arch:IA32 /fp:precise /MT /O2 /W4 /EHa /Zi "
            "/D_CRT_SECURE_NO_WARNINGS /DWIN32 "
            f'/Fo"{BUILD_DIR / "deform_test.obj"}" /Fd"{BUILD_DIR / "deform_test.vc.pdb"}" '
            f'"{PACKAGE_DIR / "deform_test.cpp"}" /Fe"{exe}" /link /DEBUG || exit /b 1\r\n',
            encoding="ascii")
        result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR),
                                capture_output=True, text=True, check=False, timeout=600)
        if result.returncode != 0:
            raise RuntimeError(f"build failed:\n{result.stdout}\n{result.stderr}")
    check_abi()
    return exe


def check_abi() -> None:
    """Compiles abi_check.cpp, which compares the test's layouts with the headers in src.
    A failure is only reported: the test itself does not include the src headers."""
    source = PACKAGE_DIR / "abi_check.cpp"
    marker = BUILD_DIR / "abi_check.ok"
    inputs = [source, PACKAGE_DIR / "deform_abi.h",
              REPO_ROOT / "src/include/Deformable2/IDeformable.h",
              REPO_ROOT / "src/include/EngBase/EngBase.h",
              REPO_ROOT / "src/include/Render/IRenderPipeline.h",
              REPO_ROOT / "src/include/Render/IMaterial.h",
              REPO_ROOT / "src/Engine/Deformable2/Deformable2Internal.h"]
    if marker.is_file() and marker.stat().st_mtime >= max(p.stat().st_mtime for p in inputs):
        return
    script = BUILD_DIR / "_abi_check.cmd"
    script.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /std:c++17 /arch:IA32 /c /W3 /EHsc /D_CRT_SECURE_NO_WARNINGS /DWIN32 "
        f'/I"{REPO_ROOT / "src/include"}" /I"{REPO_ROOT / "src/Engine/Deformable2"}" '
        f'/Fo"{BUILD_DIR / "abi_check.obj"}" "{source}"\r\n',
        encoding="ascii")
    result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR),
                            capture_output=True, text=True, check=False, timeout=300)
    if result.returncode == 0:
        marker.write_text("ok\n", encoding="ascii")
    else:
        print("warning: abi_check.cpp does not compile against src; the test's layouts "
              "may be out of date:\n" + result.stdout[-3000:], file=sys.stderr)


# ------------------------------------------------------------------------------------------
# Staged binaries
# ------------------------------------------------------------------------------------------

def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def git_commit() -> str:
    result = subprocess.run(["git", "log", "-1", "--format=%h"], cwd=str(REPO_ROOT),
                            capture_output=True, text=True, check=False)
    return result.stdout.strip() or "unknown"


def stage(support: Path, module: Path, label: str | None = None) -> str:
    """Copies dacom.dll, x86math.dll and ReadFile.dll from support and Deformable2.dll from
    module into .out/bins/<label>/, with their hashes in stage.json. The default label is
    d2-<first 8 hex of Deformable2.dll's hash>-<first 6 hex of the other DLLs' hashes>."""
    support = support.resolve()
    module = module.resolve()
    if not (module / "Deformable2.dll").is_file():
        raise FileNotFoundError(f"{module / 'Deformable2.dll'} not found")
    sources = {name: support / name for name in SUPPORT_FILES}
    sources.update({name: module / name for name in MODULE_FILES})
    for name in ("dacom.dll", "x86math.dll", "ReadFile.dll"):
        if not sources[name].is_file():
            raise FileNotFoundError(f"{sources[name]} not found")
    hashes = {name: sha256_file(path) for name, path in sources.items() if path.is_file()}
    support_hash = hashlib.sha256("".join(hashes[n] for n in ("dacom.dll", "x86math.dll", "ReadFile.dll"))
                                  .encode("ascii")).hexdigest()
    label = label or f"d2-{hashes['Deformable2.dll'][:8]}-{support_hash[:6]}"
    target = BINS_DIR / label
    if (target / "stage.json").is_file():
        recorded = json.loads((target / "stage.json").read_text(encoding="utf-8"))
        if all(recorded["files"].get(n) == hashes[n] for n in ("Deformable2.dll", "dacom.dll",
                                                                 "x86math.dll", "ReadFile.dll")):
            return label
        raise RuntimeError(f"staged folder {target} holds other binaries; pick another --label")
    target.mkdir(parents=True, exist_ok=True)
    files = {}
    for name, path in sources.items():
        if path.is_file():
            shutil.copy2(path, target / name)
            files[name] = sha256_file(target / name)
    if any(files.get(n) != hashes[n] for n in hashes):
        shutil.rmtree(target)
        raise RuntimeError("a binary changed while it was copied; stage again")
    info = {"label": label, "support": str(support), "module": str(module), "commit": git_commit(),
            "staged": time.strftime("%Y-%m-%d %H:%M:%S"), "files": files}
    (target / "stage.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
    return label


def staged_folder(label: str) -> Path:
    folder = BINS_DIR / label
    if not (folder / "stage.json").is_file():
        raise FileNotFoundError(f"no staged binaries named {label} in {BINS_DIR}")
    return folder


def resolve_bins(args: argparse.Namespace) -> str:
    """The label of the binaries to test: --bins names a staged folder; otherwise --bin and
    --dll-dir are staged (default bin/ for both)."""
    if getattr(args, "bins", None):
        staged_folder(args.bins)
        return args.bins
    support = Path(args.bin) if getattr(args, "bin", None) else REPO_ROOT / "bin"
    module = Path(args.dll_dir) if getattr(args, "dll_dir", None) else support
    return stage(support, module, getattr(args, "label", None))


# ------------------------------------------------------------------------------------------
# Runs
# ------------------------------------------------------------------------------------------

def split_groups(log: Path) -> dict[str, str]:
    """The log's lines by group: a line "group <mode> <name>" starts a group."""
    groups: dict[str, list[str]] = {}
    current = "prologue"
    for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("group "):
            current = line[len("group "):].strip()
        groups.setdefault(current, []).append(line)
    return {name: "\n".join(body) + "\n" for name, body in groups.items()}


def run_mode(label: str, mode: str, run_dir: Path, targets: list[str] | None = None) -> tuple[int, Path]:
    """Runs one mode; writes <run>/<mode>.log and <run>/<mode>_hashes.txt (one line
    "<hash> <exit> <group>" per group). Returns the exit code and the hash file."""
    exe = build()
    bins = staged_folder(label)
    run_dir.mkdir(parents=True, exist_ok=True)
    log = run_dir / f"{mode}.log"
    command = [str(exe), "--bin", str(bins), "--data", str(DATA_DIR), "--out", str(log), mode]
    command += targets or []
    started = time.perf_counter()
    try:
        result = subprocess.run(command, capture_output=True, text=True, check=False, timeout=RUN_TIMEOUT_S)
        code = result.returncode
        summary = result.stdout.strip().splitlines()[-1] if result.stdout.strip() else ""
    except subprocess.TimeoutExpired:
        code = -1
        summary = "timed out"
    seconds = time.perf_counter() - started
    groups = split_groups(log) if log.is_file() else {}
    lines = [f"# deform {mode} hashes: bins {label}, {len(groups)} groups", "# hash exit group"]
    for group, text in groups.items():
        digest = hashlib.sha256(text.encode("utf-8")).hexdigest()[:16]
        lines.append(f"{digest} {code} {group}")
    hashes = run_dir / f"{mode}_hashes.txt"
    hashes.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{mode}: exit {code}, {len(groups)} groups in {seconds:.1f} s ({summary}); {log}")
    return code, hashes


def read_hashes(path: Path) -> dict[str, tuple[str, str]]:
    """{group: (hash, exit)} from a hash file."""
    table = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        digest, code, group = line.split(" ", 2)
        table[group] = (digest, code)
    return table


def compare_hashes(reference: Path, current: Path, what: str) -> int:
    """Prints the groups whose hash or exit code differs; returns their number plus the groups
    of the reference that did not run."""
    old = read_hashes(reference)
    new = read_hashes(current)
    changed = [key for key in old if key in new and old[key] != new[key]]
    missing = [key for key in old if key not in new]
    added = [key for key in new if key not in old]
    for key in changed:
        print(f"changed {key}: {old[key][0]} exit {old[key][1]} -> {new[key][0]} exit {new[key][1]}")
    for key in missing:
        print(f"not run {key}")
    for key in added:
        print(f"new     {key}")
    compared = len([key for key in old if key in new])
    print(f"{what}: {compared} compared, {len(changed)} changed, {len(missing)} not run, "
          f"{len(added)} not in the reference")
    return len(changed) + len(missing)


def write_reference(current: Path, mode: str, label: str) -> None:
    info = json.loads((staged_folder(label) / "stage.json").read_text(encoding="utf-8"))
    header = [f"# reference: bins {label}, commit {info['commit']}, "
              f"Deformable2.dll sha256 {info['files'].get('Deformable2.dll')}"]
    body = [line for line in current.read_text(encoding="utf-8").splitlines()
            if line and not line.startswith("# deform")]
    REFERENCE_DIR.mkdir(parents=True, exist_ok=True)
    reference_path(mode).write_text("\n".join(header + body) + "\n", encoding="utf-8")
    print(f"wrote {reference_path(mode)}")


def reference_label(mode: str) -> str | None:
    path = reference_path(mode)
    if not path.is_file():
        return None
    match = re.search(r"bins (\S+),", path.read_text(encoding="utf-8").splitlines()[0])
    return match.group(1) if match else None


def selected_modes(mode: str) -> list[str]:
    return list(MODES) if mode == "all" else [mode]


def run_command(args: argparse.Namespace, record: bool) -> int:
    label = resolve_bins(args)
    status = 0
    for mode in selected_modes(args.mode):
        code, hashes = run_mode(label, mode, OUT_DIR / "runs" / label, args.targets)
        status |= 1 if code != 0 else 0
        if record:
            if code != 0:
                print(f"{mode}: not recorded, the run failed", file=sys.stderr)
                continue
            if args.targets:
                print(f"{mode}: not recorded, a reference covers all files", file=sys.stderr)
                continue
            write_reference(hashes, mode, label)
        elif reference_path(mode).is_file():
            status |= 1 if compare_hashes(reference_path(mode), hashes, mode) else 0
        else:
            print(f"{mode}: no reference in {reference_path(mode)}")
    return status


def determinism(args: argparse.Namespace) -> int:
    """Runs each mode `runs` times with the same binaries and reports the groups that differ
    between the runs."""
    label = resolve_bins(args)
    status = 0
    for mode in selected_modes(args.mode):
        tables = []
        for run in range(1, args.runs + 1):
            code, hashes = run_mode(label, mode, OUT_DIR / "determinism" / f"{label}-{run}", args.targets)
            status |= 1 if code != 0 else 0
            tables.append(read_hashes(hashes))
        for run, table in enumerate(tables[1:], start=2):
            differing = [key for key in tables[0] if tables[0][key] != table.get(key)]
            differing += [key for key in table if key not in tables[0]]
            print(f"{mode}: run 1 and run {run}: {len(tables[0])} groups, {len(differing)} differ")
            for key in differing[:20]:
                print(f"  {key}")
            status |= 1 if differing else 0
    return status


def diff(args: argparse.Namespace) -> int:
    """Runs a mode with the old binaries and with the new ones, then prints the difference of
    each group that differs (or of the groups matching --group)."""
    status = 0
    new_label = resolve_bins(args)
    for mode in selected_modes(args.mode):
        old_label = args.old or reference_label(mode)
        if old_label is None:
            print(f"{mode}: no reference; give --old", file=sys.stderr)
            return 2
        logs = []
        for label in (old_label, new_label):
            run_mode(label, mode, OUT_DIR / "diff" / label, args.targets)
            logs.append(split_groups(OUT_DIR / "diff" / label / f"{mode}.log"))
        for group in sorted(set(logs[0]) | set(logs[1])):
            if args.group and not fnmatch.fnmatch(group.lower(), args.group.lower()):
                continue
            if logs[0].get(group) == logs[1].get(group):
                continue
            print(f"== {group}: {old_label} -> {new_label}")
            for line in difflib.unified_diff(logs[0].get(group, "").splitlines(),
                                             logs[1].get(group, "").splitlines(),
                                             f"{old_label}/{group}", f"{new_label}/{group}",
                                             n=args.context, lineterm=""):
                print(line)
            status = 1
    if status == 0:
        print("no difference")
    return status


# ------------------------------------------------------------------------------------------
# Command line
# ------------------------------------------------------------------------------------------

def add_bins_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--bin", help="folder of dacom.dll, x86math.dll and ReadFile.dll (default bin/)")
    parser.add_argument("--dll-dir", help="folder of the Deformable2.dll to test (default: the --bin folder)")
    parser.add_argument("--bins", help="label of binaries staged earlier (.out/bins/<label>)")
    parser.add_argument("--label", help="label for newly staged binaries")


def add_mode_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("mode", choices=(*MODES, "all"))
    parser.add_argument("targets", nargs="*",
                        help="ik: one .dfm for the character; dfm: files or folders relative to DATA "
                             "(default: all of DATA)")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="deform_tests", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    command = commands.add_parser("build", help="compile deform_test.exe")
    command.add_argument("--force", action="store_true")

    command = commands.add_parser("stage", help="copy the binaries to test into .out/bins")
    add_bins_arguments(command)

    command = commands.add_parser("run", help="run a mode and compare with the reference")
    add_bins_arguments(command)
    add_mode_arguments(command)

    command = commands.add_parser("record", help="run a mode and make it the reference")
    add_bins_arguments(command)
    add_mode_arguments(command)

    command = commands.add_parser("determinism", help="run a mode several times; compare the groups")
    add_bins_arguments(command)
    add_mode_arguments(command)
    command.add_argument("--runs", type=int, default=3)

    command = commands.add_parser("diff", help="print the log difference of the groups that differ")
    add_bins_arguments(command)
    add_mode_arguments(command)
    command.add_argument("--old", help="label of the old binaries (default: the reference's)")
    command.add_argument("--group", help="pattern of group names, e.g. 'dfm *heads*'")
    command.add_argument("--context", type=int, default=3)

    args = parser.parse_args(argv)
    if args.command == "build":
        print(build(args.force))
        return 0
    if args.command == "stage":
        label = resolve_bins(args)
        print(f"staged {label} in {staged_folder(label)}")
        return 0
    if args.command == "run":
        return run_command(args, record=False)
    if args.command == "record":
        return run_command(args, record=True)
    if args.command == "determinism":
        return determinism(args)
    return diff(args)


if __name__ == "__main__":
    sys.exit(main())
