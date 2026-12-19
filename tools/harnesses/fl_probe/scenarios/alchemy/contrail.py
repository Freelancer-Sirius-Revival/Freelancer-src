"""Make a short-lived copy of the Defender wing particles for scene_alchemy_contrail:
python -I contrail.py [<lifetime in seconds>] (default 0.25)."""

from pathlib import Path
import struct
import sys


def main() -> None:
    lifetime = float(sys.argv[1]) if len(sys.argv) > 1 else 0.25
    probe = Path(__file__).resolve().parents[2]
    original = probe.parents[2] / "DATA/FX/MISC/li_contrail.ale"
    data = bytearray(original.read_bytes())

    # Match the complete Emitter_InitLifeSpan property of the retail FxCubeEmitter.
    # One outer key at intensity 0, one animated key (time, value, in/out slopes).
    prop = struct.pack("<HIBBffHHffff", 0x0202, 0x0A635880, 4, 1, 0, 2, 0, 1,
                       0.002949, 0.398498, 0, 0)
    if data.count(prop) != 1:
        raise ValueError(f"Expected the retail Emitter_InitLifeSpan in {original}")
    struct.pack_into("<f", data, data.index(prop) + len(prop) - 12, lifetime)

    output = probe / ".out/alchemy/li_contrail.ale"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    print(output)


if __name__ == "__main__":
    main()
