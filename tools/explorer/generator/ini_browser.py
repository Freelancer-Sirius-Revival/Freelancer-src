"""Data of the INI browser: the key tables of docs/ini joined with the code that reads the keys.

tools/explorer/data/ini_files.json says which tables belong to which data file. The result is one
JSON per data file (ini/<file>.json) and ini/index.json with the names for the list and the search.
The build prints the keys that the code reads and the reference does not describe, and the other way
round; tools/explorer/data/ini_differences.json explains the differences that remain.
"""

from __future__ import annotations

import json
import re
from collections import defaultdict
from dataclasses import dataclass, field
from functools import cached_property
from pathlib import Path

from .ini_reference import (
    CODE_RE,
    DEVELOPER_PAGE,
    LINK_RE,
    REFERENCE_DIR,
    Heading,
    KeyRow,
    load_reference,
    plain_text,
    source_links,
)

DATA_DIR = Path(__file__).resolve().parent.parent / "data"
CATALOGUE = DATA_DIR / "ini_files.json"
DIFFERENCES = DATA_DIR / "ini_differences.json"

DECOMP_SETTING_RE = re.compile(r'DecompExtended::\w+\(\s*"([^"]+)",\s*"([^"]+)"')
# Lines with the name of a key that do not read it: writers, lists of unread names, other declarations.
NOT_A_READER_RE = re.compile(r'\bREAD_(?:NOWHERE|ELSEWHERE)\b|[wW]rite\w*\(|\bfprintf\(|DecompExtended::|\? *"')
MAX_PLACES = 6
COMMON_NAME_SECTIONS = 3


@dataclass
class Group:
    """The rows of one key table (or of one section of it) and the sections that accept them."""

    heading: Heading
    rows: list[KeyRow]
    sections: list[str]
    places: list[list[dict]] = field(default_factory=list)  # one list for each row
    # Further names of a key that only its text gives, for example accepted typing errors.
    second_names: list[list[str]] = field(default_factory=list)


@dataclass
class DataFile:
    id: str
    info: dict
    groups: list[Group] = field(default_factory=list)
    sections: dict[str, list[int]] = field(default_factory=dict)  # name -> indexes in groups

    def aliases(self, section: str) -> list[str]:
        found = self.info.get("aliases", {}).get(section, [])
        return [found] if isinstance(found, str) else found

    def section(self, name: str) -> str | None:
        wanted = name.lower()
        for section in self.sections:
            if wanted == section.lower() or wanted in (a.lower() for a in self.aliases(section)):
                return section
        return None


@dataclass
class Browser:
    topics: list[tuple[str, list[DataFile]]]
    files: dict[str, DataFile]
    errors: list[str]
    not_described: list[dict] = field(default_factory=list)
    no_reader: list[dict] = field(default_factory=list)
    explained: int = 0
    stale: list[str] = field(default_factory=list)

    @cached_property
    def named(self) -> dict[str, list[str]]:
        """The files that a key names: lower-case "file/section/key" -> ids."""
        found: dict[str, list[str]] = defaultdict(list)
        for data_file in self.files.values():
            if data_file.info.get("named_by"):
                found[data_file.info["named_by"].lower()].append(data_file.id)
        return found


def _below(headings: dict[str, Heading], ref: str) -> list[Heading]:
    """The heading `ref` and the headings below it. "page.md#" is the whole page."""
    if ref.endswith("#"):
        return [h for h in headings.values() if h.page == ref[:-1]]
    if ref not in headings:
        return []
    top = headings[ref]

    def inside(heading: Heading | None) -> bool:
        while heading is not None:
            if heading is top:
                return True
            heading = heading.parent
        return False

    return [h for h in headings.values() if h.page == top.page and inside(h)]


def _merge_sections(data_file: DataFile, names: list[str]) -> list[str]:
    """Second names of a section become the section itself."""
    second = {}
    for main in data_file.info.get("aliases", {}):
        for alias in data_file.aliases(main):
            second[alias.lower()] = main
    return list(dict.fromkeys(second.get(name.lower(), name) for name in names))


