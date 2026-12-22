"""Build and run the RendComp TriMesh test (trimesh_test.exe).

The program loads TriMesh .3db files through RendComp's TriMesh plugin. IMeshRead supplies
stream descriptors, bytes, corner indices and edge arrays. IMeshEdit writes strided and packed
streams, changes corner indices, adds and removes channels and groups and edits a clone.
The log is compared with reference/edit_log.txt.

  run      build, stage, run, compare with the reference (exit 1 on a difference)
  editor   check TriMesh queries, locks, reset, new groups and LOD changes (matching Release headers)
  index-start   check VMesh face-group and part indices without the stock files or reference
  record   build, stage, run, write the reference
  repeat   run twice and compare the two logs (determinism)

The program stages dacom.dll, ReadFile.dll, RendComp.dll and, for editor, EngBase.dll
(.out/bins/<label>/), never from bin/ directly. --bin names the folder (default bin/)."""

from __future__ import annotations

import argparse
import difflib
import hashlib
import json
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from tools.harnesses.deform_tests.runner import find_vcvars32
from tools.harnesses.trimesh_tests.meshes import write_index_part, write_meshes


PACKAGE_DIR = Path(__file__).resolve().parent
REPO_ROOT = PACKAGE_DIR.parent.parent.parent
BUILD_DIR = PACKAGE_DIR / "build"
OUT_DIR = PACKAGE_DIR / ".out"
BINS_DIR = OUT_DIR / "bins"
REFERENCE = PACKAGE_DIR / "reference" / "edit_log.txt"
REFERENCE_INFO = PACKAGE_DIR / "reference" / "edit_log.json"
DATA_DIR = REPO_ROOT / "DATA"
# The only stock TriMesh with live geometry: the trade lane tube (one list group). The ship
# shield .3db files keep their old mesh nodes only as freed UTF entries.
MESHES = ("FX/MISC/tlrtube.3db",)
BINARIES = ("dacom.dll", "x86math.dll", "ReadFile.dll", "RendComp.dll", "dacom.pdb", "x86math.pdb",
            "ReadFile.pdb", "RendComp.pdb")
RUN_TIMEOUT_S = 300
EDITOR_TIMEOUT_S = 30
# Source locations in log messages move with every edit of the module.
SOURCE_LOCATION = re.compile(r"\S*\.(?:cpp|h)(?:\(\d+\))?", re.IGNORECASE)


def build(force: bool = False) -> Path:
    """Compiles trimesh_test.exe against the headers in src/include when a source is newer."""
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    source = PACKAGE_DIR / "trimesh_test.cpp"
    headers = [REPO_ROOT / "src/include/RendComp/RendComp.h", REPO_ROOT / "src/include/Render/IMesh.h",
               REPO_ROOT / "src/include/ReadFile/ReadFile.h", REPO_ROOT / "src/include/DACOM/DACOM.h"]
    rendcomp = REPO_ROOT / "src/Engine/RendComp"
    headers.extend([REPO_ROOT / "src/include/DACOM/IIDs.h", REPO_ROOT / "src/include/EngBase/EngBase.h",
                    rendcomp / "TriMeshArch.h", rendcomp / "RendCompInternal.h",
                    REPO_ROOT / "src/include/Decomp/PluginBuild.h"])
    exe = BUILD_DIR / "trimesh_test.exe"
    newest = max(p.stat().st_mtime for p in [source, Path(__file__), *headers])
    if force or not exe.is_file() or exe.stat().st_mtime < newest:
        script = BUILD_DIR / "_build.cmd"
        script.write_text(
            "@echo off\r\n"
            f'call "{find_vcvars32()}" >nul || exit /b 1\r\n'
            "cl /nologo /std:c++17 /arch:IA32 /fp:precise /MT /O2 /W4 /EHsc /Zi "
            "/D_CRT_SECURE_NO_WARNINGS /DWIN32 /D_ITERATOR_DEBUG_LEVEL=1 "
            f'/I"{REPO_ROOT / "src/include"}" /I"{rendcomp}" '
            f'/Fo"{BUILD_DIR / "trimesh_test.obj"}" /Fd"{BUILD_DIR / "trimesh_test.vc.pdb"}" '
            f'"{source}" /Fe"{exe}" /link /DEBUG || exit /b 1\r\n',
            encoding="ascii")
        result = subprocess.run(["cmd.exe", "/d", "/c", str(script)], cwd=str(BUILD_DIR),
                                capture_output=True, text=True, check=False, timeout=600)
        if result.returncode != 0:
            raise RuntimeError(f"build failed:\n{result.stdout}\n{result.stderr}")
    return exe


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


