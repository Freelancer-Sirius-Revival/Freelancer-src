"""Function coverage: which functions of src run in the scenarios of fl_probe.

  build   the solution with a mark at the start of every function, into build/bin
  run     the scenarios of a pass (or single ones) with that build; one folder of marks per scenario
  report  the functions, folders and scenarios, from the marks and the PDB files

tools/harnesses/README.md, section "Function coverage", describes the results."""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

from tools.harnesses.coverage.symbols import plain_name, read_functions
from tools.harnesses.fl_probe import runner as fl_probe

PACKAGE_DIR = Path(__file__).resolve().parent
REPO_ROOT = PACKAGE_DIR.parent.parent.parent
BUILD_DIR = PACKAGE_DIR / "build"
BIN_DIR = BUILD_DIR / "bin"
# The same code linked without the functions that nothing refers to.
CALLED_DIR = BUILD_DIR / "bin_called"
HITS_DIR = BUILD_DIR / "hits"
RESULT_PATH = BUILD_DIR / "coverage.json"
# Source folders whose functions count, and the parts of them that are other projects' code.
SOURCE_FOLDERS = ("src/", "plugins/console/")
FOREIGN_FOLDERS = ("src/thirdparty/", "/lua32/", "src/include/ivp/")
BYTES_PER_MARK = 16
# The mark is at the return address of the call at the start of the function.
CALL_LENGTH = 5


# ------------------------------------------------------------------------------------------
# Build
# ------------------------------------------------------------------------------------------

def find_msbuild() -> Path:
    install = fl_probe.find_vcvars32().parents[3]
    msbuild = install / "MSBuild" / "Current" / "Bin" / "MSBuild.exe"
    if not msbuild.is_file():
        raise FileNotFoundError(msbuild)
    return msbuild


def msbuild_solution(bin_name: str, only_referenced: bool, jobs: int) -> int:
    command = [str(find_msbuild()), str(REPO_ROOT / "src" / "Freelancer.sln"), "-t:Build",
               "-p:Configuration=Release", "-p:Platform=Win32", "-p:WholeProgramOptimization=false",
               f"-p:DirectoryBuildPropsPath={PACKAGE_DIR / 'coverage.props'}",
               f"-p:DirectoryBuildTargetsPath={PACKAGE_DIR / 'coverage.targets'}",
               f"-p:CoverageBinDirName={bin_name}",
               f"-p:CoverageOnlyReferenced={'true' if only_referenced else 'false'}",
               f"-p:CL_MPCount={jobs}", f"-m:{jobs}", "-nologo", "-nodeReuse:false", "-v:minimal",
               "-clp:ErrorsOnly;NoSummary"]
    return subprocess.run(command, creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS).returncode


def copy_other_files() -> None:
    """The files of bin/ that the build does not write: settings, templates and resource DLLs."""
    for source in (REPO_ROOT / "bin").iterdir():
        target = BIN_DIR / source.name
        if source.is_file() and source.suffix.lower() in (".ini", ".txt", ".fl", ".dll") and not target.exists():
            shutil.copy2(source, target)
    for source in (REPO_ROOT / "bin").glob("*.ini"):
        shutil.copy2(source, BIN_DIR / source.name)


def build(jobs: int) -> int:
    # Marks are places in the binaries that the runs used.
    shutil.rmtree(HITS_DIR, ignore_errors=True)
    # The second folder first: both use the same object files, and the marks belong to build/bin.
    for name, only_referenced in ((CALLED_DIR.name, True), (BIN_DIR.name, False)):
        code = msbuild_solution(name, only_referenced, jobs)
        if code != 0:
            print(f"The build of {name} failed ({code})")
            return code
    copy_other_files()
    print(f"Coverage build in {BIN_DIR}")
    return 0


# ------------------------------------------------------------------------------------------
# Run
# ------------------------------------------------------------------------------------------

def mark_into_scenario_folder(scenario: Path) -> None:
    folder = HITS_DIR / scenario.stem
    if folder.is_dir():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    os.environ["FL_COVERAGE_DIR"] = str(folder)