def build_catalogue(catalogue: dict, headings: dict[str, Heading]) -> Browser:
    """Assigns the key tables of the reference to the data files."""
    errors: list[str] = []
    topics: list[tuple[str, list[DataFile]]] = []
    files: dict[str, DataFile] = {}
    assigned: set[str] = set()
    for topic in catalogue["topics"]:
        listed: list[DataFile] = []
        topics.append((topic["title"], listed))
        for info in topic["files"]:
            data_file = DataFile(id=info["id"], info=info)
            if data_file.id in files:
                errors.append(f"ini_files.json: two files with the id {data_file.id}")
            files[data_file.id] = data_file
            listed.append(data_file)
            _add_groups(data_file, headings, assigned, errors)

    for ref, heading in headings.items():
        if heading.rows and heading.page.endswith(".md") and not heading.page.startswith("../") and ref not in assigned:
            errors.append(f"docs/ini/{ref} has keys and belongs to no file of ini_files.json")

    browser = Browser(topics=topics, files=files, errors=errors)
    _check_links(browser)
    return browser


def _add_groups(data_file: DataFile, headings: dict[str, Heading], assigned: set[str], errors: list[str]) -> None:
    where = f"ini_files.json: {data_file.id}"
    # An entry that names one heading exactly takes it away from an entry for the page or a heading above it.
    own = {e if isinstance(e, str) else e["heading"] for e in data_file.info["tables"]}
    taken: set[str] = set()
    for entry in data_file.info["tables"]:
        ref = entry if isinstance(entry, str) else entry["heading"]
        given = [] if isinstance(entry, str) else entry.get("sections", [])
        below = _below(headings, ref)
        if not below:
            errors.append(f"{where}: docs/ini has no heading {ref}")
        for heading in below:
            if heading.ref != ref and (heading.ref in own or heading.ref in taken) or not heading.rows:
                continue
            taken.add(heading.ref)
            assigned.add(heading.ref)
            by_sections: dict[tuple[str, ...], list[KeyRow]] = {}
            for row in heading.rows:
                names = given if given and not row.sections else row.sections
                names = _merge_sections(data_file, names)
                if not names:
                    if row.keys:
                        errors.append(f"{where}: {heading.ref}: `{', '.join(row.keys)}` has no section")
                    continue
                # A row of another section in the table of this file, for example a key that is not read.
                by_sections.setdefault(tuple(names), []).append(row)
            for names, rows in by_sections.items():
                data_file.groups.append(Group(heading=heading, rows=rows, sections=list(names)))
                for name in names:
                    section = data_file.section(name) or name
                    data_file.sections.setdefault(section, []).append(len(data_file.groups) - 1)
    for name in data_file.info.get("empty", []):
        if data_file.section(name) is None:
            data_file.sections[name] = []


def _rows_of(data_file: DataFile, section: str) -> list[KeyRow]:
    return [row for index in data_file.sections.get(section, []) for row in data_file.groups[index].rows]


def _has_key(data_file: DataFile, section: str, key: str) -> bool:
    name = data_file.section(section)
    return name is not None and any(key.lower() == k.lower() for row in _rows_of(data_file, name) for k in row.keys)


def _check_links(browser: Browser) -> None:
    for data_file in browser.files.values():
        where = f"ini_files.json: {data_file.id}"
        named_by = data_file.info.get("named_by")
        if named_by:
            file_id, section, key = named_by.split("/")
            if file_id not in browser.files or not _has_key(browser.files[file_id], section, key):
                browser.errors.append(f"{where}: named_by {named_by} is not in the reference")
        for source, target in data_file.info.get("links", {}).items():
            section, key = source.split("/")
            if not _has_key(data_file, section, key):
                browser.errors.append(f"{where}: link {source}: the reference has no such key")
            file_id, _, name = target.partition("/")
            if file_id not in browser.files or name and browser.files[file_id].section(name) is None:
                browser.errors.append(f"{where}: link {source}: no section {target}")


