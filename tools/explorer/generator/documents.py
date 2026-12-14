"""Repository documentation bundled alongside the Explorer's guides and systems."""

import json
import re
import shutil
from pathlib import Path


# These are linked from the docs but live outside docs/ in the repository.
RELATED_FILES = ("README.md", "CREDITS.md", "LICENSE", "tools/explorer/README.md",
                 "tools/harnesses/README.md", "bin/decomp_extended.ini")


# Disambiguate bundled files whose inferred title collides with a curated doc or view.
TITLE_OVERRIDES = {
    "bin/decomp_extended.ini": "decomp_extended.ini (template)",
    "docs/architecture/README.md": "Architecture guides (authoring reference)",
}


def document_files(root: Path) -> list[Path]:
    resolved = root.resolve()
    docs = root / "docs"
    pages = [*docs.glob("*.md"), *docs.glob("ini/*.md"), *docs.glob("re/*.md"),
             docs / "architecture/README.md", *(root / name for name in RELATED_FILES)]
    media = (p for p in (docs / "media").rglob("*")
             if p.suffix.lower() in {".png", ".jpg", ".jpeg", ".gif", ".webp"})
    return sorted(p for p in [*pages, *media] if p.is_file() and p.resolve().is_relative_to(resolved))


def write_documents(root: Path, data: Path, *, only_if_changed: bool = False) -> int:
    """Copy the reference pages without duplicating architecture guides or atlas entries."""
    folder = data / "documents"
    index = folder / "index.json"
    files = document_files(root)
    paths = [p.relative_to(root).as_posix() for p in files]
    if only_if_changed and index.is_file():
        built = index.stat().st_mtime_ns
        if (all(p.stat().st_mtime_ns <= built for p in files)
                and json.loads(index.read_text(encoding="utf-8"))["files"] == paths):
            return 0

    folder.mkdir(parents=True, exist_ok=True)
    pages = []
    size = 0
    written = {index}
    for path, name in zip(files, paths):
        target = folder / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if name.startswith("docs/media/"):
            shutil.copy2(path, target)
            written.add(target)
            size += path.stat().st_size
            continue

        content = path.read_text(encoding="utf-8-sig").lstrip("\ufeff")
        if path.suffix == ".md":
            heading = re.match(r"^# ([^\n]+)\n", content)
            title = heading[1].replace("`", "") if heading else path.stem
            if heading:
                content = content[heading.end():].lstrip("\n")
        else:
            title = path.name
            content = "```\n" + content + "\n```"
        title = TITLE_OVERRIDES.get(name, title)
        pages.append({"sourcePath": name, "title": title})
        page = target.with_name(target.name + ".json")
        page.write_text(json.dumps({"title": title, "content": content}, ensure_ascii=False), encoding="utf-8")
        written.add(page)
        size += page.stat().st_size

    index.write_text(json.dumps({"pages": pages, "files": paths}, ensure_ascii=False), encoding="utf-8")
    for stale in sorted(folder.rglob("*"), reverse=True):
        if stale.is_file() and stale not in written:
            stale.unlink()
        elif stale.is_dir():
            try:
                stale.rmdir()
            except OSError:
                pass
    return size + index.stat().st_size
