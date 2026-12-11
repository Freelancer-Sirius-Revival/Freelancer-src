"""Unit tests for media_size: the pixel size of guide pictures and clips from their headers."""

from __future__ import annotations

import struct
import tempfile
import unittest
import zlib
from pathlib import Path

from tools.explorer.generator.media_size import media_size


def _png(width: int, height: int) -> bytes:
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    chunk = struct.pack(">I", len(ihdr)) + b"IHDR" + ihdr + struct.pack(">I", zlib.crc32(b"IHDR" + ihdr))
    return b"\x89PNG\r\n\x1a\n" + chunk


def _jpeg(width: int, height: int) -> bytes:
    app0 = b"\xff\xe0" + struct.pack(">H", 16) + b"JFIF\x00" + b"\x00" * 9
    dht = b"\xff\xc4" + struct.pack(">H", 4) + b"\x00\x00"
    sof = b"\xff\xc0" + struct.pack(">HBHHB", 11, 8, height, width, 1) + b"\x01\x11\x00"
    return b"\xff\xd8" + app0 + dht + sof


def _box(kind: bytes, body: bytes) -> bytes:
    return struct.pack(">I", 8 + len(body)) + kind + body


def _mp4(width: int, height: int) -> bytes:
    # Track header version 0: 76 bytes up to the size, then width and height in 16.16.
    tkhd = _box(b"tkhd", b"\x00" * 76 + struct.pack(">II", width << 16, height << 16))
    audio = _box(b"trak", _box(b"tkhd", b"\x00" * 84))
    video = _box(b"trak", tkhd)
    return _box(b"ftyp", b"isom\x00\x00\x02\x00") + _box(b"mdat", b"\x00" * 32) + _box(b"moov", audio + video)


class MediaSizeTest(unittest.TestCase):
    def check(self, name: str, data: bytes, expected):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / name
            path.write_bytes(data)
            self.assertEqual(media_size(path), expected)

    def test_png(self):
        self.check("a.png", _png(1600, 1090), (1600, 1090))

    def test_jpeg_skips_other_segments(self):
        self.check("a.jpg", _jpeg(1920, 1080), (1920, 1080))

    def test_gif(self):
        self.check("a.gif", b"GIF89a" + struct.pack("<HH", 320, 200) + b"\x00" * 8, (320, 200))

    def test_webp_extended(self):
        body = b"VP8X" + struct.pack("<I", 10) + b"\x00" * 4 + (959).to_bytes(3, "little") + (539).to_bytes(3, "little")
        self.check("a.webp", b"RIFF" + struct.pack("<I", 4 + len(body)) + b"WEBP" + body, (960, 540))

    def test_mp4_takes_the_track_with_a_size(self):
        self.check("a.mp4", _mp4(960, 540), (960, 540))

    def test_unknown_and_damaged_files_have_no_size(self):
        self.check("a.svg", b"<svg xmlns='http://www.w3.org/2000/svg'/>", None)
        self.check("b.png", b"\x89PNG\r\n\x1a\n\x00", None)


if __name__ == "__main__":
    unittest.main()