# ---- The code that reads a key ----------------------------------------------------------------------


class Readers:
    """The places in the source that read a key."""

    def __init__(self, repo_root: Path, files: dict, symbols: dict[str, dict], ini_index: dict):
        self._root = repo_root
        self._files = files
        self._texts: dict[str, list[str]] = {}
        self._functions: dict[str, list[tuple[int, int, str, str]]] = defaultdict(list)
        for symbol_id, sym in symbols.items():
            if sym.get("definition") and sym.get("body"):
                start, end = sym["body"]
                self._functions[sym["definition"]["file"]].append((start, end, sym["qualifiedName"], symbol_id))
        self.found: dict[str, list[dict]] = defaultdict(list)
        for item in ini_index["items"]:
            if item["kind"] != "key":
                continue
            for occurrence in item["occurrences"]:
                self.found[item["name"].lower()].append(
                    {
                        "key": item["name"],
                        "section": occurrence["section"],
                        "file": occurrence["file"],
                        "line": occurrence["line"],
                        "function": occurrence["functionName"],
                        "functionId": occurrence["functionId"],
                    }
                )
        self._add_decomp_settings()

    def _add_decomp_settings(self) -> None:
        """Settings of decomp_extended.ini are declared, not compared with IsValue."""
        for path, record in self._files.items():
            if record.is_third_party:
                continue
            text = "\n".join(self._lines(path))
            if "DecompExtended::" not in text:
                continue
            for m in DECOMP_SETTING_RE.finditer(text):
                self.found[m.group(2).lower()].append(
                    self._place(path, text.count("\n", 0, m.start(1)) + 1, m.group(2), m.group(1))
                )

    def _lines(self, path: str) -> list[str]:
        if path not in self._texts:
            try:
                self._texts[path] = (self._root / path).read_text(encoding="utf-8", errors="replace").splitlines()
            except OSError:
                self._texts[path] = []
        return self._texts[path]

    def _place(self, path: str, line: int, key: str, section: str | None) -> dict:
        around = [f for f in self._functions.get(path, ()) if f[0] <= line <= f[1]]
        inner = max(around, default=None)
        return {
            "key": key,
            "section": section,
            "file": path,
            "line": line,
            "function": inner[2] if inner else None,
            "functionId": inner[3] if inner else None,
        }

    def literal(self, key: str, paths: list[str]) -> list[dict]:
        """The first line of each file that has the key as a string: name tables, DACOM readers.

        A key with a number at its end can be the format "Screen%d".
        """
        pattern = f'"{re.escape(key)}"'
        numbered = re.match(r"^(.*?)\d+$", key)
        if numbered:
            pattern += f'|"{re.escape(numbered.group(1))}%0?\\d*[diu]"'
        wanted = re.compile(pattern, re.IGNORECASE)
        found = []
        for path in paths:
            for number, line in enumerate(self._lines(path), 1):
                if wanted.search(line.split("//")[0]) and not NOT_A_READER_RE.search(line):
                    found.append(self._place(path, number, key, None))
                    break
        return found

    def folder(self, paths: list[str]) -> list[str]:
        """All files in the folders of `paths`: a name can be a constant in a header."""
        folders = {path.rsplit("/", 1)[0] for path in paths}
        return [path for path in sorted(self._files) if path.rsplit("/", 1)[0] in folders]


def _linked_sources(heading: Heading) -> list[str]:
    """The source files that the heading or one above it links to, without those of the page's introduction."""
    near: list[str] = []
    current: Heading | None = heading
    while current is not None and current.depth > 1:
        near.extend(source_links(current))
        current = current.parent
    return near


