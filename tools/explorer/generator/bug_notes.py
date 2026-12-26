"""Notes in guides and trails that describe a bug of the original game."""

import re
from pathlib import Path

BUG_LIST = "docs/retail_bugs_fixed.md"
NOTE_START = "> **Original bug"
LINK = r"\[([A-Z]{2}-\d{3})\]\([^)]*?retail_bugs_fixed\.md(?:#|\?section=)([a-z]{2}-\d{3})\)"
CRASHES = r"\[crash offsets\]\([^)]*?crash_offsets\.md\)"
LABEL = r", fixed in the decomp:\*\* "
NOTE_HEAD_RE = re.compile(rf"> \*\*Original bug(?:{LABEL}{LINK}|s{LABEL}(?:{CRASHES}|{LINK}(?:, (?:{LINK}|{CRASHES}))+))\s*")


def bug_note_error(repo_root: Path, line: str) -> str | None:
    """What is wrong with the first line of a note, or None for a correct one or another line."""
    if not line.startswith(NOTE_START):
        return None
    if not NOTE_HEAD_RE.fullmatch(line):
        return "expected '> **Original bug, fixed in the decomp:** [ID](link to its row in retail_bugs_fixed.md)', with 'bugs' for several IDs"
    listed = (repo_root / BUG_LIST).read_text(encoding="utf-8")
    for bug, row in re.findall(LINK, line):
        if bug.lower() != row:
            return f"the link of {bug} leads to {row}"
        if f'id="{row}"' not in listed:
            return f"{bug} is not in {BUG_LIST}"
    return None
