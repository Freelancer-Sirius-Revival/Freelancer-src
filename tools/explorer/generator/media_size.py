"""Pixel size of a guide's picture or clip, read from the file header (standard library only).

The explorer sets the size on the page, so the space of a picture or clip is kept before its
bytes arrive. Formats: PNG, JPEG, GIF, WebP and MP4; any other file (SVG, WebM) has no size.
"""
from __future__ import annotations

import struct
from pathlib import Path


def media_size(path: Path) -> tuple[int, int] | None:
    """Width and height in pixels, or None when the format is not read or the file is damaged."""
    try:
        data = path.read_bytes()
    except OSError:
        return None
    try:
        if data.startswith(b"\x89PNG\r\n\x1a\n"):
            return struct.unpack(">II", data[16:24])
        if data.startswith(b"\xff\xd8"):
            return _jpeg_size(data)
        if data[:6] in (b"GIF87a", b"GIF89a"):
            return struct.unpack("<HH", data[6:10])
        if data[:4] == b"RIFF" and data[8:12] == b"WEBP":
            return _webp_size(data)
        if data[4:8] == b"ftyp":
            return _mp4_size(data)
    except (struct.error, IndexError, ValueError):
        return None
    return None


def _jpeg_size(data: bytes) -> tuple[int, int] | None:
    pos = 2
    while pos + 4 <= len(data):
        if data[pos] != 0xFF:
            return None
        marker = data[pos + 1]
        if marker == 0xFF:
            pos += 1
            continue
        length = struct.unpack(">H", data[pos + 2 : pos + 4])[0]
        # Start-of-frame markers carry height and width; C4, C8 and CC are other segments.
        if 0xC0 <= marker <= 0xCF and marker not in (0xC4, 0xC8, 0xCC):
            height, width = struct.unpack(">HH", data[pos + 5 : pos + 9])
            return width, height
        pos += 2 + length
    return None


def _webp_size(data: bytes) -> tuple[int, int] | None:
    chunk = data[12:16]
    if chunk == b"VP8X":
        width = 1 + int.from_bytes(data[24:27], "little")
        height = 1 + int.from_bytes(data[27:30], "little")
        return width, height
    if chunk == b"VP8 ":
        width, height = struct.unpack("<HH", data[26:30])
        return width & 0x3FFF, height & 0x3FFF
    if chunk == b"VP8L":
        bits = int.from_bytes(data[21:25], "little")
        return (bits & 0x3FFF) + 1, ((bits >> 14) & 0x3FFF) + 1
    return None


def _mp4_size(data: bytes) -> tuple[int, int] | None:
    """The size of the first track whose header names one (the video track)."""

    def boxes(start: int, end: int):
        pos = start
        while pos + 8 <= end:
            size, kind = struct.unpack(">I4s", data[pos : pos + 8])
            header = 8
            if size == 1:
                size = struct.unpack(">Q", data[pos + 8 : pos + 16])[0]
                header = 16
            elif size == 0:
                size = end - pos
            if size < header:
                return
            yield kind, pos + header, pos + size
            pos += size

    for kind, body, end in boxes(0, len(data)):
        if kind != b"moov":
            continue
        for trak_kind, trak_body, trak_end in boxes(body, end):
            if trak_kind != b"trak":
                continue
            for tk_kind, tk_body, _tk_end in boxes(trak_body, trak_end):
                if tk_kind != b"tkhd":
                    continue
                version = data[tk_body]
                # Width and height are 16.16 fixed point at the end of the track header.
                offset = tk_body + (88 if version == 1 else 76)
                width, height = struct.unpack(">II", data[offset : offset + 8])
                if width and height:
                    return width >> 16, height >> 16
    return None