def _second_names(
    row: KeyRow, sections: set[str], linked: list[str], readers: Readers, documented: set[str]
) -> list[str]:
    """Names in the text of a key that the code reads in the same section and that have no row of their own."""
    if not row.keys:
        return []
    found: list[str] = []
    for name in CODE_RE.findall(row.meaning):
        occurrences = readers.found.get(name.strip().lower(), [])
        if name.strip().lower() in documented or not re.search(r"\b(?:the same key|accept)", row.meaning):
            continue
        if any((o["section"] or "").lower() in sections or not o["section"] and o["file"] in linked for o in occurrences):
            found.append(name.strip())
    return found


def _row_sources(row: KeyRow) -> list[str]:
    texts = [row.meaning, *(value for _, value in row.extra)]
    return [
        "src/" + target.split("/src/", 1)[1].split("#")[0]
        for text in texts
        for _, target in LINK_RE.findall(text)
        if "/src/" in target
    ]


def join_readers(browser: Browser, readers: Readers, exceptions: dict, headings: dict[str, Heading]) -> None:
    """Finds the readers of each row and the two lists of differences."""
    page_sources: dict[str, list[str]] = defaultdict(list)
    for heading in headings.values():
        page_sources[heading.page].extend(source_links(heading))
    owners: dict[str, set[str]] = defaultdict(set)  # section -> data files that have it
    for data_file in browser.files.values():
        for section in data_file.sections:
            for name in (section, *data_file.aliases(section)):
                owners[name.lower()].add(data_file.id)

    described: set[tuple[str, str]] = set()  # (section, key)
    described_in: set[tuple[str, str]] = set()  # (source file, key)
    used: set[tuple[str, int, str]] = set()
    missing: dict[tuple[str, str], dict] = {}

    for data_file in browser.files.values():
        for group in data_file.groups:
            names = {n.lower() for s in group.sections for n in (s, *data_file.aliases(s))}
            near, page = _linked_sources(group.heading), list(dict.fromkeys(page_sources[group.heading.page]))
            shared = any(len(owners[name]) > 1 for name in names)
            # Sources that the other tables of the same sections name.
            siblings: set[str] = set()
            for section in group.sections:
                for index in data_file.sections.get(data_file.section(section) or section, []):
                    siblings.update(_linked_sources(data_file.groups[index].heading))
            documented = {key.lower() for row in group.rows for key in row.keys}
            for row in group.rows:
                linked = [*_row_sources(row), *near]
                places: list[dict] = []
                second = _second_names(row, names, linked, readers, documented)
                group.second_names.append(second)
                for key in (*row.keys, *second):
                    lowered = key.lower()
                    described.update((name, lowered) for name in names)
                    described_in.update((path, lowered) for path in (*linked, *page))
                    candidates = readers.found.get(lowered, [])
                    in_section = [c for c in candidates if (c["section"] or "").lower() in names]
                    in_source = [c for c in in_section if c["file"] in siblings or c["file"] in linked]
                    chosen = in_source if shared and in_source else in_section
                    chosen = chosen or [c for c in candidates if c["file"] in linked]
                    if not chosen and (row.no_effect or row.any_name):
                        continue
                    chosen = chosen or readers.literal(key, linked)
                    chosen = chosen or [c for c in candidates if not c["section"] and c["file"] in page]
                    # Further away a common name such as nickname is that of another section.
                    if not chosen and len({c["section"] for c in candidates}) < COMMON_NAME_SECTIONS:
                        chosen = readers.literal(key, page) or readers.literal(key, readers.folder(linked))
                    for place in chosen:
                        used.add((place["file"], place["line"], lowered))
                        if all((p["file"], p["line"]) != (place["file"], place["line"]) for p in places):
                            places.append(place)
                    if not chosen:
                        section = group.sections[0]
                        missing.setdefault(
                            (f"{data_file.id}/{section}", key),
                            {"file": data_file.id, "section": section, "key": key, "page": group.heading.ref},
                        )
                group.places.append(places[:MAX_PLACES])

    reasons = {(e["section"].lower(), e["key"].lower(), e.get("source", "")): e for e in exceptions["not_described"]}
    met: set[int] = set()
    for lowered, occurrences in sorted(readers.found.items()):
        for place in occurrences:
            section = (place["section"] or "").lower()
            if (
                (place["file"], place["line"], lowered) in used
                or (section, lowered) in described
                or not section
                and (place["file"], lowered) in described_in
            ):
                continue
            entry = next(
                (
                    e
                    for s in (section, "*")
                    for k in (lowered, "*")
                    for source in (place["file"], "")
                    if (e := reasons.get((s, k, source))) is not None
                ),
                None,
            )
            if entry is not None:
                met.add(id(entry))
                browser.explained += 1
            else:
                browser.not_described.append(place)
    by_key = {(e["file"], e["section"].lower(), e["key"].lower()): e for e in exceptions["no_reader"]}
    for item in missing.values():
        file_and_section = (item["file"], item["section"].lower())
        entry = by_key.get((*file_and_section, item["key"].lower())) or by_key.get((*file_and_section, "*"))
        if entry is not None:
            met.add(id(entry))
            browser.explained += 1
        else:
            browser.no_reader.append(item)
    for entry in (*exceptions["not_described"], *exceptions["no_reader"]):
        if id(entry) not in met:
            browser.stale.append(f"{entry.get('file', entry.get('source', ''))} [{entry['section']}] {entry['key']}")


