"""Build and run the Thorn tests: the replay test (thorn_replay.exe) and the numeric test
(thorn_numeric.exe), together T1, and the helper comparison test (T2, thorn_t2.exe).

The T1 programs load dacom.dll, x86math.dll and Thorn.dll from a staged copy of the binaries
(.out/bins/<label>/), never from bin/ directly, so that a rebuild of the game during a run does
not change what is tested. The reference hashes in reference/ belong to one staged build; a run
of another build compares its hashes with them, and `diff` prints the full difference for one
scene or one numeric group."""

from __future__ import annotations

import argparse
import concurrent.futures
import difflib
import fnmatch
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path


PACKAGE_DIR = Path(__file__).resolve().parent
HARNESSES_DIR = PACKAGE_DIR.parent
REPO_ROOT = HARNESSES_DIR.parent.parent
BUILD_DIR = PACKAGE_DIR / "build"
OUT_DIR = PACKAGE_DIR / ".out"
BINS_DIR = OUT_DIR / "bins"
REFERENCE_DIR = PACKAGE_DIR / "reference"
REPLAY_REFERENCE = REFERENCE_DIR / "replay_hashes.txt"
NUMERIC_REFERENCE = REFERENCE_DIR / "numeric_hashes.txt"
DATA_DIR = REPO_ROOT / "DATA"
# The test's own scenes, for event types, entity types and values no stock scene has. In the
# scene lists they are named SYNTHETIC\<file>.
SCENES_DIR = PACKAGE_DIR / "scenes"
SYNTHETIC_PREFIX = "SYNTHETIC\\"
# The binaries the tests load, and their symbol files when present.
STAGED_FILES = ("dacom.dll", "x86math.dll", "Thorn.dll", "dacom.pdb", "x86math.pdb", "Thorn.pdb")
PROFILES = ("client", "extended")
FPU_MODES = ("pc24", "pc53")
# A scene run that takes longer than this is killed and counted as a hang.
SCENE_TIMEOUT_S = 120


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


def build(force: bool = False) -> dict[str, Path]:
    """Compiles thorn_replay.exe, thorn_numeric.exe and thorn_t2.exe when a source is newer than
    the exe.

    /arch:IA32 keeps the test's own float handling on x87, like the game's modules. The replay
    and numeric programs do no arithmetic on the values they log; they print their bits.
    thorn_t2.cpp includes the helpers of src/Engine/Thorn/ThornMath.h and compiles them with the
    floating-point options of the game's modules (/arch:IA32 /fp:precise /O2)."""
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    headers = [PACKAGE_DIR / "thorn_abi.h", PACKAGE_DIR / "thorn_common.h"]
    t2_headers = [REPO_ROOT / "src/Engine/Thorn/ThornMath.h",
                  REPO_ROOT / "src/include/Math/Math3D.h",
                  REPO_ROOT / "src/include/Math/X87Trig.h",
                  REPO_ROOT / "src/include/X86Math/X86Math.h"]
    programs = {
        "thorn_replay": PACKAGE_DIR / "thorn_replay.cpp",
        "thorn_numeric": PACKAGE_DIR / "thorn_numeric.cpp",
        "thorn_t2": PACKAGE_DIR / "thorn_t2.cpp",
    }
    inputs = {"thorn_replay": headers, "thorn_numeric": headers, "thorn_t2": t2_headers}
    options = {"thorn_t2": f'/I"{REPO_ROOT / "src/include"}" /I"{REPO_ROOT / "src/Engine/Thorn"}" '}
    outputs = {name: BUILD_DIR / f"{name}.exe" for name in programs}
    stale = [name for name, exe in outputs.items()
             if force or not exe.is_file() or exe.stat().st_mtime <
             max(p.stat().st_mtime for p in [*inputs[name], programs[name]])]
    if stale:
        lines = ["@echo off", f'call "{find_vcvars32()}" >nul || exit /b 1']
        for name in stale:
            lines.append(
                "cl /nologo /std:c++17 /arch:IA32 /fp:precise /MT /O2 /W4 /EHa /Zi "
                f"/D_CRT_SECURE_NO_WARNINGS /DWIN32 {options.get(name, '')}"
                f'/Fo"{BUILD_DIR / (name + ".obj")}" /Fd"{BUILD_DIR / (name + ".vc.pdb")}" '
                f'"{programs[name]}" /Fe"{outputs[name]}" /link /DEBUG || exit /b 1')
        script = BUILD_DIR / "_build.cmd"
        script.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
        result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR),
                                capture_output=True, text=True, check=False, timeout=600)
        if result.returncode != 0:
            raise RuntimeError(f"build failed:\n{result.stdout}\n{result.stderr}")
    check_abi()
    return outputs


