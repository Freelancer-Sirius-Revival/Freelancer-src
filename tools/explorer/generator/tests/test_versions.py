"""The version list of the published site."""
from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from tools.explorer.generator.cli import main


class Versions(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.site = Path(folder.name)

    def add_page(self, folder: Path) -> None:
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "index.html").write_text("", encoding="utf-8")

    def test_each_version_lists_both(self) -> None:
        self.add_page(self.site)
        self.add_page(self.site / "master")
        self.assertEqual(main(["versions", str(self.site), "--release", "1.2"]), 0)
        for folder, current, urls in ((self.site, "1.2", ["./", "./master/"]),
                                      (self.site / "master", "master", ["../", "./"])):
            listed = json.loads((folder / "data" / "versions.json").read_text(encoding="utf-8"))
            self.assertEqual(listed["current"], current)
            self.assertEqual([entry["name"] for entry in listed["versions"]], ["1.2", "master"])
            self.assertEqual([entry["url"] for entry in listed["versions"]], urls)

    def test_site_without_master_is_refused(self) -> None:
        self.add_page(self.site)
        self.assertEqual(main(["versions", str(self.site), "--release", "1.2"]), 1)


if __name__ == "__main__":
    unittest.main()