# ---- Output -----------------------------------------------------------------------------------------


def _link_sections(text: str, browser: Browser, data_file: DataFile, own: set[str]) -> str:
    """Turns `[Section]` in a text into a link to the section: of this file, or of the only file that has it."""
    links = [m.span() for m in LINK_RE.finditer(text)]

    def replace(m: re.Match) -> str:
        name = re.match(r"^\[([^\]]+)\]$", m.group(1))
        if not name or name.group(1).lower() in own or any(a <= m.start() < b for a, b in links):
            return m.group(0)
        section = data_file.section(name.group(1))
        target = data_file
        if section is None:
            owners = [f for f in browser.files.values() if f.id != "decomp_extended" and f.section(name.group(1))]
            if len(owners) != 1:
                return m.group(0)
            target, section = owners[0], owners[0].section(name.group(1))
        return f"[{m.group(0)}]({section_href(target.id, section)})"

    return CODE_RE.sub(replace, text)


def section_href(file_id: str, section: str | None) -> str:
    if not section:
        return f"#/ini/{file_id}"
    return f"#/ini/{file_id}?section={section.replace(' ', '%20')}"


def heading_title(heading: Heading) -> str:
    """The title without the number that the page gives it."""
    return re.sub(r"^\d+(?:\.\d+)*\.?\s+", "", plain_text(heading.title))


def document_path(heading: Heading) -> str:
    page = heading.page
    return f"docs/{page[3:]}" if page.startswith("../") else f"{REFERENCE_DIR}/{page}"


def _row_json(number: int, group: Group, browser: Browser, data_file: DataFile) -> dict:
    row = group.rows[number]
    places = group.places[number] if group.places else []
    own = {s.lower() for s in group.sections}
    out: dict = {"keys": row.keys}
    if group.second_names and group.second_names[number]:
        out["also"] = group.second_names[number]
    # The text of the first column says more than the names, for example the arguments of a line.
    rest = re.sub(r"[`*]|\b(?:and|or)\b|\.\.\.|[,/\s]", "", row.cell)
    if rest != "".join(row.keys):
        out["label"] = row.cell
    for name, value in (("type", row.type), ("values", row.values), ("default", row.default), ("meaning", row.meaning)):
        # "0" alone in the column of the parameters says only that the key has one.
        if value and value != "-" and (name, value) != ("values", "0"):
            out[name] = _link_sections(value, browser, data_file, own) if name in ("values", "meaning") else value
    if row.extra:
        # The column says client or server. The page has the source lines as "Read by".
        out["more"] = [
            ["Side" if title == "Read by" else title, _link_sections(value, browser, data_file, own)]
            for title, value in row.extra
        ]
    if places:
        out["readers"] = [[p["file"], p["line"], p["function"] or "", p["functionId"] or ""] for p in places]
    if row.no_effect:
        out["noEffect"] = True
    if row.decomp_only:
        out["decompOnly"] = True
    targets = []
    for section in group.sections:
        for key in row.keys:
            target = data_file.info.get("links", {}).get(f"{section}/{key}")
            if target:
                file_id, _, name = target.partition("/")
                targets.append([file_id, browser.files[file_id].section(name) or "" if name else ""])
            targets += [[other, ""] for other in browser.named.get(f"{data_file.id}/{section}/{key}".lower(), [])]
    if targets:
        out["links"] = [target for i, target in enumerate(targets) if target not in targets[:i]]
    return out