def run(names: list[str]) -> int:
    """Runs passes and single scenarios with the coverage build; the marks of an earlier run of the
    same scenario are replaced."""
    if not (BIN_DIR / "freelancer.exe").is_file():
        print("No coverage build; run `build` first")
        return 1
    failed = 0
    for name in names:
        if name in fl_probe.PASS_NAMES:
            failed += fl_probe.run_pass([name], BIN_DIR, fl_probe.PASS_EXPECT_SET, [],
                                        before_scenario=mark_into_scenario_folder) != 0
            continue
        scenario = fl_probe.SCENARIO_DIR / f"{Path(name).stem}.ini"
        mark_into_scenario_folder(scenario)
        sets = fl_probe.parse_scenario(scenario)["expect_sets"]
        expect = fl_probe.PASS_EXPECT_SET if fl_probe.PASS_EXPECT_SET in sets else None
        passed = fl_probe.run_scenario(scenario, bin_dir=BIN_DIR, expect_set=expect)["passed"]
        print(f"{scenario.stem}: {'passed' if passed else 'failed'}", flush=True)
        failed += not passed
    return 1 if failed else 0


# ------------------------------------------------------------------------------------------
# Report
# ------------------------------------------------------------------------------------------

def source_path(file: str) -> str | None:
    """The path below the repository, or None for code that does not count."""
    try:
        relative = Path(file).resolve().relative_to(REPO_ROOT).as_posix()
    except (ValueError, OSError):
        return None
    low = relative.lower()
    if not low.startswith(SOURCE_FOLDERS) or any(part in low for part in FOREIGN_FOLDERS):
        return None
    return relative


_CLASS_LINE = re.compile(r"^\s*(template\b.*)?(class|struct|union)\b")


class SourceLines:
    """Tells the functions the compiler writes itself: their source line is the head of the class."""

    def __init__(self) -> None:
        self.files: dict[str, list[str]] = {}

    def is_class_head(self, path: str, line: int) -> bool:
        if path not in self.files:
            self.files[path] = (REPO_ROOT / path).read_text(encoding="utf-8", errors="replace").splitlines()
        lines = self.files[path]
        return line <= len(lines) and _CLASS_LINE.match(lines[line - 1]) is not None


def module_functions(folder: Path) -> dict[str, dict[int, tuple[str, int, str, int]]]:
    """Per module the functions that count: address -> (path, line, name, size in bytes)."""
    sources = SourceLines()
    result = {}
    for module in sorted([*folder.glob("*.exe"), *folder.glob("*.dll")]):
        if not module.with_suffix(".pdb").is_file():
            continue
        functions = {}
        for function in read_functions(module):
            path = source_path(function.file)
            name = plain_name(function.name)
            if path is None or "`" in name or sources.is_class_head(path, function.line):
                continue
            functions[function.address] = (path, function.line, name, function.size)
        result[module.name.lower()] = functions
    return result


def read_marks(scenario_dir: Path, modules: dict[str, dict]) -> dict[str, set[tuple]]:
    """Per program (freelancer.exe, flserver.exe, ...) the functions with a mark."""
    ran: dict[str, set[tuple]] = defaultdict(set)
    for file in scenario_dir.glob("*.hits"):
        program, module = re.fullmatch(r"(.+?\.exe)\.\d+\.(.+)\.hits", file.name, re.I).groups()
        marks = file.read_bytes()
        for address, function in modules.get(module.lower(), {}).items():
            index = (address + CALL_LENGTH) // BYTES_PER_MARK
            if index < len(marks) and marks[index]:
                ran[program.lower()].add(function[:3])
    return ran


def collect() -> dict:
    modules = module_functions(BIN_DIR)
    called = {function[:3] for functions in module_functions(CALLED_DIR).values() for function in functions.values()}
    functions: dict[tuple, dict] = {}
    for module, entries in modules.items():
        for path, line, name, size in entries.values():
            referenced = (path, line, name) in called
            # A function of a header that nothing refers to is unused or inlined at every place.
            if not referenced and path.lower().endswith(".h"):
                continue
            entry = functions.setdefault((path, line, name), {
                "file": path, "line": line, "name": name, "size": size, "modules": [], "scenarios": [],
                "programs": [], "referenced": referenced})
            if module not in entry["modules"]:
                entry["modules"].append(module)
    for folder in sorted(HITS_DIR.iterdir()):
        for program, ran in read_marks(folder, modules).items():
            for key in ran & functions.keys():
                entry = functions[key]
                if folder.name not in entry["scenarios"]:
                    entry["scenarios"].append(folder.name)
                if program not in entry["programs"]:
                    entry["programs"].append(program)
    return {"scenarios": sorted(p.name for p in HITS_DIR.iterdir()),
            "functions": sorted(functions.values(), key=lambda f: (f["file"], f["line"]))}


