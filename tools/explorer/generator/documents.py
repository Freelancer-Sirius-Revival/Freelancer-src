"""Repository documentation bundled alongside the Explorer's guides and systems."""

import html
import json
import re
import shutil
from pathlib import Path


# These are linked from the docs but live outside docs/ in the repository.
RELATED_FILES = ("README.md", "CREDITS.md", "LICENSE", "tools/explorer/README.md",
                 "tools/harnesses/README.md", "plugins/flhook/README.md", "bin/decomp_extended.ini")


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


def search_sections(markdown: str) -> list[tuple[str, str]]:
    """Keep Markdown headings for the Explorer's anchor builder and plain text for snippets."""
    sections = []
    heading = ""
    lines = []
    fence = ""
    for line in markdown.splitlines():
        if fence:
            if line.strip().startswith(fence) and not line.strip().strip(fence[0]):
                fence = ""
            else:
                lines.append(line.strip())
            continue
        if start := re.match(r"^ {0,3}(`{3,}|~{3,})", line):
            fence = start[1]
            continue
        if title := re.match(r"^ {0,3}#{1,6}\s+(.+?)\s*$", line):
            sections.append((heading, "\n".join(lines)))
            heading = re.sub(r"\s+#+$", "", title[1])
            lines = []
            continue
        line = re.sub(r"^ {0,3}> ?", "", line)
        if not line or re.fullmatch(r"[ |:\-]+", line):
            continue
        line = re.sub(r"!?\[([^\]]+)\]\([^)]*\)", r"\1", line)
        line = re.sub(r"\[\[([^\]]+)\]\]", r"\1", line)
        text = html.unescape(line.replace("`", "").replace("**", "").replace("|", " "))
        lines.append(" ".join(text.split()))
    sections.append((heading, "\n".join(lines)))
    return sections


def write_documents(root: Path, data: Path, *, only_if_changed: bool = False) -> int:
    """Copy the reference pages without duplicating architecture guides or atlas entries."""
    folder = data / "documents"
    index = folder / "index.json"
    search = folder / "search.json"
    guide_index = data / "guides" / "index.json"
    guides = json.loads(guide_index.read_text(encoding="utf-8"))["guides"] if guide_index.is_file() else []
    guide_files = [guide_index.with_name(g["slug"] + ".json") for g in guides]
    files = document_files(root)
    paths = [p.relative_to(root).as_posix() for p in files]
    if only_if_changed and index.is_file() and search.is_file():
        built = index.stat().st_mtime_ns
        if (all(p.stat().st_mtime_ns <= built for p in [*files, *guide_files])
                and (not guide_index.exists() or guide_index.stat().st_mtime_ns <= built)
                and json.loads(index.read_text(encoding="utf-8"))["files"] == paths):
            return 0

    folder.mkdir(parents=True, exist_ok=True)
    pages = []
    size = 0
    written = {index, search}
    searchable = []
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
        searchable.append({"kind": "doc", "target": name, "title": title, "sections": search_sections(content)})
        page = target.with_name(target.name + ".json")
        page.write_text(json.dumps({"title": title, "content": content}, ensure_ascii=False), encoding="utf-8")
        written.add(page)
        size += page.stat().st_size

    # Read the same generated blocks the guide viewer renders, without indexing diagram
    # syntax, front matter or embedded C++ source a second time.
    for path in guide_files:
        guide = json.loads(path.read_text(encoding="utf-8"))
        parts = [guide["summary"], ", ".join(guide.get("tags", []))]
        for block in guide["blocks"]:
            if block["type"] == "markdown":
                parts.append(block["content"])
            elif block.get("caption"):
                parts.append(block["caption"])
        searchable.append({"kind": "guide", "target": guide["slug"], "title": guide["title"],
                           "sections": search_sections("\n\n".join(parts))})
    search.write_text(json.dumps(searchable, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    size += search.stat().st_size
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