def file_json(data_file: DataFile, browser: Browser, headings: dict[str, Heading]) -> dict:
    info = data_file.info
    out: dict = {"id": data_file.id, "name": info["name"], "path": info["path"], "title": info["title"]}
    if info.get("decomp_only"):
        out["decompOnly"] = True
    if info.get("named_by"):
        file_id, section, key = info["named_by"].split("/")
        out["namedBy"] = [file_id, browser.files[file_id].section(section), key]
    out["groups"] = [
        {
            "title": heading_title(group.heading),
            "document": document_path(group.heading),
            "anchor": group.heading.anchor,
            "rows": [_row_json(number, group, browser, data_file) for number in range(len(group.rows))],
        }
        for group in data_file.groups
    ]
    sections = []
    for name, indexes in data_file.sections.items():
        section: dict = {"name": name, "groups": indexes}
        if data_file.aliases(name):
            section["aliases"] = data_file.aliases(name)
        if name in info.get("decomp_only_sections", []):
            section["decompOnly"] = True
        if name in info.get("labels", {}):
            section["label"] = info["labels"][name]
        if not indexes and info.get("empty_heading") in headings:
            heading = headings[info["empty_heading"]]
            section["reference"] = [document_path(heading), heading.anchor]
        sections.append(section)
    out["sections"] = sections
    return out


def index_json(browser: Browser) -> dict:
    """Names of all files, sections and keys. `groups` has the keys of each group, sections point to them."""
    keys = 0
    topics = []
    for title, files in browser.topics:
        listed = []
        for data_file in files:
            info = data_file.info
            groups = [
                [
                    key
                    for number, row in enumerate(group.rows)
                    for key in (*row.keys, *(group.second_names[number] if group.second_names else []))
                ]
                for group in data_file.groups
            ]
            keys += sum(len(g) for g in groups)
            entry: dict = {
                "id": data_file.id,
                "name": info["name"],
                "path": info["path"],
                "title": info["title"],
                "groups": groups,
                "sections": [
                    [name, indexes, *([data_file.aliases(name)] if data_file.aliases(name) else [])]
                    for name, indexes in data_file.sections.items()
                ],
            }
            entry["documents"] = sorted({document_path(group.heading) for group in data_file.groups})
            if info.get("decomp_only"):
                entry["decompOnly"] = True
            listed.append(entry)
        topics.append({"title": title, "files": listed})
    return {"keys": keys, "topics": topics}


def key_places(browser: Browser) -> dict[str, list[tuple[DataFile, str, str, dict | None]]]:
    """Every key with its places: lower-case name -> (file, section, name, first reader)."""
    found: dict[str, list[tuple[DataFile, str, str, dict | None]]] = defaultdict(list)
    for data_file in browser.files.values():
        for section, indexes in data_file.sections.items():
            for index in indexes:
                group = data_file.groups[index]
                for number, row in enumerate(group.rows):
                    reader = next(iter(group.places[number]), None) if group.places else None
                    second = group.second_names[number] if group.second_names else []
                    for key in (*row.keys, *second):
                        if all((p[0], p[1]) != (data_file, section) for p in found[key.lower()]):
                            found[key.lower()].append((data_file, section, key, reader))
    return found


