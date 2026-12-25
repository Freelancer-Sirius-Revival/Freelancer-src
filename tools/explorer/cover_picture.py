"""Replaces the picture inside the cover of a guide.

    python -I tools/explorer/cover_picture.py docs/architecture/media/<slug>/cover.svg <picture.jpg>

A cover is an SVG with the picture embedded, because a browser loads no other file from an SVG that
an <img> shows. Use a JPEG of 960 x 540 pixels.
"""

import base64
import re
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    cover, picture = Path(sys.argv[1]), Path(sys.argv[2])
    data = picture.read_bytes()
    if not data.startswith(b"\xff\xd8"):
        print(f"{picture} is not a JPEG")
        return 1
    encoded = base64.b64encode(data).decode("ascii")
    svg, count = re.subn(r'href="data:image/jpeg;base64,[^"]*"',
                         f'href="data:image/jpeg;base64,{encoded}"', cover.read_text(encoding="utf-8"))
    if count != 1:
        print(f"{cover} has {count} embedded pictures, one is needed")
        return 1
    cover.write_text(svg, encoding="utf-8", newline="\n")
    print(f"{cover}: {len(data) // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