def check_abi() -> None:
    """Compiles abi_check.cpp, which compares the test's layouts with the headers in src.
    A failure is only reported: the test itself does not include the src headers."""
    source = PACKAGE_DIR / "abi_check.cpp"
    marker = BUILD_DIR / "abi_check.ok"
    inputs = [source, PACKAGE_DIR / "thorn_abi.h",
              REPO_ROOT / "src/include/Thorn/Thorn.h", REPO_ROOT / "src/include/Thorn/Controls.h"]
    if marker.is_file() and marker.stat().st_mtime >= max(p.stat().st_mtime for p in inputs):
        return
    script = BUILD_DIR / "_abi_check.cmd"
    script.write_text(
        "@echo off\r\n"
        f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
        "cl /nologo /std:c++17 /arch:IA32 /c /W3 /D_CRT_SECURE_NO_WARNINGS /DWIN32 "
        f'/I"{REPO_ROOT / "src/include"}" /I"{REPO_ROOT / "src/Engine/Thorn"}" '
        f'/Fo"{BUILD_DIR / "abi_check.obj"}" "{source}"\r\n',
        encoding="ascii")
    result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR),
                            capture_output=True, text=True, check=False, timeout=300)
    if result.returncode == 0:
        marker.write_text("ok\n", encoding="ascii")
    else:
        print("warning: abi_check.cpp does not compile against src/include; the test's layouts "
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


def stage(source: Path, label: str | None = None) -> str:
    """Copies the tested binaries from source into .out/bins/<label>/ and records their commit
    and hashes in stage.json. The default label is <commit>-<first 8 hex of Thorn.dll's hash>."""
    source = source.resolve()
    thorn = source / "Thorn.dll"
    if not thorn.is_file():
        raise FileNotFoundError(f"{thorn} not found")
    thorn_hash = sha256_file(thorn)
    commit = git_commit()
    label = label or f"{commit}-{thorn_hash[:8]}"
    target = BINS_DIR / label
    if (target / "stage.json").is_file():
        recorded = json.loads((target / "stage.json").read_text(encoding="utf-8"))
        if recorded["files"].get("Thorn.dll") == thorn_hash:
            return label
        raise RuntimeError(f"staged folder {target} holds another Thorn.dll; pick another --label")
    target.mkdir(parents=True, exist_ok=True)
    files = {}
    for name in STAGED_FILES:
        path = source / name
        if path.is_file():
            shutil.copy2(path, target / name)
            files[name] = sha256_file(target / name)
    if files.get("Thorn.dll") != thorn_hash:
        shutil.rmtree(target)
        raise RuntimeError("Thorn.dll changed while it was copied; stage again")
    info = {"label": label, "source": str(source), "commit": commit,
            "staged": time.strftime("%Y-%m-%d %H:%M:%S"), "files": files}
    (target / "stage.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
    return label


def staged_folder(label: str) -> Path:
    folder = BINS_DIR / label
    if not (folder / "stage.json").is_file():
        raise FileNotFoundError(f"no staged binaries named {label} in {BINS_DIR}")
    return folder


def resolve_bins(args: argparse.Namespace) -> str:
    """The label of the binaries to test: --bins names a staged folder, --bin a folder to stage
    (default bin/)."""
    if getattr(args, "bins", None):
        staged_folder(args.bins)
        return args.bins
    return stage(Path(args.bin) if getattr(args, "bin", None) else REPO_ROOT / "bin",
                 getattr(args, "label", None))


# ------------------------------------------------------------------------------------------
# Replay test (T1)
# ------------------------------------------------------------------------------------------

def scene_list(patterns: list[str] | None) -> list[str]:
    """Every .thn file under DATA, as paths relative to DATA with backslashes, sorted; then the
    test's own scenes as SYNTHETIC\\<file>."""
    scenes = []
    for path in DATA_DIR.rglob("*"):
        if path.is_file() and path.suffix.lower() == ".thn":
            scenes.append(str(path.relative_to(DATA_DIR)).replace("/", "\\"))
    scenes.sort(key=str.lower)
    scenes += sorted(SYNTHETIC_PREFIX + path.name for path in SCENES_DIR.glob("*.thn"))
    if patterns:
        scenes = [s for s in scenes
                  if any(fnmatch.fnmatch(s.lower(), p.lower().replace("/", "\\")) for p in patterns)]
    return scenes


def replay_log_path(run_dir: Path, profile: str, scene: str) -> Path:
    return run_dir / profile / (scene.replace("\\", "/") + ".log")


def scene_location(scene: str) -> tuple[Path, str]:
    """The data folder and the path in it of a scene of scene_list."""
    if scene.startswith(SYNTHETIC_PREFIX):
        return SCENES_DIR, scene[len(SYNTHETIC_PREFIX):]
    return DATA_DIR, scene


def run_scene(exe: Path, bins: Path, profile: str, scene: str,
              log: Path | None) -> tuple[str, int, float, str, int]:
    """Runs one scene; returns (scene, exit code, seconds, log hash, log lines). The program
    hashes its log itself and writes it only when a log path is given."""
    data, relative = scene_location(scene)
    command = [str(exe), "--bin", str(bins), "--data", str(data), "--profile", profile]
    if log is not None:
        log.parent.mkdir(parents=True, exist_ok=True)
        command += ["--out", str(log)]
    start = time.perf_counter()
    digest = "-" * 16
    lines = 0
    try:
        result = subprocess.run(command + [relative], capture_output=True, text=True, check=False,
                                timeout=SCENE_TIMEOUT_S)
        code = result.returncode
        match = re.search(r"^hash ([0-9a-f]{64}) lines (\d+)", result.stdout, re.MULTILINE)
        if match:
            digest = match.group(1)[:16]
            lines = int(match.group(2))
    except subprocess.TimeoutExpired:
        code = -1
    return scene, code, time.perf_counter() - start, digest, lines


def replay(label: str, profiles: list[str], patterns: list[str] | None, jobs: int,
           run_name: str | None = None, keep_logs: bool = False) -> Path:
    """Runs every scene once per profile and writes <run>/hashes.txt. One process per scene and
    profile: Thorn keeps Lua globals between loads in one process, so one
    process per scene keeps each log independent of the other scenes. With keep_logs the full
    logs go to <run>/<profile>/<scene>.log (several gigabytes for all scenes)."""
    exe = build()["thorn_replay"]
    bins = staged_folder(label)
    scenes = scene_list(patterns)
    run_dir = OUT_DIR / "replay" / (run_name or label)
    if run_dir.exists():
        shutil.rmtree(run_dir)
    run_dir.mkdir(parents=True)
    started = time.perf_counter()
    results: dict[tuple[str, str], tuple[int, float, str, int]] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {}
        # The largest scripts first, so that the long scenes do not run last on their own.
        by_size = sorted(scenes, key=lambda scene: -Path(*scene_location(scene)).stat().st_size)
        for profile in profiles:
            for scene in by_size:
                log = replay_log_path(run_dir, profile, scene) if keep_logs else None
                futures[pool.submit(run_scene, exe, bins, profile, scene, log)] = profile
        for future in concurrent.futures.as_completed(futures):
            scene, code, seconds, digest, lines = future.result()
            results[(futures[future], scene)] = (code, seconds, digest, lines)
    elapsed = time.perf_counter() - started
    hash_lines = [f"# thorn replay hashes: bins {label}, {len(scenes)} scenes",
                  "# profile hash exit scene"]
    failures = 0
    total_lines = 0
    for profile in profiles:
        for scene in scenes:
            code, _, digest, lines = results[(profile, scene)]
            failures += code != 0
            total_lines += lines
            hash_lines.append(f"{profile} {digest} {code} {scene}")
    (run_dir / "hashes.txt").write_text("\n".join(hash_lines) + "\n", encoding="utf-8")
    slowest = sorted(results.items(), key=lambda item: -item[1][1])[:5]
    summary = {"bins": label, "scenes": len(scenes), "profiles": profiles,
               "seconds": round(elapsed, 1), "jobs": jobs, "failures": failures,
               "log_lines": total_lines,
               "slowest": [[p, s, round(r[1], 2), r[3]] for (p, s), r in slowest]}
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"replay: {len(scenes)} scenes x {len(profiles)} profiles in {elapsed:.1f} s "
          f"({jobs} at a time), {failures} non-zero exits, {total_lines} log lines; {run_dir}")
    return run_dir


def read_hashes(path: Path) -> dict[tuple[str, str], tuple[str, str]]:
    """{(group, name): (hash, exit)} from a hash file of either test."""
    table = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        group, digest, code, name = line.split(" ", 3)
        table[(group, name)] = (digest, code)
    return table


def compare_hashes(reference: Path, current: Path, what: str) -> int:
    """Prints the entries whose hash or exit code differs; returns their number."""
    old = read_hashes(reference)
    new = read_hashes(current)
    changed = [key for key in old if key in new and old[key] != new[key]]
    missing = [key for key in old if key not in new]
    added = [key for key in new if key not in old]
    for key in sorted(changed):
        print(f"changed {key[0]} {key[1]}: {old[key][0]} exit {old[key][1]} -> "
              f"{new[key][0]} exit {new[key][1]}")
    for key in sorted(missing):
        print(f"not run {key[0]} {key[1]}")
    for key in sorted(added):
        print(f"new     {key[0]} {key[1]}")
    compared = len([key for key in old if key in new])
    print(f"{what}: {compared} compared, {len(changed)} changed, {len(missing)} not run, "
          f"{len(added)} not in the reference")
    return len(changed)


def write_reference(current: Path, reference: Path, label: str) -> None:
    info = json.loads((staged_folder(label) / "stage.json").read_text(encoding="utf-8"))
    header = [f"# reference: bins {label}, commit {info['commit']}, "
              f"Thorn.dll sha256 {info['files'].get('Thorn.dll')}"]
    body = [line for line in current.read_text(encoding="utf-8").splitlines()
            if line and not line.startswith("# thorn")]
    REFERENCE_DIR.mkdir(parents=True, exist_ok=True)
    reference.write_text("\n".join(header + body) + "\n", encoding="utf-8")
    print(f"wrote {reference}")


def reference_label(reference: Path) -> str | None:
    if not reference.is_file():
        return None
    first = reference.read_text(encoding="utf-8").splitlines()[0]
    match = re.search(r"bins (\S+),", first)
    return match.group(1) if match else None


# ------------------------------------------------------------------------------------------
# Numeric test (T2)
# ------------------------------------------------------------------------------------------

def numeric(label: str, run_name: str | None = None) -> Path:
    """Runs thorn_numeric.exe once per floating-point mode (pc24 is the game's mode; pc53 is
    for information); each writes one log, split here into its case groups. The curves and
    paths of the stock scenes are included. Writes <run>/hashes.txt with one hash per group
    and mode."""
    exe = build()["thorn_numeric"]
    bins = staged_folder(label)
    run_dir = OUT_DIR / "numeric" / (run_name or label)
    if run_dir.exists():
        shutil.rmtree(run_dir)
    run_dir.mkdir(parents=True)
    started = time.perf_counter()
    lines = [f"# thorn numeric hashes: bins {label}", "# mode hash exit group"]
    for mode in FPU_MODES:
        log = run_dir / f"{mode}.log"
        result = subprocess.run([str(exe), "--bin", str(bins), "--data", str(DATA_DIR),
                                 "--fpu", mode, "--out", str(log)],
                                capture_output=True, check=False, timeout=600)
        for group, text in split_groups(log).items():
            group_file = run_dir / mode / (re.sub(r'[<>:"/\\|?*]', "_", group) + ".log")
            group_file.parent.mkdir(parents=True, exist_ok=True)
            group_file.write_text(text, encoding="utf-8", newline="\n")
            digest = hashlib.sha256(text.encode("utf-8")).hexdigest()[:16]
            lines.append(f"{mode} {digest} {result.returncode} {group}")
    (run_dir / "hashes.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"numeric: {len(lines) - 2} groups in {time.perf_counter() - started:.1f} s in {run_dir}")
    return run_dir


def split_groups(log: Path) -> dict[str, str]:
    """The log's lines by group: a line "group <name>" starts a group."""
    groups: dict[str, list[str]] = {}
    current = "start"
    for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("group "):
            current = line[len("group "):].strip()
        groups.setdefault(current, []).append(line)
    return {name: "\n".join(body) + "\n" for name, body in groups.items()}


# ------------------------------------------------------------------------------------------
# Helper comparison test (T2)
# ------------------------------------------------------------------------------------------

def float_bits(text: str) -> str:
    """The hex bits of a float as the numeric log writes it ("#7fc00000", "-0" or decimal)."""
    if text.startswith("#"):
        return text[1:]
    return struct.pack("<f", float(text))[::-1].hex()


def write_t2_stock(label: str, target: Path) -> int:
    """Writes the keys of the stock curves and the points and orientations of the stock paths,
    as the numeric test logged them for the staged binaries `label` (pc24), into `target`:
    lines "curve <t v in out bits>...", "points <x y z bits>..." and "quats <w x y z bits>...".
    Runs the numeric test first when its log is missing. Returns the number of lines."""
    log_dir = OUT_DIR / "numeric" / label / "pc24"
    if not any(log_dir.glob("stock-*.log")):
        numeric(label)
    lines = []
    for log in sorted(log_dir.glob("stock-curves *.log")):
        for line in log.read_text(encoding="utf-8").splitlines():
            if line.startswith("  curve "):
                keys = re.findall(r"\(([^()]*)\)", line.split(" from ")[0])
                values = [float_bits(v) for key in keys for v in key.split(",")]
                lines.append("curve " + " ".join(values))
    for log in sorted(log_dir.glob("stock-paths *.log")):
        for line in log.read_text(encoding="utf-8").splitlines():
            if not line.startswith("  path "):
                continue
            points, quats = [], []
            for group in re.findall(r"\{([^{}]*)\}", line):
                values = [float_bits(v) for v in group.split(",")]
                (points if len(values) == 3 else quats).extend(values)
            lines.append("points " + " ".join(points))
            if quats:
                lines.append("quats " + " ".join(quats))
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("\n".join(lines) + "\n", encoding="ascii")
    return len(lines)


def t2(cases: int | None, only: str | None, exhaustive: bool) -> int:
    """Runs thorn_t2.exe with the stock inputs of the reference binaries; its log goes to
    .out/t2/t2.log. Returns its exit code (1: a pc24 difference outside the accepted kinds)."""
    exe = build()["thorn_t2"]
    stock = OUT_DIR / "t2" / "stock.txt"
    stock.parent.mkdir(parents=True, exist_ok=True)
    label = reference_label(NUMERIC_REFERENCE)
    if label is not None and (BINS_DIR / label / "stage.json").is_file():
        print(f"t2: stock inputs from bins {label}: {write_t2_stock(label, stock)} lines")
    command = [str(exe), "--out", str(OUT_DIR / "t2" / "t2.log")]
    if stock.is_file():
        command += ["--stock", str(stock)]
    if cases is not None:
        command += ["--cases", str(cases)]
    if only:
        command += ["--only", only]
    if exhaustive:
        command.append("--exhaustive")
    return subprocess.run(command, check=False).returncode


# ------------------------------------------------------------------------------------------
# Differences
# ------------------------------------------------------------------------------------------

ID_PATTERN = re.compile(r"\bid=-?\d+")


def print_diff(old_lines: list[str], new_lines: list[str], old_name: str, new_name: str,
               ignore_ids: bool, context: int) -> int:
    if ignore_ids:
        old_lines = [ID_PATTERN.sub("id=*", line) for line in old_lines]
        new_lines = [ID_PATTERN.sub("id=*", line) for line in new_lines]
    count = 0
    for line in difflib.unified_diff(old_lines, new_lines, old_name, new_name, n=context,
                                     lineterm=""):
        print(line)
        count += 1
    if count == 0:
        print("no difference")
    return 0 if count == 0 else 1


def diff_scene(args: argparse.Namespace) -> int:
    """Runs one scene with the reference binaries and with the new ones, then prints the
    difference of the two logs."""
    old_label = args.old or reference_label(REPLAY_REFERENCE)
    if old_label is None:
        print("no reference; give --old", file=sys.stderr)
        return 2
    new_label = resolve_bins(args)
    exe = build()["thorn_replay"]
    scenes = scene_list([args.scene])
    if len(scenes) != 1:
        print(f"{args.scene} matches {len(scenes)} scenes", file=sys.stderr)
        return 2
    scene = scenes[0]
    status = 0
    for profile in ([args.profile] if args.profile else list(PROFILES)):
        logs = []
        for label in (old_label, new_label):
            log = replay_log_path(OUT_DIR / "diff" / label, profile, scene)
            run_scene(exe, staged_folder(label), profile, scene, log)
            logs.append(log)
        print(f"== {scene} profile {profile}: {old_label} -> {new_label}")
        status |= print_diff(logs[0].read_text(encoding="utf-8", errors="replace").splitlines(),
                             logs[1].read_text(encoding="utf-8", errors="replace").splitlines(),
                             str(logs[0]), str(logs[1]), args.ignore_ids, args.context)
    return status


def diff_numeric(args: argparse.Namespace) -> int:
    old_label = args.old or reference_label(NUMERIC_REFERENCE)
    if old_label is None:
        print("no reference; give --old", file=sys.stderr)
        return 2
    new_label = resolve_bins(args)
    runs = [numeric(old_label, f"diff-{old_label}"), numeric(new_label, f"diff-{new_label}")]
    status = 0
    for mode in ([args.fpu] if args.fpu else list(FPU_MODES)):
        old_groups = split_groups(runs[0] / f"{mode}.log")
        new_groups = split_groups(runs[1] / f"{mode}.log")
        for group in sorted(set(old_groups) | set(new_groups)):
            if args.group and not fnmatch.fnmatch(group, args.group):
                continue
            if old_groups.get(group) == new_groups.get(group):
                continue
            print(f"== {mode} {group}")
            status |= print_diff(old_groups.get(group, "").splitlines(),
                                 new_groups.get(group, "").splitlines(),
                                 f"{old_label}/{mode}/{group}", f"{new_label}/{mode}/{group}",
                                 False, args.context)
    if status == 0:
        print("no difference")
    return status


# ------------------------------------------------------------------------------------------
# Command line
# ------------------------------------------------------------------------------------------

def add_bins_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--bin", help="folder of the binaries to test (staged first; default bin/)")
    parser.add_argument("--bins", help="label of binaries staged earlier (.out/bins/<label>)")
    parser.add_argument("--label", help="label for newly staged binaries")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="thorn_tests", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    command = commands.add_parser("build", help="compile thorn_replay.exe, thorn_numeric.exe "
                                                "and thorn_t2.exe")
    command.add_argument("--force", action="store_true")

    command = commands.add_parser("t2", help="compare the original forms of the numeric "
                                             "helpers with ThornMath.h (T2)")
    command.add_argument("--cases", type=int, help="random cases per check (default 200000)")
    command.add_argument("--only", help="checks whose name starts with this text")
    command.add_argument("--exhaustive", action="store_true",
                         help="also compare the quaternion log and exp over every float input")

    command = commands.add_parser("stage", help="copy the binaries to test into .out/bins")
    add_bins_arguments(command)

    for name, text in (("replay", "run the replay test (T1) and compare with the reference"),
                       ("numeric", "run the numeric helper test (T2) and compare with the reference"),
                       ("all", "run both tests and compare with the references")):
        command = commands.add_parser(name, help=text)
        add_bins_arguments(command)
        command.add_argument("--write-reference", action="store_true",
                             help="make this run the new reference")
        if name != "numeric":
            command.add_argument("--profile", choices=PROFILES, help="one profile only")
            command.add_argument("--jobs", type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)),
                                 help="scenes run at the same time (default: half the CPUs, at most 8)")
            command.add_argument("--keep-logs", action="store_true",
                                 help="also write every scene's log to .out (several GB for all)")
            command.add_argument("scenes", nargs="*",
                                 help="patterns of scene paths relative to DATA (default: all)")

    command = commands.add_parser("determinism", help="run the tests several times; compare the logs")
    add_bins_arguments(command)
    command.add_argument("--runs", type=int, default=3)
    command.add_argument("--tests", choices=("replay", "numeric", "both"), default="both")
    command.add_argument("--jobs", type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)))
    command.add_argument("scenes", nargs="*")

    command = commands.add_parser("diff", help="print the log difference of one scene")
    add_bins_arguments(command)
    command.add_argument("scene", help="scene path relative to DATA, or SYNTHETIC\\<file> (a pattern "
                                       "matching one scene)")
    command.add_argument("--old", help="label of the old binaries (default: the reference's)")
    command.add_argument("--profile", choices=PROFILES)
    command.add_argument("--ignore-ids", action="store_true", help="ignore event ids (id=...)")
    command.add_argument("--context", type=int, default=3)

    command = commands.add_parser("numeric-diff", help="print the differences of the numeric groups")
    add_bins_arguments(command)
    command.add_argument("--old", help="label of the old binaries (default: the reference's)")
    command.add_argument("--fpu", choices=FPU_MODES)
    command.add_argument("--group", help="pattern of group names")
    command.add_argument("--context", type=int, default=3)

    args = parser.parse_args(argv)

    if args.command == "build":
        for name, path in build(args.force).items():
            print(f"{name}: {path}")
        return 0
    if args.command == "stage":
        label = resolve_bins(args)
        print(f"staged {label} in {staged_folder(label)}")
        return 0
    if args.command == "diff":
        return diff_scene(args)
    if args.command == "numeric-diff":
        return diff_numeric(args)
    if args.command == "t2":
        return t2(args.cases, args.only, args.exhaustive)

    label = resolve_bins(args)
    if args.command == "determinism":
        return determinism(label, args.runs, args.jobs, args.scenes, args.tests)

    status = 0
    if args.command in ("replay", "all"):
        profiles = [args.profile] if args.profile else list(PROFILES)
        run_dir = replay(label, profiles, args.scenes, args.jobs, keep_logs=args.keep_logs)
        if args.write_reference:
            write_reference(run_dir / "hashes.txt", REPLAY_REFERENCE, label)
        elif REPLAY_REFERENCE.is_file():
            status |= 1 if compare_hashes(REPLAY_REFERENCE, run_dir / "hashes.txt", "replay") else 0
    if args.command in ("numeric", "all"):
        run_dir = numeric(label)
        if args.write_reference:
            write_reference(run_dir / "hashes.txt", NUMERIC_REFERENCE, label)
        elif NUMERIC_REFERENCE.is_file():
            status |= 1 if compare_hashes(NUMERIC_REFERENCE, run_dir / "hashes.txt", "numeric") else 0
    return status


