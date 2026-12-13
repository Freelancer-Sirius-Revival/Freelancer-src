"""Checks for the static reference pages included in Explorer data."""

import json
import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.documents import write_documents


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

    def test_launcher_refresh(self):
        page = self.source("docs/re/audio.md", "# Audio\n")
        self.assertGreater(write_documents(self.root, self.out, only_if_changed=True), 0)
        self.assertEqual(write_documents(self.root, self.out, only_if_changed=True), 0)
        page.rename(page.with_name("sound.md"))
        self.assertGreater(write_documents(self.root, self.out, only_if_changed=True), 0)
        self.assertEqual(self.read("index.json")["files"], ["docs/re/sound.md"])
        self.assertFalse((self.out / "documents/docs/re/audio.md.json").exists())
