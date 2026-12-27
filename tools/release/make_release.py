r"""Builds the release archive of the decomp from the manifest in this folder.

    python -I tools/release/make_release.py --version 1.2.1 --out <folder> [--dry-run]

The manifest (tools/release/manifest.txt) names every file of the archive: one line per file, the
source path relative to the repository root and the path in the archive. A file that is not in
the manifest is never packed; a manifest entry whose source is missing is an error.

Checks before packing:
  - the version in src/include/Decomp/DecompVersion.h equals --version (error);
  - every picture that a packed document shows is packed too (error);
  - every file that a packed document links to exists (error). In the archive, a link to a file
    that is not packed opens the file on GitHub;
  - no source is taken from bin_debug\ or binasan\, and no packed program imports a debug C
    runtime (error);
  - every packed program was linked into bin\, the Release output folder, as the symbols path
    it names shows (warning);
  - uncommitted or untracked changes under src\ and changed tracked files in bin\ (warning);
  - a packed program older than a source file of its project or of src\include, or programs
    from builds more than an hour apart (warning);
  - the libraries the packed programs import that the archive does not hold (listed).

Output: freelancer-decomp-<version>-win32.zip and SHA256SUMS.txt. The archive holds the files in
the order of their archive paths, each with the time of the HEAD commit, fixed attributes and no
extra fields, so two runs on the same tree with the same Python give the same bytes. The archive
comment names the version and the commit.

Exit code 0: archive written (or dry run without errors); 1: errors, nothing written.
"""
import argparse
import hashlib
import io
import os
import posixpath
import re
import struct
import subprocess
import sys
import time
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.join(HERE, "manifest.txt")
VERSION_HEADER = os.path.join(ROOT, "src", "include", "Decomp", "DecompVersion.h")
REPOSITORY_FILES = "https://github.com/chaosgrid/Freelancer-Decomp/blob/master/"
SOURCE_EXTENSIONS = (".cpp", ".c", ".h", ".inc", ".rc", ".def", ".vcxproj", ".props", ".targets", ".mc")
DEBUG_RUNTIMES = ("vcruntime140d.dll", "msvcp140d.dll", "ucrtbased.dll", "mfc140d.dll", "mfc140ud.dll",
                  "vcruntime140_1d.dll", "concrt140d.dll")
VC_RUNTIME = ("vcruntime140.dll", "msvcp140.dll", "mfc140.dll", "mfc140u.dll", "vcruntime140_1.dll",
              "concrt140.dll")


class Report:
    def __init__(self):
        self.errors = []
        self.warnings = []

    def error(self, text):
        self.errors.append(text)

    def warn(self, text):
        self.warnings.append(text)


def git(*args):
    p = subprocess.run(["git", "-C", ROOT] + list(args), capture_output=True, text=True, errors="replace")
    return p.returncode, p.stdout


# ---------------------------------------------------------------- manifest

def read_manifest(report):
    """[(source, archive path, line number)]"""
    entries = []
    with open(MANIFEST, encoding="utf-8") as f:
        for number, raw in enumerate(f, 1):
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) != 2:
                report.error("manifest line %d: expected <source> <archive path>: %r" % (number, raw.strip()))
                continue
            entries.append((parts[0], parts[1], number))
    return entries


def check_entries(entries, report):
    seen = {}
    for source, target, number in entries:
        full = os.path.normpath(os.path.join(ROOT, source))
        if not full.startswith(ROOT + os.sep):
            report.error("manifest line %d: %s lies outside the repository" % (number, source))
        elif not os.path.isfile(full):
            report.error("manifest line %d: %s is missing" % (number, source))
        top = source.replace("\\", "/").split("/")[0].lower()
        if top in ("bin_debug", "binasan"):
            report.error("manifest line %d: %s comes from a Debug output folder" % (number, source))
        if target.startswith("/") or ".." in target.split("/") or "\\" in target:
            report.error("manifest line %d: archive path %r must be relative with forward slashes" % (number, target))
        key = target.lower()
        if key in seen:
            report.error("manifest lines %d and %d: both write %s" % (seen[key], number, target))
        seen[key] = number


