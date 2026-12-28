"""Decodes the binary INI files (BINI) of the original game into text files that the game reads.

    python bini_to_text.py <file.ini> <new file.ini>
    python bini_to_text.py <folder> <new folder>

A folder is decoded with its subfolders; files that are already text are copied, files with other
endings are left out. An existing file is never overwritten. The script needs no other file of the
repository."""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path


def bini_to_text(data: bytes) -> str:
    """The text form of a data file: a binary INI file (`BINI` header) decoded, any other file
    as it is."""
    if data[:4] != b"BINI":
        return data.decode("latin1")
    strings = data[struct.unpack_from("<I", data, 8)[0]:]

    def text(offset: int) -> str:
        return strings[offset:strings.index(b"\0", offset)].decode("latin1")

    def number(kind: int, raw: bytes) -> str:
        if kind == 1:
            return str(struct.unpack("<i", raw)[0])
        value = struct.unpack("<f", raw)[0]
        for digits in range(6, 10):
            out = f"{value:.{digits}g}"
            if struct.pack("<f", float(out)) == raw:
                return out
        return repr(value)

    lines: list[str] = []
    pos, end = 12, struct.unpack_from("<I", data, 8)[0]
    while pos < end:
        name, count = struct.unpack_from("<HH", data, pos)
        pos += 4
        lines.append(f"[{text(name)}]")
        for _ in range(count):
            key, values = struct.unpack_from("<HB", data, pos)
            pos += 3
            parts = []
            for _ in range(values):
                kind, raw = data[pos], data[pos + 1:pos + 5]
                parts.append(text(struct.unpack("<I", raw)[0]) if kind == 3 else number(kind, raw))
                pos += 5
            lines.append(f"{text(key)} = {', '.join(parts)}" if parts else text(key))
        lines.append("")
    return "\r\n".join(lines) + "\r\n"


def decode(source: Path, target: Path) -> int:
    """Decodes source, a file or a folder, into target. Returns the number of files written."""
    if source.is_file():
        files = [(source, target)]
    else:
        files = [(path, target / path.relative_to(source))
                 for path in sorted(source.rglob("*")) if path.is_file() and path.suffix.lower() == ".ini"]
    for _, new in files:
        if new.exists():
            raise FileExistsError(f"{new} exists already")
    for path, new in files:
        new.parent.mkdir(parents=True, exist_ok=True)
        new.write_bytes(bini_to_text(path.read_bytes()).encode("latin1"))
    return len(files)


def main() -> int:
    parser = argparse.ArgumentParser(description="Decodes binary INI files (BINI) of Freelancer into text files.")
    parser.add_argument("source", type=Path, help="a binary INI file, or a folder with such files")
    parser.add_argument("target", type=Path, help="the new text file or folder")
    args = parser.parse_args()
    if not args.source.exists():
        parser.error(f"{args.source} does not exist")
    try:
        count = decode(args.source, args.target)
    except FileExistsError as error:
        parser.error(str(error))
    print(f"{count} file{'' if count == 1 else 's'} written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