def update_search(items: list[dict], browser: Browser, files: dict) -> None:
    """Search results of keys and sections name their data files and open the INI browser.

    `iniPage` is "file/section" when the name occurs at one place, else 1: a list of all places.
    Keys that only the reference has join the results.
    """
    keys = key_places(browser)
    sections: dict[str, list[tuple[DataFile, str]]] = defaultdict(list)
    for data_file in browser.files.values():
        for section in data_file.sections:
            names = [section, *data_file.aliases(section)]
            for name in names:
                sections[name.lower()].append((data_file, section))

    def page(found: list) -> str | int:
        return f"{found[0][0].info['id']}/{found[0][1]}" if len(found) == 1 else 1

    def where(found: list) -> str:
        first = ", ".join(f"{f.info['name'].split(',')[0]} [{section}]" for f, section, *_ in found[:2])
        return first + (f" and {len(found) - 2} more" if len(found) > 2 else "")

    for item in items:
        name = item["target"].partition(":")[2]
        if item["kind"] == "ini_key" and name in keys:
            found = keys.pop(name)
            item["sub"] = where(found)
            item["iniPage"] = page(found)
        elif item["kind"] == "ini_section" and name in sections:
            item["iniPage"] = page(sections[name])
    for lowered, found in keys.items():
        reader = found[0][3]
        record = files.get(reader["file"]) if reader else None
        items.append(
            {
                "id": f"ini:key:{lowered}",
                "kind": "ini_key",
                "name": found[0][2],
                "module": record.module if record else "",
                "sub": where(found),
                "target": f"key:{lowered}",
                "iniPage": page(found),
            }
        )


def ini_browser_outdated(repo_root: Path, data_dir: Path) -> bool:
    """Whether the reference or the lists in tools/explorer/data are newer than the written data."""
    index = data_dir / "ini" / "index.json"
    if not index.is_file():
        return True
    sources = [*(repo_root / REFERENCE_DIR).glob("*.md"), repo_root / DEVELOPER_PAGE, CATALOGUE, DIFFERENCES]
    return any(path.is_file() and path.stat().st_mtime_ns > index.stat().st_mtime_ns for path in sources)


def load_json(path: Path) -> dict:
    return json.loads(path.read_text(encoding="utf-8"))


def build_ini_browser(repo_root: Path, files: dict, symbols: dict[str, dict], ini_index: dict) -> tuple[Browser, dict[str, Heading]]:
    headings = load_reference(repo_root)
    browser = build_catalogue(load_json(CATALOGUE), headings)
    if not browser.errors:
        join_readers(browser, Readers(repo_root, files, symbols, ini_index), load_json(DIFFERENCES), headings)
    return browser, headings


def print_report(browser: Browser) -> None:
    for error in browser.errors:
        print(f"[ini] ERROR {error}")
    print(
        f"[ini] {len(browser.files)} data files; {len(browser.not_described)} keys read but not described, "
        f"{len(browser.no_reader)} described without a reader, {browser.explained} explained in {DIFFERENCES.name}"
    )
    for place in browser.not_described:
        print(f"[ini] not in docs/ini: [{place['section'] or '?'}] {place['key']} ({place['file']}:{place['line']})")
    for item in browser.no_reader:
        print(f"[ini] no reader found: {item['file']} [{item['section']}] {item['key']} (docs/ini/{item['page']})")
    for entry in browser.stale:
        print(f"[ini] {DIFFERENCES.name}: entry without a difference: {entry}")


def _write_json(path: Path, obj: dict) -> int:
    text = json.dumps(obj, separators=(",", ":"), ensure_ascii=False)
    path.write_text(text, encoding="utf-8")
    return len(text.encode("utf-8"))


def write_ini_browser(out_dir: Path, browser: Browser, headings: dict[str, Heading]) -> int:
    folder = out_dir / "ini"
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.glob("*.json"):
        if old.stem != "index" and old.stem not in browser.files:
            old.unlink()
    size = _write_json(folder / "index.json", index_json(browser))
    for data_file in browser.files.values():
        size += _write_json(folder / f"{data_file.id}.json", file_json(data_file, browser, headings))
    return size