def check_pictures(entries, report):
    targets = {target.lower() for _, target, _ in entries}
    for source, target, _ in entries:
        path = os.path.join(ROOT, source)
        if not target.lower().endswith(".md") or not os.path.isfile(path):
            continue
        text = open(path, encoding="utf-8").read()
        for link in re.findall(r"!\[[^\]]*\]\(([^)\s]+)\)|<img[^>]*\ssrc=\"([^\"]+)\"", text):
            link = link[0] or link[1]
            if "://" in link:
                continue
            picture = posixpath.normpath(posixpath.join(posixpath.dirname(target), link))
            if picture.lower() not in targets:
                report.error("%s shows %s, which is not in the manifest" % (target, picture))


# ---------------------------------------------------------------- links

def packed_document(source, target, targets, report):
    """The bytes of a Markdown page with its links changed for the archive.

    targets: {source path: archive path} of all packed files.
    """
    def change(match):
        link, hash_sign, section = match[2].partition("#")
        if not link or re.match(r"[a-z][\w+.-]*:", link, re.I):
            return match[0]
        path = posixpath.normpath(posixpath.join(posixpath.dirname(source), link))
        if not os.path.exists(os.path.join(ROOT, path)):
            report.error("%s links to %s, which does not exist" % (source, path))
        if path in targets:
            link = posixpath.relpath(targets[path], posixpath.dirname(target) or ".")
        else:
            link = REPOSITORY_FILES + path
        return match[1] + link + hash_sign + section + ")"

    with open(os.path.join(ROOT, source), "rb") as f:
        text = f.read().decode("utf-8")
    return re.sub(r"(\]\()([^)\s]+)\)", change, text).encode("utf-8")


def packed_documents(entries, report):
    """{archive path: bytes} of the Markdown pages."""
    targets = {source: target for source, target, _ in entries}
    return {target: packed_document(source, target, targets, report)
            for source, target, _ in entries
            if target.lower().endswith(".md") and os.path.isfile(os.path.join(ROOT, source))}


# ---------------------------------------------------------------- PE headers

