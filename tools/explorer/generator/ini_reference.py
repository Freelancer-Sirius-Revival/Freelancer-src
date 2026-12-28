"""The key tables of the INI reference (docs/ini) as data for the INI browser.

A page has headings with tables below them. A key table has a first column such as "Key" or
"Section" + "Key"; its section is in the row, in the paragraph before the table ("`[Zone]` ...") or
in the heading. The texts stay Markdown: the page shows them as the reference has them.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

REFERENCE_DIR = "docs/ini"
DEVELOPER_PAGE = "docs/developer_switches.md"

CODE_RE = re.compile(r"`([^`]+)`")
SECTION_CODE_RE = re.compile(r"^\[([^\]]+)\]$")
LINK_RE = re.compile(r"\[((?:[^\[\]]|\[[^\]]*\])*)\]\(([^)\s]+)\)")
# A paragraph that lists keys with their number or default: "`ZENABLE` (0x1), `FILLMODE` (0x3), ...".
KEY_LIST_RE = re.compile(r"^`[A-Z0-9_]+` \([^)]*\)(?:, `[A-Z0-9_]+` \([^)]*\)){4,}")
# The start of a paragraph that names the sections of the tables below it.
SECTION_PARAGRAPH_RE = re.compile(r"^(?:\*\*)?`\[[^\]]+\]`")
RANGE_RE = re.compile(r"^(.*?)(\d+)$")

# Column titles of the key tables. Other columns are shown with their title.
KEY_COLUMNS = {"key", "key / entry", "entry", "line", "section.key", "key (not checked)", "line (in this order)"}
TYPE_COLUMNS = {"type"}
VALUES_COLUMNS = {"values (positional)", "values"}
DEFAULT_COLUMNS = {"default"}
MEANING_COLUMNS = {"meaning", "meaning / allowed values", "description", "applied by / meaning", "contents", "effect"}
# Tables of keys that the original's files set and no reader takes: "Section | Key | Example".
NOT_READ_COLUMNS = {"example", "value in the original's files"}
NOT_READ_MEANING = "No effect: original files set this key, but the game does not read it."
LEFT_OUT_COLUMNS = {"documented in", "count in `bin\\freelancer.ini`"}

# A key that has no effect: the reference says so at the start of the text or in a sentence of its own.
NO_EFFECT_RE = re.compile(
    r"^(?:\*\*)?(?:Not used\b|No effect(?:[.,:]| in `\[| here\b)|Has no effect\.|Not read\b"
    r"|Accepted and ignored|Recognised and ignored|Ignored \(|Obsolete\b|Parsed but never"
    r"|Always written as 0 and not read|Commented out\b"
    r"|Set (?:here )?in (?:the|one of the|two of the) original's files?(?: \([^)]*\))?, not read)"
    r"|(?:^|\. )(?:Not used\.|(?:Read and stored; n|N)o code (?:uses|reads) (?:it|the limits)\b|The key is not read\.|Without effect:"
    r"|Stored, but no code\b|No code in `src/` calls\b)"
    r"|so the value has no effect\."
    r"|\*\*not read\*\* by the loader"
)
DECOMP_ONLY_RE = re.compile(r"^Decomp[- ]only\b", re.IGNORECASE)


@dataclass
class KeyRow:
    """One row of a key table. A row can have several keys, or none ("any other key")."""

    cell: str
    keys: list[str]
    sections: list[str]
    type: str = ""
    values: str = ""
    default: str = ""
    meaning: str = ""
    extra: list[tuple[str, str]] = field(default_factory=list)
    line: int = 0

    @property
    def no_effect(self) -> bool:
        return self.meaning == NOT_READ_MEANING or bool(NO_EFFECT_RE.search(self.meaning))

    @property
    def any_name(self) -> bool:
        """The reader takes the value by its place in the section, whatever the key is called."""
        return "key name is not checked" in self.meaning

    @property
    def decomp_only(self) -> bool:
        return bool(DECOMP_ONLY_RE.match(self.meaning))


@dataclass
class Heading:
    """A heading of a page with the text and the key tables before the next heading."""

    page: str
    anchor: str
    title: str
    depth: int
    line: int
    sections: list[str]
    rows: list[KeyRow] = field(default_factory=list)
    text: list[str] = field(default_factory=list)
    parent: "Heading | None" = None

    @property
    def ref(self) -> str:
        return f"{self.page}#{self.anchor}"


def plain_text(markdown: str) -> str:
    text = LINK_RE.sub(r"\1", markdown)
    return text.replace("`", "").replace("**", "").replace("\\|", "|").strip()


def heading_anchor(title: str, used: dict[str, int]) -> str:
    """The fragment that GitHub and the document pages of the site give a heading."""
    base = re.sub(r"[^\w -]", "", plain_text(title).lower()).replace(" ", "-") or "section"
    count = used.get(base, 0)
    used[base] = count + 1
    return base if count == 0 else f"{base}-{count}"


def split_row(line: str) -> list[str]:
    cells = re.split(r"(?<!\\)\|", line.strip().strip())
    return [c.strip().replace("\\|", "|") for c in cells[1:-1]]


def code_sections(text: str) -> list[str]:
    """The sections that a text names as code: `[Ship]`."""
    found = (SECTION_CODE_RE.match(code.strip()) for code in CODE_RE.findall(text))
    return list(dict.fromkeys(m.group(1) for m in found if m))


def title_sections(title: str) -> list[str]:
    """The sections of a heading. In "`[CollisionGroup]` (after `[Ship]` ...)" the bracket names others."""
    return code_sections(re.sub(r"\([^)]*\)", " ", title)) or code_sections(title)


def expand_keys(cell: str) -> tuple[list[str], list[str]]:
    """(keys, sections) of a key cell. `a_01..03` and `a1` ... `a4` are ranges."""
    sections: list[str] = []
    keys: list[str] = []
    # A bracket names another key ("after `encounter`") or a section ("in `[RankDiffDB]`").
    for part in re.findall(r"\(([^)]*)\)", cell):
        sections += code_sections(part)
    outside = re.sub(r"\([^)]*\)", " ", cell)
    if not re.match(r"^\W*(?:\d+\. *)?(?:\*\*)?`", outside):
        return [], sections
    pos = 0
    for m in CODE_RE.finditer(outside):
        between = outside[pos : m.start()].strip()
        pos = m.end()
        code = m.group(1).strip()
        whole = re.match(r"^\[([^\]]+)\]\s*(.*)$", code)
        if whole:
            sections.append(whole.group(1))
            code = whole.group(2)
            if not code:
                continue
        if "*" in code:
            continue
        code = code.split(" = ")[0].strip()
        inner = re.match(r"^(.*?)(\d+)\.\.(\d+)$", code)
        if inner:
            first, last = inner.group(2), inner.group(3)
            keys += [f"{inner.group(1)}{n:0{len(first)}d}" for n in range(int(first), int(last) + 1)]
            continue
        if between == "..." and keys:
            a, b = RANGE_RE.match(keys[-1]), RANGE_RE.match(code)
            if a and b and a.group(1) == b.group(1):
                keys += [f"{a.group(1)}{n:0{len(a.group(2))}d}" for n in range(int(a.group(2)) + 1, int(b.group(2)) + 1)]
                continue
        keys.append(code)
    return list(dict.fromkeys(keys)), list(dict.fromkeys(sections))


def _read_table(lines: list[str], start: int, heading: Heading, context: list[str]) -> int:
    """Reads the table whose title row is lines[start]; returns the line after it."""
    titles = split_row(lines[start])
    end = start + 2
    while end < len(lines) and lines[end].lstrip().startswith("|"):
        end += 1
    lowered = [re.sub(r"\s+", " ", t.lower()) for t in titles]
    has_section_column = lowered[0] == "section"
    if len(titles) == 4 and lowered[:2] == lowered[2:] and lowered[0].startswith("key ("):
        # Two keys side by side: "Key (id) | Default | Key (id) | Default".
        for number in range(start + 2, end):
            cells = split_row(lines[number])
            for cell, default in (cells[0:2], cells[2:4]):
                if cell:
                    heading.rows.append(
                        KeyRow(cell=cell, keys=expand_keys(cell)[0], sections=list(context), default=default, line=number + 1)
                    )
        return end
    key_column = next((i for i, t in enumerate(lowered) if t in KEY_COLUMNS), None)
    not_read = has_section_column and lowered[-1] in NOT_READ_COLUMNS and len(titles) == 3
    if key_column is None or not not_read and not any(t in TYPE_COLUMNS | DEFAULT_COLUMNS | MEANING_COLUMNS for t in lowered):
        heading.text.extend(lines[start:end])  # another table, for example of the functions that read a section
        return end
    # In "Line | Key (not checked) | ..." the second column has the name.
    if "key (not checked)" in lowered:
        key_column = lowered.index("key (not checked)")

    current = list(context)
    for number in range(start + 2, end):
        cells = split_row(lines[number])
        cells += [""] * (len(titles) - len(cells))
        cell = cells[key_column]
        keys, named = expand_keys(cell)
        if has_section_column and cells[0]:
            current = code_sections(cells[0]) or current
        only = "only)" in cell
        if named and not only:
            current = named
        row = KeyRow(cell=cell, keys=keys, sections=named if only else list(current), line=number + 1)
        for index, title in enumerate(lowered):
            value = cells[index]
            if index == key_column or (index == 0 and has_section_column) or title in LEFT_OUT_COLUMNS:
                continue
            if title in TYPE_COLUMNS:
                row.type = value
            elif title in VALUES_COLUMNS:
                row.values = value
            elif title in DEFAULT_COLUMNS:
                row.default = value
            elif title in MEANING_COLUMNS:
                row.meaning = value
            elif value and value != "-":
                row.extra.append((titles[index], value))
        if not_read:
            row.meaning = NOT_READ_MEANING
        heading.rows.append(row)
    return end


def _read_key_list(line: str, number: int, heading: Heading, context: list[str]) -> None:
    has_defaults = "default" in heading.title.lower()
    for name, value in re.findall(r"`([A-Z0-9_]+)` \(([^)]*)\)", line):
        heading.rows.append(
            KeyRow(
                cell=f"`{name}`",
                keys=[name],
                sections=list(context),
                default=value if has_defaults else "",
                line=number,
            )
        )


def parse_page(page: str, markdown: str) -> list[Heading]:
    """The headings of one page in order. `page` is the file name in docs/ini."""
    lines = markdown.lstrip("\ufeff").splitlines()
    headings: list[Heading] = []
    stack: list[Heading] = []
    used: dict[str, int] = {}
    context: list[str] = []
    fence = False
    index = 0
    while index < len(lines):
        line = lines[index]
        if line.lstrip().startswith("```"):
            fence = not fence
        title = None if fence else re.match(r"^(#{1,6})\s+(.+?)\s*$", line)
        if title:
            depth = len(title.group(1))
            while stack and stack[-1].depth >= depth:
                stack.pop()
            # The document pages take the first heading as the title of the page, without an anchor.
            anchor = "" if depth == 1 and not headings else heading_anchor(title.group(2), used)
            heading = Heading(
                page=page,
                anchor=anchor,
                title=title.group(2),
                depth=depth,
                line=index + 1,
                sections=title_sections(title.group(2)),
                parent=stack[-1] if stack else None,
            )
            headings.append(heading)
            stack.append(heading)
            context = list(heading.sections)
            index += 1
            continue
        if not fence and headings and line.lstrip().startswith("|") and index + 1 < len(lines) and re.match(
            r"^\s*\|[\s:|-]+\|\s*$", lines[index + 1]
        ):
            index = _read_table(lines, index, headings[-1], context)
            continue
        if headings and line.strip():
            if not fence and SECTION_PARAGRAPH_RE.match(line):
                start = re.split(r"[(:.,]", line.replace("**", ""), maxsplit=1)[0]
                context = code_sections(start) or context
            if not fence and KEY_LIST_RE.match(line):
                _read_key_list(line, index + 1, headings[-1], context)
            headings[-1].text.append(line)
        index += 1
    return headings


def load_reference(repo_root: Path) -> dict[str, Heading]:
    """All headings of docs/ini by "page.md#anchor"."""
    found: dict[str, Heading] = {}
    for path in sorted((repo_root / REFERENCE_DIR).glob("*.md")):
        for heading in parse_page(path.name, path.read_text(encoding="utf-8")):
            found[heading.ref] = heading
    # The keys of [Developer] in freelancer.ini are on the page of the developer switches.
    path = repo_root / DEVELOPER_PAGE
    if path.is_file():
        for heading in parse_page("../developer_switches.md", path.read_text(encoding="utf-8")):
            found[heading.ref] = heading
    return found


def source_links(heading: Heading) -> list[str]:
    """The source files that the text of a heading links to."""
    found: list[str] = []
    for line in [heading.title, *heading.text]:
        for _, target in LINK_RE.findall(line):
            if "/src/" in target:
                found.append("src/" + target.split("/src/", 1)[1].split("#")[0])
    return list(dict.fromkeys(found))