def folder_of(path: str, depth: int) -> str:
    return "/".join(path.split("/")[:-1][:depth])


def print_shares(functions: list[dict], key) -> None:
    """A line per group: functions with a reference, how many of them ran, the same as shares of the
    functions and of their machine code, and the functions without a reference."""
    groups: dict[str, list[dict]] = defaultdict(list)
    for function in functions:
        for group in key(function):
            groups[group].append(function)
    print(f"{'':48} {'functions':>9} {'ran':>6} {'share':>6} {'code':>6} {'unused':>6}")
    for group in sorted(groups):
        entries = [f for f in groups[group] if f["referenced"]]
        unused = len(groups[group]) - len(entries)
        if not entries:
            print(f"{group:48} {0:9} {'':20} {unused:6}")
            continue
        ran = [f for f in entries if f["scenarios"]]
        size = sum(f["size"] for f in entries) or 1
        print(f"{group:48} {len(entries):9} {len(ran):6} {len(ran) / len(entries):6.0%} "
              f"{sum(f['size'] for f in ran) / size:6.0%} {unused:6}")


def print_scenarios(result: dict) -> None:
    """Functions per scenario, and how many of them no other scenario runs."""
    total: dict[str, int] = defaultdict(int)
    only: dict[str, int] = defaultdict(int)
    for function in result["functions"]:
        for scenario in function["scenarios"]:
            total[scenario] += 1
        if len(function["scenarios"]) == 1:
            only[function["scenarios"][0]] += 1
    print(f"{'':48} {'functions':>9} {'only here':>9}")
    for scenario in result["scenarios"]:
        print(f"{scenario:48} {total[scenario]:9} {only[scenario]:9}")


def report(depth: int, missing: str | None, scenarios: bool, cached: bool) -> int:
    if cached and RESULT_PATH.is_file():
        result = json.loads(RESULT_PATH.read_text(encoding="utf-8"))
    else:
        result = collect()
        RESULT_PATH.write_text(json.dumps(result, indent=1), encoding="utf-8")
    functions = result["functions"]
    if missing is not None:
        for f in functions:
            if not f["scenarios"] and f["file"].lower().startswith(missing.lower()):
                mark = "" if f["referenced"] else "  (nothing refers to it)"
                print(f"{f['file']}:{f['line']}: {f['name']} [{f['size']} bytes]{mark}")
        return 0
    if scenarios:
        print_scenarios(result)
        return 0
    print_shares(functions, lambda f: f["modules"])
    print()
    print_shares(functions, lambda f: [folder_of(f["file"], depth)])
    print()
    print_shares(functions, lambda f: ["all"])
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="coverage", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    p_build = commands.add_parser("build", help="Compile the coverage build.")
    p_build.add_argument("--jobs", type=int, default=2, help="Projects and compilers per project at a time (default 2).")
    p_run = commands.add_parser("run", help="Run passes or scenarios with the coverage build.")
    p_run.add_argument("names", nargs="+", help="Pass names (full, menus_mp, ...) or scenario names.")
    p_run.add_argument("--lock-wait", type=float, default=None, metavar="MINUTES", help="As for fl_probe.")
    p_report = commands.add_parser("report", help="Print the shares and write build/coverage.json.")
    p_report.add_argument("--depth", type=int, default=5, help="Folder levels of the table (default 5).")
    p_report.add_argument("--missing", nargs="?", const="", default=None, metavar="FOLDER",
                          help="List the functions that no scenario ran.")
    p_report.add_argument("--scenarios", action="store_true", help="List the scenarios.")
    p_report.add_argument("--cached", action="store_true", help="Use build/coverage.json of the last report.")
    args = parser.parse_args(argv)
    if args.command == "build":
        return build(args.jobs)
    if args.command == "run":
        if args.lock_wait is not None:
            fl_probe.LOCK_WAIT_SECONDS = args.lock_wait * 60
        return run(args.names)
    return report(args.depth, args.missing, args.scenarios, args.cached)