def pe_info(path):
    """(imports, pdb path) of a PE file, or None when it is not one."""
    d = open(path, "rb").read()
    if d[:2] != b"MZ":
        return None
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        return None
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsize = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    ddoff = opt + (112 if struct.unpack_from("<H", d, opt)[0] == 0x20B else 96)
    dirs = [struct.unpack_from("<II", d, ddoff + 8 * i) for i in range(16)]
    sections = []
    for i in range(nsec):
        _, vsize, va, rawsize, rawptr = struct.unpack_from("<8sIIII", d, opt + optsize + 40 * i)
        sections.append((va, max(vsize, rawsize), rawptr))

    def off(rva):
        for va, size, rawptr in sections:
            if va <= rva < va + size:
                return rawptr + rva - va
        return None

    def cstr(o):
        return d[o:d.index(b"\0", o)].decode("latin1")

    imports = []
    if dirs[1][0]:
        o = off(dirs[1][0])
        while o is not None:
            name = struct.unpack_from("<I", d, o + 12)[0]
            if name == 0:
                break
            imports.append(cstr(off(name)))
            o += 20
    pdb = None
    if dirs[6][0]:
        o = off(dirs[6][0])
        for i in range(dirs[6][1] // 28):
            typ = struct.unpack_from("<I", d, o + 28 * i + 12)[0]
            ptr = struct.unpack_from("<I", d, o + 28 * i + 24)[0]
            if typ == 2 and d[ptr:ptr + 4] == b"RSDS":
                pdb = cstr(ptr + 24)
    return imports, pdb


# ---------------------------------------------------------------- checks

def check_version(version, report):
    text = open(VERSION_HEADER, encoding="utf-8").read()
    major = re.search(r"MAJOR\s*=\s*(\d+)", text)
    minor = re.search(r"MINOR\s*=\s*(\d+)", text)
    patch = re.search(r"PATCH\s*=\s*(\d+)", text)
    if not (major and minor and patch):
        report.error("DecompVersion.h: MAJOR, MINOR or PATCH not found")
        return
    found = "%s.%s" % (major.group(1), minor.group(1))
    if patch.group(1) != "0":
        found += "." + patch.group(1)
    if found != version:
        report.error("--version %s, but DecompVersion.h says %s" % (version, found))


def check_tree(entries, report):
    rc, out = git("status", "--porcelain", "--", "src")
    if rc != 0:
        report.warn("git status failed; uncommitted source changes not checked")
    else:
        lines = [l for l in out.splitlines() if l.strip()]
        if lines:
            report.warn("%d uncommitted or untracked paths under src\\ (the build may not be the commit's): %s" % (
                len(lines), ", ".join(l[3:] for l in lines[:8]) + (" ..." if len(lines) > 8 else "")))
    rc, out = git("status", "--porcelain", "--", "bin")
    changed = [l[3:] for l in out.splitlines() if l.strip() and not l.startswith("??")]
    packed = {source.replace("\\", "/") for source, _, _ in entries}
    for path in changed:
        if path in packed:
            report.warn("%s differs from the commit and is packed as it is" % path)


def project_sources():
    """{output file name (lower case): project folder}"""
    sln = open(os.path.join(ROOT, "src", "Freelancer.sln"), encoding="utf-8", errors="replace").read()
    out = {}
    for name, rel in re.findall(r'= "([^"]+)", "([^"]+\.vcxproj)"', sln):
        proj = os.path.join(ROOT, "src", rel)
        text = open(proj, encoding="utf-8", errors="replace").read()
        target = (re.findall(r"<TargetName[^>]*>([^<]+)<", text) or [name])[0]
        kind = (re.findall(r"<ConfigurationType>([^<]+)<", text) or [""])[0]
        ext = {"Application": ".exe", "DynamicLibrary": ".dll"}.get(kind)
        if ext:
            out[(target + ext).lower()] = os.path.dirname(proj)
    return out


def newest_source(folder, cache):
    if folder in cache:
        return cache[folder]
    newest = (0.0, None)
    for dirpath, dirnames, filenames in os.walk(folder):
        dirnames[:] = [x for x in dirnames if x.lower() not in ("obj", ".vs")]
        for fn in filenames:
            if fn.lower().endswith(SOURCE_EXTENSIONS):
                p = os.path.join(dirpath, fn)
                t = os.path.getmtime(p)
                if t > newest[0]:
                    newest = (t, p)
    cache[folder] = newest
    return newest


def check_binaries(entries, report):
    projects = project_sources()
    cache = {}
    include = newest_source(os.path.join(ROOT, "src", "include"), cache)
    packed_names = {os.path.basename(target).lower() for _, target, _ in entries}
    external = {}
    older_than_include = []
    built_times = []
    bin_dir = os.path.normcase(os.path.join(ROOT, "bin"))
    for source, target, number in entries:
        full = os.path.join(ROOT, source)
        if not os.path.isfile(full) or not full.lower().endswith((".exe", ".dll")):
            continue
        info = pe_info(full)
        if info is None:
            report.error("%s is not a PE file" % source)
            continue
        imports, pdb = info
        for name in imports:
            low = name.lower()
            if low in DEBUG_RUNTIMES:
                report.error("%s imports the debug runtime %s: not a Release build" % (source, name))
            elif low not in packed_names:
                external.setdefault(low, set()).add(os.path.basename(source))
        fn = os.path.basename(source).lower()
        if fn in projects:
            if pdb is None:
                report.warn("%s names no symbols file" % source)
            elif os.path.normcase(os.path.dirname(pdb)) != bin_dir:
                report.warn("%s was linked with its symbols in %s, not in bin\\" % (source, os.path.dirname(pdb)))
            built = os.path.getmtime(full)
            built_times.append((built, source))
            when, path = newest_source(projects[fn], cache)
            if path and when > built:
                report.warn("%s is older than its source %s" % (source, os.path.relpath(path, ROOT)))
            elif include[1] and include[0] > built:
                older_than_include.append(os.path.basename(source))
    if older_than_include:
        report.warn("%d programs are older than %s (rebuild if they include it): %s" % (
            len(older_than_include), os.path.relpath(include[1], ROOT), ", ".join(older_than_include)))
    if built_times:
        built_times.sort()
        spread = built_times[-1][0] - built_times[0][0]
        if spread > 3600:
            report.warn("the programs come from more than one build: %s is %.1f hours older than %s" % (
                built_times[0][1], spread / 3600, built_times[-1][1]))
    return external


# ---------------------------------------------------------------- archive

def commit_info():
    rc, out = git("log", "-1", "--format=%H %ct")
    if rc != 0 or not out.strip():
        return "unknown", int(os.environ.get("SOURCE_DATE_EPOCH", "315532800"))
    commit, stamp = out.split()
    return commit, int(stamp)


def build_zip(files, documents, stamp, comment):
    """files: [(archive path, source path)], documents: {archive path: bytes} -> zip bytes."""
    date_time = time.gmtime(max(stamp, 315532800))[:6]
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for target, source in sorted(files, key=lambda x: x[0].lower()):
            info = zipfile.ZipInfo(target, date_time=date_time)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 0
            info.external_attr = 0x20  # FILE_ATTRIBUTE_ARCHIVE
            data = documents.get(target)
            if data is None:
                with open(os.path.join(ROOT, source), "rb") as f:
                    data = f.read()
            z.writestr(info, data, compresslevel=9)
        z.comment = comment.encode("ascii")
    return buffer.getvalue()


def main():
    ap = argparse.ArgumentParser(description="Build the release archive from tools/release/manifest.txt.")
    ap.add_argument("--version", required=True, help="the version, as in DecompVersion.h (e.g. 1.2.1, or 1.3 for 1.3.0)")
    ap.add_argument("--out", required=True, help="the folder the archive is written to")
    ap.add_argument("--dry-run", action="store_true", help="check and list, write nothing")
    args = ap.parse_args()

    report = Report()
    entries = read_manifest(report)
    check_entries(entries, report)
    check_pictures(entries, report)
    documents = packed_documents(entries, report)
    check_version(args.version, report)
    check_tree(entries, report)
    external = check_binaries(entries, report)
    commit, stamp = commit_info()

    archive = "freelancer-decomp-%s-win32.zip" % args.version
    files = [(target, source) for source, target, _ in entries]

    total = 0
    print("%s (%d files):" % (archive, len(files)))
    for target, source in sorted(files, key=lambda x: x[0].lower()):
        full = os.path.join(ROOT, source)
        size = os.path.getsize(full) if os.path.isfile(full) else 0
        total += size
        print("  %10d  %-58s <- %s" % (size, target, source))
    print("  %10d  bytes before compression" % total)

    vc = sorted(n for n in external if n in VC_RUNTIME)
    system = sorted(n for n in external if n not in VC_RUNTIME and not n.startswith("api-ms-win-crt"))
    print("imports not in the archive: Visual C++ runtime %s; Windows %s; plus the api-ms-win-crt set" % (
        ", ".join(vc) or "-", ", ".join(system) or "-"))
    print("commit %s" % commit)
    for w in report.warnings:
        print("WARNING: " + w)
    for e in report.errors:
        print("ERROR: " + e)
    if report.errors:
        print("%d errors: nothing written" % len(report.errors))
        return 1
    if args.dry_run:
        print("dry run: nothing written")
        return 0

    os.makedirs(args.out, exist_ok=True)
    comment = "Freelancer Decomp %s, commit %s" % (args.version, commit)
    data = build_zip(files, documents, stamp, comment)
    path = os.path.join(args.out, archive)
    with open(path, "wb") as f:
        f.write(data)
    digest = hashlib.sha256(data).hexdigest()
    print("wrote %s: %d bytes, %d files, sha256 %s" % (path, len(data), len(files), digest))
    with open(os.path.join(args.out, "SHA256SUMS.txt"), "w", encoding="ascii", newline="\n") as f:
        f.write("%s *%s\n" % (digest, archive))
    print("wrote %s" % os.path.join(args.out, "SHA256SUMS.txt"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