def determinism(label: str, runs: int, jobs: int, patterns: list[str] | None,
                tests: str = "both") -> int:
    """Runs the tests `runs` times with the same binaries and reports any log that differs
    between the runs."""
    replay_hashes = []
    numeric_hashes = []
    for run in range(1, runs + 1):
        if tests in ("replay", "both"):
            replay_dir = replay(label, list(PROFILES), patterns, jobs, f"determinism-{run}")
            replay_hashes.append((replay_dir / "hashes.txt").read_text(encoding="utf-8"))
        if tests in ("numeric", "both"):
            numeric_dir = numeric(label, f"determinism-{run}")
            numeric_hashes.append((numeric_dir / "hashes.txt").read_text(encoding="utf-8"))
    status = 0
    for name, texts in (("replay", replay_hashes), ("numeric", numeric_hashes)):
        if not texts:
            continue
        first = read_hashes_text(texts[0])
        for run, text in enumerate(texts[1:], start=2):
            other = read_hashes_text(text)
            differing = [key for key in first if first[key] != other.get(key)]
            print(f"{name}: run 1 and run {run}: {len(first)} logs, {len(differing)} differ")
            for key in differing[:20]:
                print(f"  {key[0]} {key[1]}")
            status |= 1 if differing else 0
    return status


def read_hashes_text(text: str) -> dict[tuple[str, str], tuple[str, str]]:
    table = {}
    for line in text.splitlines():
        if not line or line.startswith("#"):
            continue
        group, digest, code, name = line.split(" ", 3)
        table[(group, name)] = (digest, code)
    return table


if __name__ == "__main__":
    sys.exit(main())
