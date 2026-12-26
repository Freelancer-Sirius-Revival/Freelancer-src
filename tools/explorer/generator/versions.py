"""The versions of the published site, for the version selector: `data/versions.json`.

The site has the latest release at its root and master in `master/`. The workflow offers a release
only if its tag has this file.
"""
from __future__ import annotations

import json
from pathlib import Path

MASTER = "master"


def write_versions(data_dir: Path, current: str = MASTER, versions: list[dict[str, str]] | None = None) -> None:
    """current: the branch or tag that data_dir was made from. Without versions there is no selector."""
    data_dir.mkdir(parents=True, exist_ok=True)
    text = json.dumps({"current": current, "versions": versions or []}, indent=1)
    (data_dir / "versions.json").write_text(text, encoding="utf-8")


def write_site_versions(site: Path, release: str) -> None:
    """The addresses are relative to the folder of each version."""
    def entries(release_url: str, master_url: str) -> list[dict[str, str]]:
        return [
            {"name": release, "group": "Latest release", "url": release_url},
            {"name": MASTER, "group": "Development", "url": master_url},
        ]

    write_versions(site / "data", release, entries("./", "./master/"))
    write_versions(site / MASTER / "data", MASTER, entries("../", "./"))
