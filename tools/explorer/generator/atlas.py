"""Atlas content: subject pages, trails, family trees and module introductions under docs/atlas/.

Every file is Markdown with front matter, in the style of the guides. The parser resolves each
symbol, file, line range, guide, icon and INI section the content names against the extracted
code model; a name that no longer resolves is reported with the content file and its line.

Layout of docs/atlas/:
  subjects/<slug>.md   one subject of the game: intro, "Entry points", "Modules", "Data files"
  trails/<slug>.md     a walk along a run-time path: one "##" heading per step, one excerpt each
  trees/<slug>.md      a class family tree: root class in the front matter, one note per class
  modules/<Module>.md  the "entry points" text of a module page: intro and "Entry points"
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

from . import SCHEMA_VERSION
from .bug_notes import bug_note_error
from .guides import (
    DIRECTIVE_CLOSE_RE,
    EXCERPT_OPEN_RE,
    INLINE_REF_RE,
    AnchorResolver,
    ValidationError,
    _extract_excerpt_lines,
    _parse_front_matter,
)

# Longest excerpt a trail step may show; a step points at one place, not at a whole function.
MAX_TRAIL_EXCERPT_LINES = 40
MIN_TRAIL_STEPS = 3
CLASS_KINDS = {"class", "struct", "class_template", "union"}

LIST_ITEM_RE = re.compile(r"^-\s+\[\[([^\[\]]+)\]\](?:\s+\(([a-z0-9-]+)\))?\s*:\s*(.+?)\s*$")
PLACE_ITEM_RE = re.compile(r"^-\s+([A-Za-z0-9_]+)\s*:\s*(.+?)\s*$")
DATA_ITEM_RE = re.compile(r"^-\s+(\S+)((?:\s+\[[^\]]+\])*)\s*:\s*(.+?)\s*$")
SECTION_TOKEN_RE = re.compile(r"\[([^\]]+)\]")
HEADING_RE = re.compile(r"^##\s+(.+?)\s*$")
SLUG_RE = re.compile(r"^[a-z0-9]+(?:-[a-z0-9]+)*$")


@dataclass
class AtlasContext:
    """What content is checked against: the code model, guides, icons and INI sections."""

    repo_root: Path
    resolver: AnchorResolver
    modules: set[str]
    guide_titles: dict[str, str]
    icons: set[str]
    ini_sections: dict[str, str]  # lower-case section name -> ini index id
    errors: list[ValidationError] = field(default_factory=list)
    warnings: list[ValidationError] = field(default_factory=list)

    def error(self, rel: str, line: int, directive: str, message: str) -> None:
        self.errors.append(ValidationError(rel, line, directive, message))

    def warn(self, rel: str, line: int, directive: str, message: str) -> None:
        self.warnings.append(ValidationError(rel, line, directive, message))


def icon_names(icons_dir: Path) -> set[str]:
    """Names of the icons the web interface ships (web/src/icons/<name>.svg)."""
    return {p.stem for p in icons_dir.glob("*.svg")} if icons_dir.is_dir() else set()


def ini_section_ids(ini_index: dict | None) -> dict[str, str]:
    result: dict[str, str] = {}
    for item in (ini_index or {}).get("items", []):
        if item.get("kind") == "section":
            name = item["name"].strip("[]").lower()
            result[name] = item["id"]
    return result


def _read_lines(path: Path) -> list[str]:
    return path.read_text(encoding="utf-8", errors="replace").splitlines()


def _link_inline(ctx: AtlasContext, rel: str, line_no: int, text: str, linked: set[str]) -> str:
    """Resolve [[target]] and [[target|label]] references in a line of prose into Markdown links."""

    def repl(m: re.Match) -> str:
        inner = m.group(1)
        if "|" in inner:
            raw_target, label = (part.strip() for part in inner.split("|", 1))
        else:
            raw_target = label = inner.strip()
        kind, target, err = ctx.resolver.resolve(raw_target)
        if err or not target:
            ctx.error(rel, line_no, f"inline:{raw_target}", err or "unresolved")
            return m.group(0)
        if kind == "symbol":
            linked.add(target)
            return f"[`{label}`](#/symbol/{target})"
        return f"[`{label}`](#/file/{target})"

    return INLINE_REF_RE.sub(repl, text)


def _ref_entry(ctx: AtlasContext, rel: str, line_no: int, raw: str, directive: str) -> dict | None:
    """A symbol or file named by a list item, with what the page needs to show and link it."""
    kind, target, err = ctx.resolver.resolve(raw.strip())
    if err or not target:
        ctx.error(rel, line_no, directive, err or f"unresolved '{raw}'")
        return None
    if kind == "file":
        return {"kind": "file", "target": target, "name": Path(target).name, "module": "", "symbolKind": "file"}
    sym = ctx.resolver.symbols[target]
    return {
        "kind": "symbol",
        "target": target,
        "name": sym["qualifiedName"],
        "module": sym["module"],
        "symbolKind": sym["kind"],
    }


def _split_sections(body_lines: list[str], body_start: int) -> tuple[list[tuple[int, str]], list[tuple[str, int, list[tuple[int, str]]]]]:
    """Split a body into the lines before the first '##' heading and the '##' sections."""
    intro: list[tuple[int, str]] = []
    sections: list[tuple[str, int, list[tuple[int, str]]]] = []
    for idx, raw in enumerate(body_lines):
        line_no = body_start + idx
        hm = HEADING_RE.match(raw)
        if hm:
            sections.append((hm.group(1), line_no, []))
        elif sections:
            sections[-1][2].append((line_no, raw))
        else:
            intro.append((line_no, raw))
    return intro, sections


def _prose(ctx: AtlasContext, rel: str, lines: list[tuple[int, str]], linked: set[str]) -> str:
    for ln, raw in lines:
        if note_error := bug_note_error(ctx.repo_root, raw):
            ctx.error(rel, ln, "bug note", note_error)
    out = [_link_inline(ctx, rel, ln, raw, linked) for ln, raw in lines]
    return "\n".join(out).strip("\n")


def _check_icon(ctx: AtlasContext, rel: str, line: int, icon: str | None, required: bool = True) -> str | None:
    if not icon:
        if required:
            ctx.error(rel, line, "front-matter:icon", "missing icon")
        return None
    if icon not in ctx.icons:
        ctx.error(rel, line, "icon", f"unknown icon '{icon}' (known: {', '.join(sorted(ctx.icons))})")
        return None
    return icon


def _ref_list(
    ctx: AtlasContext, rel: str, lines: list[tuple[int, str]], directive: str, linked: set[str]
) -> list[dict]:
    """Items '- [[Target]] (icon): note' of a list section."""
    items: list[dict] = []
    for ln, raw in lines:
        text = raw.strip()
        if not text:
            continue
        m = LIST_ITEM_RE.match(text)
        if not m:
            ctx.error(rel, ln, directive, f"expected '- [[Symbol or file]]: note', got '{text}'")
            continue
        entry = _ref_entry(ctx, rel, ln, m.group(1), directive)
        if entry is None:
            continue
        if m.group(2):
            entry["icon"] = _check_icon(ctx, rel, ln, m.group(2))
        if entry["kind"] == "symbol":
            linked.add(entry["target"])
        entry["note"] = _link_inline(ctx, rel, ln, m.group(3), linked)
        entry["line"] = ln
        items.append(entry)
    return items


def _slug_of(path: Path) -> str:
    return path.stem


def parse_subject(ctx: AtlasContext, path: Path) -> dict | None:
    rel = path.relative_to(ctx.repo_root).as_posix()
    meta, body, body_start, fm_errors = _parse_front_matter(path.read_text(encoding="utf-8"), rel, ("title", "summary", "icon"))
    ctx.errors.extend(fm_errors)
    slug = _slug_of(path)
    if not SLUG_RE.match(slug):
        ctx.error(rel, 1, "slug", f"file name '{slug}' must be lower-case words joined by '-'")
    icon = _check_icon(ctx, rel, 1, meta.get("icon"))
    linked: set[str] = set()
    intro_lines, sections = _split_sections(body.splitlines(), body_start)
    intro = _prose(ctx, rel, intro_lines, linked)
    if not intro:
        ctx.error(rel, body_start, "intro", "a subject needs two or three sentences before its first section")

    start_here: list[dict] = []
    places: list[dict] = []
    data_files: list[dict] = []
    seen: set[str] = set()
    for title, line_no, lines in sections:
        # Accept the original subject headings in local guides.
        key = {"start here": "entry points", "where it lives": "modules"}.get(title.lower(), title.lower())
        seen.add(key)
        if key == "entry points":
            start_here = _ref_list(ctx, rel, lines, "start-here", linked)
        elif key == "modules":
            for ln, raw in lines:
                text = raw.strip()
                if not text:
                    continue
                m = PLACE_ITEM_RE.match(text)
                if not m:
                    ctx.error(rel, ln, "where-it-lives", f"expected '- Module: text', got '{text}'")
                    continue
                if m.group(1) not in ctx.modules:
                    ctx.error(rel, ln, "where-it-lives", f"unknown module '{m.group(1)}'")
                    continue
                places.append({"module": m.group(1), "text": _link_inline(ctx, rel, ln, m.group(2), linked)})
        elif key == "data files":
            for ln, raw in lines:
                text = raw.strip()
                if not text:
                    continue
                m = DATA_ITEM_RE.match(text)
                if not m:
                    ctx.error(rel, ln, "data-files", f"expected '- PATH [Section]...: text', got '{text}'")
                    continue
                sections_out = []
                for sec in SECTION_TOKEN_RE.findall(m.group(2) or ""):
                    sec_id = ctx.ini_sections.get(sec.lower())
                    if not sec_id:
                        ctx.error(rel, ln, "data-files", f"INI section '[{sec}]' is not read anywhere in the code model")
                        continue
                    sections_out.append({"name": sec, "id": sec_id})
                data_files.append(
                    {"path": m.group(1), "sections": sections_out, "text": _link_inline(ctx, rel, ln, m.group(3), linked)}
                )
        else:
            ctx.error(rel, line_no, "section", f"unknown section '{title}' (allowed: Entry points, Modules, Data files)")
    if "entry points" not in seen or not start_here:
        ctx.error(rel, body_start, "start-here", "a subject needs an 'Entry points' list")
    elif not 5 <= len(start_here) <= 10:
        ctx.error(rel, body_start, "start-here", f"'Entry points' lists {len(start_here)} entries; 5 to 10 are expected")

    guides = []
    for g in meta.get("guides", []) or []:
        if g not in ctx.guide_titles:
            ctx.error(rel, 1, "front-matter:guides", f"unknown guide slug '{g}'")
        else:
            guides.append({"slug": g, "title": ctx.guide_titles[g]})

    try:
        order = int(meta.get("order", 100))
    except ValueError:
        ctx.error(rel, 1, "front-matter:order", "order must be a number")
        order = 100

    return {
        "schemaVersion": SCHEMA_VERSION,
        "slug": slug,
        "sourcePath": rel,
        "title": meta.get("title", slug),
        "summary": meta.get("summary", ""),
        "icon": icon,
        "order": order,
        "intro": intro,
        "startHere": start_here,
        "places": places,
        "dataFiles": data_files,
        "guides": guides,
        "trails": [],
        "trees": [],
        "linkedSymbols": sorted(linked),
    }


def parse_trail(ctx: AtlasContext, path: Path) -> dict | None:
    rel = path.relative_to(ctx.repo_root).as_posix()
    meta, body, body_start, fm_errors = _parse_front_matter(
        path.read_text(encoding="utf-8"), rel, ("title", "summary", "icon", "subjects")
    )
    ctx.errors.extend(fm_errors)
    slug = _slug_of(path)
    if not SLUG_RE.match(slug):
        ctx.error(rel, 1, "slug", f"file name '{slug}' must be lower-case words joined by '-'")
    icon = _check_icon(ctx, rel, 1, meta.get("icon"))
    linked: set[str] = set()
    intro_lines, sections = _split_sections(body.splitlines(), body_start)
    intro = _prose(ctx, rel, intro_lines, linked)

    steps: list[dict] = []
    for title, line_no, lines in sections:
        text_lines: list[tuple[int, str]] = []
        excerpt: dict | None = None
        excerpt_count = 0
        i = 0
        while i < len(lines):
            ln, raw = lines[i]
            em = EXCERPT_OPEN_RE.match(raw)
            if not em:
                text_lines.append((ln, raw))
                i += 1
                continue
            excerpt_count += 1
            anchor = em.group(1).strip()
            opts: dict[str, str] = {}
            i += 1
            while i < len(lines) and not DIRECTIVE_CLOSE_RE.match(lines[i][1]):
                opt = lines[i][1].strip()
                if opt and ":" in opt:
                    k, v = opt.split(":", 1)
                    opts[k.strip().lower()] = v.strip()
                i += 1
            if i >= len(lines):
                ctx.error(rel, ln, f"excerpt:{anchor}", "unterminated :::excerpt block")
            i += 1
            exc, err = _extract_excerpt_lines(ctx.repo_root, ctx.resolver, anchor, opts.get("from"), opts.get("to"))
            if err or exc is None:
                ctx.error(rel, ln, f"excerpt:{anchor}", err or "failed to resolve excerpt")
                continue
            count = exc["endLine"] - exc["startLine"] + 1
            if count > MAX_TRAIL_EXCERPT_LINES:
                ctx.error(
                    rel, ln, f"excerpt:{anchor}",
                    f"excerpt covers {count} lines ({exc['file']}:{exc['startLine']}-{exc['endLine']}); "
                    f"a trail step shows at most {MAX_TRAIL_EXCERPT_LINES}",
                )
                continue
            if exc["symbolId"]:
                linked.add(exc["symbolId"])
            excerpt = exc
        if excerpt_count != 1:
            ctx.error(rel, line_no, "step", f"step '{title}' has {excerpt_count} excerpts; a step has exactly one")
        text = _prose(ctx, rel, text_lines, linked)
        if not text:
            ctx.error(rel, line_no, "step", f"step '{title}' has no text")
        if INLINE_REF_RE.search(title):
            ctx.error(rel, line_no, "step", f"step title '{title}' is plain text; put [[links]] into the step text")
        steps.append({"title": title, "text": text, "excerpt": excerpt})
    if len(steps) < MIN_TRAIL_STEPS:
        ctx.error(rel, body_start, "steps", f"a trail needs at least {MIN_TRAIL_STEPS} steps, found {len(steps)}")

    return {
        "schemaVersion": SCHEMA_VERSION,
        "slug": slug,
        "sourcePath": rel,
        "title": meta.get("title", slug),
        "summary": meta.get("summary", ""),
        "icon": icon,
        "subjectSlugs": meta.get("subjects", []) or [],
        "intro": intro,
        "steps": steps,
        "linkedSymbols": sorted(linked),
    }


def _short_name(qualified: str) -> str:
    # The last component outside template arguments.
    depth = 0
    cut = 0
    for i, ch in enumerate(qualified):
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth -= 1
        elif ch == ":" and depth == 0 and i + 1 < len(qualified) and qualified[i + 1] == ":":
            cut = i + 2
    return qualified[cut:]


def parse_tree(ctx: AtlasContext, path: Path) -> dict | None:
    rel = path.relative_to(ctx.repo_root).as_posix()
    meta, body, body_start, fm_errors = _parse_front_matter(
        path.read_text(encoding="utf-8"), rel, ("title", "summary", "icon", "root")
    )
    ctx.errors.extend(fm_errors)
    slug = _slug_of(path)
    icon = _check_icon(ctx, rel, 1, meta.get("icon"))
    linked: set[str] = set()
    intro_lines, sections = _split_sections(body.splitlines(), body_start)
    intro = _prose(ctx, rel, intro_lines, linked)

    root_raw = meta.get("root", "")
    kind, root_id, err = ctx.resolver.resolve(root_raw) if root_raw else (None, None, "missing root")
    if err or kind != "symbol" or not root_id:
        ctx.error(rel, 1, "front-matter:root", err or f"root '{root_raw}' is not a class")
        return None
    if ctx.resolver.symbols[root_id]["kind"] not in CLASS_KINDS:
        ctx.error(rel, 1, "front-matter:root", f"root '{root_raw}' is a {ctx.resolver.symbols[root_id]['kind']}, not a class")
        return None

    excluded: set[str] = set()
    for raw in meta.get("exclude", []) or []:
        k, t, e = ctx.resolver.resolve(raw)
        if e or not t:
            ctx.error(rel, 1, "front-matter:exclude", e or f"unresolved '{raw}'")
        else:
            excluded.add(t)
    try:
        max_depth = int(meta.get("max_depth", 12))
    except ValueError:
        ctx.error(rel, 1, "front-matter:max_depth", "max_depth must be a number")
        max_depth = 12

    notes: dict[str, tuple[int, str, str | None]] = {}
    for title, line_no, lines in sections:
        if title.lower() != "classes":
            ctx.error(rel, line_no, "section", f"unknown section '{title}' (allowed: Classes)")
            continue
        for entry in _ref_list(ctx, rel, lines, "classes", linked):
            if entry["kind"] != "symbol":
                ctx.error(rel, entry["line"], "classes", f"'{entry['name']}' is a file, not a class")
                continue
            notes[entry["target"]] = (entry["line"], entry["note"], entry.get("icon"))

    in_tree: set[str] = set()

    def build(sid: str, depth: int, inherited_icon: str) -> dict:
        in_tree.add(sid)
        sym = ctx.resolver.symbols[sid]
        note = notes.get(sid)
        node_icon = (note[2] if note and note[2] else None) or inherited_icon
        loc = sym.get("declaration") or sym.get("definition") or {}
        children = []
        if depth < max_depth:
            derived = sorted(sym.get("derived", []), key=lambda d: d["name"].lower())
            for d in derived:
                cid = d.get("symbolId")
                if not cid or cid in in_tree or cid in excluded or cid not in ctx.resolver.symbols:
                    continue
                children.append(build(cid, depth + 1, node_icon))
        return {
            "symbolId": sid,
            "name": _short_name(sym["qualifiedName"]),
            "qualifiedName": sym["qualifiedName"],
            "module": sym["module"],
            "file": loc.get("file", ""),
            "line": loc.get("line", 0),
            "icon": node_icon,
            "note": note[1] if note else "",
            "children": children,
        }

    root = build(root_id, 0, icon or "class")
    for sid in notes:
        if sid not in in_tree:
            ctx.error(
                rel, notes[sid][0], "classes",
                f"'{ctx.resolver.symbols[sid]['qualifiedName']}' is not in the tree below '{root_raw}'",
            )
    for sid in sorted(in_tree - set(notes)):
        ctx.warn(rel, body_start, "classes", f"no note for '{ctx.resolver.symbols[sid]['qualifiedName']}'")

    return {
        "schemaVersion": SCHEMA_VERSION,
        "slug": slug,
        "sourcePath": rel,
        "title": meta.get("title", slug),
        "summary": meta.get("summary", ""),
        "icon": icon,
        "subjectSlugs": meta.get("subjects", []) or [],
        "intro": intro,
        "root": root,
        "nodeCount": len(in_tree),
        "linkedSymbols": sorted(in_tree | linked),
    }


def parse_module_intro(ctx: AtlasContext, path: Path) -> dict | None:
    rel = path.relative_to(ctx.repo_root).as_posix()
    meta, body, body_start, fm_errors = _parse_front_matter(path.read_text(encoding="utf-8"), rel, ("module",))
    ctx.errors.extend(fm_errors)
    module = meta.get("module", "")
    if module not in ctx.modules:
        ctx.error(rel, 1, "front-matter:module", f"unknown module '{module}'")
        return None
    if path.stem != module:
        ctx.error(rel, 1, "front-matter:module", f"file name '{path.stem}' does not match module '{module}'")
    linked: set[str] = set()
    intro_lines, sections = _split_sections(body.splitlines(), body_start)
    intro = _prose(ctx, rel, intro_lines, linked)
    if not intro:
        ctx.error(rel, body_start, "intro", "a module text needs a paragraph on what the module is for")
    entries: list[dict] = []
    for title, line_no, lines in sections:
        if title.lower() != "entry points":
            ctx.error(rel, line_no, "section", f"unknown section '{title}' (allowed: Entry points)")
            continue
        entries = _ref_list(ctx, rel, lines, "entry-points", linked)
    subject_slugs = meta.get("subjects", []) or []
    return {
        "schemaVersion": SCHEMA_VERSION,
        "module": module,
        "sourcePath": rel,
        "intro": intro,
        "entries": entries,
        "subjectSlugs": subject_slugs,
        "linkedSymbols": sorted(linked),
    }


def build_and_validate_atlas(
    repo_root: Path,
    symbols: dict[str, dict],
    files: dict[str, object],
    modules: set[str],
    guide_titles: dict[str, str],
    icons: set[str],
    ini_index: dict | None,
    atlas_dir: Path | None = None,
) -> tuple[dict, list[ValidationError], list[ValidationError]]:
    """Parse and check every file under docs/atlas/. Returns (bundle, errors, warnings)."""
    adir = atlas_dir or (repo_root / "docs" / "atlas")
    ctx = AtlasContext(
        repo_root=repo_root,
        resolver=AnchorResolver(symbols, files),
        modules=set(modules),
        guide_titles=guide_titles,
        icons=icons,
        ini_sections=ini_section_ids(ini_index),
    )
    if not icons:
        ctx.error("tools/explorer/web/src/icons", 1, "icons", "no icons found")

    def md_files(sub: str) -> list[Path]:
        d = adir / sub
        return sorted(d.glob("*.md"), key=lambda p: p.name.lower()) if d.is_dir() else []

    subjects = [s for s in (parse_subject(ctx, p) for p in md_files("subjects")) if s]
    trails = [t for t in (parse_trail(ctx, p) for p in md_files("trails")) if t]
    trees = [t for t in (parse_tree(ctx, p) for p in md_files("trees")) if t]
    module_intros = [m for m in (parse_module_intro(ctx, p) for p in md_files("modules")) if m]

    by_subject = {s["slug"]: s for s in subjects}

    def subject_refs(owner: dict, slugs: list[str]) -> list[dict]:
        refs = []
        for slug in slugs:
            subj = by_subject.get(slug)
            if not subj:
                ctx.error(owner["sourcePath"], 1, "front-matter:subjects", f"unknown subject '{slug}'")
                continue
            refs.append({"slug": slug, "title": subj["title"], "icon": subj["icon"]})
        return refs

    for t in trails:
        t["subjects"] = subject_refs(t, t.pop("subjectSlugs"))
        for ref in t["subjects"]:
            by_subject[ref["slug"]]["trails"].append({"slug": t["slug"], "title": t["title"], "icon": t["icon"], "summary": t["summary"]})
    for t in trees:
        t["subjects"] = subject_refs(t, t.pop("subjectSlugs"))
        for ref in t["subjects"]:
            by_subject[ref["slug"]]["trees"].append({"slug": t["slug"], "title": t["title"], "icon": t["icon"], "summary": t["summary"]})
    for m in module_intros:
        m["subjects"] = subject_refs(m, m.pop("subjectSlugs"))

    for m in sorted(modules):
        if m not in {x["module"] for x in module_intros}:
            ctx.warn((adir / "modules").relative_to(repo_root).as_posix(), 1, "modules", f"module '{m}' has no start-here text")

    subjects.sort(key=lambda s: (s["order"], s["title"].lower()))

    # Icon and subjects of a symbol: [icon, first subject, every subject]. Tree nodes come
    # first (their own icon, the first subject of each tree they are in), then the start-here
    # entries of subjects and modules (the subject's icon).
    symbol_icons: dict[str, list] = {}

    def add_subject(sid: str, subject: str | None) -> None:
        if subject and subject not in symbol_icons[sid][2]:
            symbol_icons[sid][2].append(subject)

    def walk(node: dict, subject: str | None) -> None:
        symbol_icons.setdefault(node["symbolId"], [node["icon"], subject, []])
        add_subject(node["symbolId"], subject)
        for child in node["children"]:
            walk(child, subject)

    for t in trees:
        walk(t["root"], t["subjects"][0]["slug"] if t["subjects"] else None)

    # A listed class without an icon of its own shows the icon its family tree gives it.
    for owner in subjects + module_intros:
        for e in owner.get("startHere", []) + owner.get("entries", []):
            if e["kind"] == "symbol" and not e.get("icon") and e["target"] in symbol_icons:
                e["icon"] = symbol_icons[e["target"]][0]
    for s in subjects:
        for e in s["startHere"]:
            if e["kind"] == "symbol":
                symbol_icons.setdefault(e["target"], [e.get("icon") or s["icon"], s["slug"], []])
                add_subject(e["target"], s["slug"])

    index = {
        "schemaVersion": SCHEMA_VERSION,
        "subjects": [
            {
                "slug": s["slug"], "title": s["title"], "summary": s["summary"], "icon": s["icon"],
                "trailCount": len(s["trails"]), "startCount": len(s["startHere"]),
            }
            for s in subjects
        ],
        "trails": [
            {
                "slug": t["slug"], "title": t["title"], "summary": t["summary"], "icon": t["icon"],
                "stepCount": len(t["steps"]), "subjects": t["subjects"],
            }
            for t in trails
        ],
        "trees": [
            {
                "slug": t["slug"], "title": t["title"], "summary": t["summary"], "icon": t["icon"],
                "nodeCount": t["nodeCount"], "rootName": t["root"]["name"], "subjects": t["subjects"],
            }
            for t in trees
        ],
        "modules": sorted(m["module"] for m in module_intros),
    }
    bundle = {
        "index": index,
        "subjects": subjects,
        "trails": trails,
        "trees": trees,
        "modules": module_intros,
        "symbolIcons": symbol_icons,
    }
    return bundle, ctx.errors, ctx.warnings


def _dump_json(path: Path, obj) -> int:
    path.parent.mkdir(parents=True, exist_ok=True)
    txt = json.dumps(obj, separators=(",", ":"), ensure_ascii=False)
    path.write_text(txt, encoding="utf-8")
    return len(txt.encode("utf-8"))


def write_atlas_shards(out_data_dir: Path, bundle: dict) -> int:
    """Write data/atlas/: index, one file per subject, trail, tree and module text, symbol icons."""
    dump_json = _dump_json
    base = out_data_dir / "atlas"
    if base.is_dir():
        for old in base.rglob("*.json"):
            old.unlink()
    written = dump_json(base / "index.json", bundle["index"])
    written += dump_json(base / "symbols.json", bundle["symbolIcons"])
    for s in bundle["subjects"]:
        written += dump_json(base / "subject" / f"{s['slug']}.json", s)
    for t in bundle["trails"]:
        written += dump_json(base / "trail" / f"{t['slug']}.json", t)
    for t in bundle["trees"]:
        written += dump_json(base / "tree" / f"{t['slug']}.json", t)
    for m in bundle["modules"]:
        written += dump_json(base / "module" / f"{m['module']}.json", m)
    return written