def stage(bin_dir: Path, editor: bool = False) -> Path:
    """Copies the DLLs (and symbol files) into .out/bins/rc-<hash of RendComp.dll>-<hash
    of the others>/ with their hashes in stage.json."""
    bin_dir = bin_dir.resolve()
    required = BINARIES[:4] + (("EngBase.dll",) if editor else ())
    binaries = BINARIES + (("EngBase.dll", "EngBase.pdb") if editor else ())
    for name in required:
        if not (bin_dir / name).is_file():
            raise FileNotFoundError(f"{bin_dir / name} not found")
    hashes = {name: sha256_file(bin_dir / name) for name in binaries if (bin_dir / name).is_file()}
    dependencies = "".join(hashes[name] for name in required if name != "RendComp.dll")
    others = hashlib.sha256(dependencies.encode("ascii")).hexdigest()
    target = BINS_DIR / f"rc-{hashes['RendComp.dll'][:8]}-{others[:6]}"
    if (target / "stage.json").is_file():
        return target
    target.mkdir(parents=True, exist_ok=True)
    for name in hashes:
        shutil.copy2(bin_dir / name, target / name)
    try:
        shown = bin_dir.relative_to(REPO_ROOT.resolve()).as_posix()
    except ValueError:
        shown = str(bin_dir)
    info = {"bin": shown, "commit": git_commit(), "staged": time.strftime("%Y-%m-%d %H:%M:%S"),
            "files": hashes}
    (target / "stage.json").write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
    return target


def normalise(text: str, bins: Path) -> str:
    """Source locations, the repository folder and the staged folder's name are replaced."""
    lines = []
    for line in text.splitlines():
        for folder in (str(REPO_ROOT), REPO_ROOT.as_posix()):
            line = line.replace(folder, "<repo>")
        line = line.replace(bins.name, "<bins>")
        if line.startswith("fdump "):
            line = SOURCE_LOCATION.sub("<src>", line)
        lines.append(line)
    return "\n".join(lines) + "\n"


def run_once(exe: Path, bins: Path, log: Path) -> str:
    meshes = [str(DATA_DIR / mesh) for mesh in MESHES]
    meshes += [str(path) for path in write_meshes(DATA_DIR, OUT_DIR / "meshes")]
    for mesh in meshes:
        if not Path(mesh).is_file():
            raise FileNotFoundError(mesh)
    log.parent.mkdir(parents=True, exist_ok=True)
    result = subprocess.run([str(exe), str(bins), str(log), *meshes], capture_output=True, text=True,
                            check=False, timeout=RUN_TIMEOUT_S)
    if result.returncode != 0:
        raise RuntimeError(f"trimesh_test.exe exited with {result.returncode:#x}:\n{result.stderr}")
    return normalise(log.read_text(encoding="latin-1"), bins)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="trimesh_tests", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("run", "editor", "index-start", "record", "repeat"))
    parser.add_argument("--bin", default=str(REPO_ROOT / "bin"), help="folder of the DLLs (default bin/)")
    parser.add_argument("--force-build", action="store_true")
    args = parser.parse_args(argv)

    exe = build(args.force_build)
    bins = stage(Path(args.bin), args.command == "editor")
    print(f"binaries: {bins.name}")
    stamp = time.strftime("%Y%m%d-%H%M%S")
    if args.command in ("index-start", "editor"):
        editor = args.command == "editor"
        mesh = DATA_DIR / MESHES[0] if editor else write_index_part(OUT_DIR / "meshes")
        log = OUT_DIR / stamp / ("editor.txt" if editor else "index_start.txt")
        log.parent.mkdir(parents=True, exist_ok=True)
        result = subprocess.run([str(exe), str(bins), str(log), f"--{args.command}", str(mesh)],
                                check=False, timeout=EDITOR_TIMEOUT_S if editor else RUN_TIMEOUT_S)
        if log.is_file():
            print(log.read_text(encoding="latin-1"), end="")
        return result.returncode

    current = run_once(exe, bins, OUT_DIR / stamp / "edit_log.txt")
    (OUT_DIR / stamp / "edit_log.normalised.txt").write_text(current, encoding="utf-8")

    if args.command == "record":
        REFERENCE.parent.mkdir(parents=True, exist_ok=True)
        REFERENCE.write_text(current, encoding="utf-8", newline="\n")
        info = json.loads((bins / "stage.json").read_text(encoding="utf-8"))
        info["label"] = bins.name
        REFERENCE_INFO.write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8", newline="\n")
        print(f"reference written: {len(current.splitlines())} lines")
        return 0

    if args.command == "repeat":
        second = run_once(exe, bins, OUT_DIR / stamp / "edit_log_2.txt")
        if second == current:
            print("repeat: identical")
            return 0
        reference_text, other = current, second
        names = ("first run", "second run")
    else:
        if not REFERENCE.is_file():
            print("no reference; run 'record' first", file=sys.stderr)
            return 2
        reference_text = REFERENCE.read_text(encoding="utf-8")
        other = current
        names = ("reference", "current")
        if reference_text == other:
            print(f"identical to the reference ({len(other.splitlines())} lines)")
            return 0
    diff = list(difflib.unified_diff(reference_text.splitlines(), other.splitlines(), *names, lineterm="", n=2))
    print(f"DIFFERENT: {sum(1 for l in diff if l.startswith(('+', '-')) and not l.startswith(('+++', '---')))} changed lines")
    print("\n".join(diff[:200]))
    return 1
