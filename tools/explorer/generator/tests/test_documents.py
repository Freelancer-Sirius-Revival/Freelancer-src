"""Checks for the static reference pages included in Explorer data."""

import json
import re
import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.documents import document_files, write_documents

REPOSITORY = Path(__file__).resolve().parents[4]


def heading_ids(page):
    """The section names of a guide, made as guide-headings.ts makes them."""
    text = re.sub(r"(?ms)^ *(```|~~~).*?^ *\1", "", page.read_text(encoding="utf-8-sig"))
    ids = []
    for heading in re.findall(r"(?m)^#{1,6} +(.+?)\s*$", text):
        heading = re.sub(r"\[+([^\]|]+)(?:\|[^\]]*)?\]+(?:\([^)]*\))?", r"\1", heading)
        base = re.sub(r"[^a-z0-9]+", "-", heading.lower()).strip("-") or "section"
        ids.append(base)
        ids.append(f"{base}-{ids.count(base)}")
    return ids


class RepositoryLinkTests(unittest.TestCase):
    def test_every_linked_document_has_a_page(self):
        guides = sorted((REPOSITORY / "docs/architecture").glob("*.md"))
        pages = {p.resolve() for p in [*document_files(REPOSITORY), *guides] if p.suffix == ".md"}
        missing = []
        for page in sorted(pages):
            text = re.sub(r"(?ms)^ *(```|~~~).*?^ *\1", "", page.read_text(encoding="utf-8-sig"))
            for link in re.findall(r"\]\(([^)\s#:]+\.md)(?:#[^)\s]*)?\)", text):
                if (page.parent / link).resolve() not in pages:
                    missing.append(f"{page.relative_to(REPOSITORY).as_posix()}: {link}")
        self.assertEqual(missing, [])

    def test_every_link_to_a_page_of_the_website_has_a_target(self):
        folders = {"guide": "architecture", "atlas": "atlas/subjects", "trail": "atlas/trails", "tree": "atlas/trees",
                   "module": "atlas/modules"}
        missing = []
        for page in sorted([*(REPOSITORY / "docs").rglob("*.md"), *REPOSITORY.glob("*.md")]):
            text = re.sub(r"(?ms)^ *(```|~~~).*?^ *\1", "", page.read_text(encoding="utf-8-sig"))
            text = re.sub(r"`[^`\n]*`", "code", text)
            for kind, slug, section in re.findall(r"\]\(#/(\w+)/([^)\s?]+)(?:\?section=([^)\s&]+))?[^)]*\)", text):
                if kind not in folders:
                    continue
                target = REPOSITORY / "docs" / folders[kind] / f"{slug}.md"
                if not target.is_file() or section and section not in heading_ids(target):
                    missing.append(f"{page.relative_to(REPOSITORY).as_posix()}: #/{kind}/{slug} {section}")
        self.assertEqual(missing, [])


class DocumentTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.out = self.root / "data"

    def source(self, name, content):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        return path

    def read(self, name):
        return json.loads((self.out / "documents" / name).read_text(encoding="utf-8"))

    def test_reference_copy(self):
        self.source("docs/README.md", "# Docs\n\n[Server](re/server.md#timing)")
        self.source("docs/re/server.md", "\ufeff# `Server.dll`\n\n## Timing")
        self.source("docs/ini/server.md", "# Settings\n")
        self.source("docs/architecture/README.md", "# Guide format\n")
        self.source("docs/architecture/game-loop.md", "# Already a guide")
        self.source("docs/atlas/subjects/ships.md", "# Already a system")
        self.source("docs/media/test.webp", "picture")
        self.source("bin/decomp_extended.ini", "[Graphics]")
        self.source("bin/other.ini", "outside the docs")
        write_documents(self.root, self.out)
        index = self.read("index.json")
        self.assertEqual({p["sourcePath"] for p in index["pages"]}, {
            "docs/README.md", "docs/re/server.md", "docs/ini/server.md",
            "docs/architecture/README.md", "bin/decomp_extended.ini",
        })
        self.assertEqual(self.read("docs/re/server.md.json"), {"title": "Server.dll", "content": "## Timing"})
        self.assertEqual(self.read("docs/README.md.json")["content"], "[Server](re/server.md#timing)")
        self.assertEqual((self.out / "documents/docs/media/test.webp").read_bytes(), b"picture")
        self.assertTrue(self.read("bin/decomp_extended.ini.json")["content"].startswith("```"))

    def test_search_includes_tables_examples_and_guide_text(self):
        self.source("docs/ini/audio.md", """# Sound settings

## `[Sound]`
| Key | Effect |
| --- | --- |
| `inactive_volume` | [Background audio](../deviations.md) |

```ini
# Example
inactive_volume = 0.5
```
## `[Sound]`
Another occurrence.
""")
        self.source("data/guides/index.json", '{"guides":[{"slug":"audio"}]}')
        self.source("data/guides/audio.json", json.dumps({
            "slug": "audio", "title": "Audio guide", "summary": "Overview",
            "blocks": [{"type": "markdown", "content": "## Gain\nAdjust **volume**."},
                       {"type": "media", "caption": "Example settings"},
                       {"type": "mermaid", "code": "flowchart LR"}],
        }))
        write_documents(self.root, self.out)
        doc, guide = self.read("search.json")
        self.assertEqual(doc["target"], "docs/ini/audio.md")
        self.assertEqual([s[0] for s in doc["sections"]], ["", "`[Sound]`", "`[Sound]`"])
        self.assertEqual(doc["sections"][1][1], "Key Effect\ninactive_volume Background audio\n# Example\ninactive_volume = 0.5")
        self.assertEqual(guide["kind"], "guide")
        self.assertEqual(guide["target"], "audio")
        self.assertEqual(guide["sections"], [["", "Overview"], ["Gain", "Adjust volume.\nExample settings"]])

    def test_launcher_upgrades_existing_document_folder(self):
        self.source("docs/README.md", "# Docs\n")
        write_documents(self.root, self.out)
        (self.out / "documents/search.json").unlink()
        self.assertGreater(write_documents(self.root, self.out, only_if_changed=True), 0)
        self.assertEqual(self.read("search.json")[0]["title"], "Docs")

    def test_launcher_refresh(self):
        page = self.source("docs/re/audio.md", "# Audio\n")
        self.assertGreater(write_documents(self.root, self.out, only_if_changed=True), 0)
        self.assertEqual(write_documents(self.root, self.out, only_if_changed=True), 0)
        page.rename(page.with_name("sound.md"))
        self.assertGreater(write_documents(self.root, self.out, only_if_changed=True), 0)
        self.assertEqual(self.read("index.json")["files"], ["docs/re/sound.md"])
        self.assertFalse((self.out / "documents/docs/re/audio.md.json").exists())
