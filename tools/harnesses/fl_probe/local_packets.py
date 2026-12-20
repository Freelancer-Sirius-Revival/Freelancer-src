"""The single player packet trace (`[probe] local_packet_trace = true`): the `local_packet` lines of
a trace, written by probe/local_packets.cpp, one per packet that crosses rpclocal.dll, and the
comparison of two such traces (counts per direction, channel and opcode, then the packets in
order with their fields)."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Iterable

LOCAL_PACKET_EVENT = "local_packet"


def parse_local_packets(lines: Iterable[str]) -> list[dict[str, Any]]:
    """The `local_packet` events among JSON lines (other events and empty lines are skipped)."""
    packets = []
    for line in lines:
        line = line.strip()
        if not line:
            continue
        event = json.loads(line)
        if event.get("event") == LOCAL_PACKET_EVENT:
            packets.append(event)
    return packets


def read_local_packets(path: Path) -> list[dict[str, Any]]:
    """The `local_packet` events of a trace file or of a saved baseline."""
    return parse_local_packets(path.read_text(encoding="utf-8", errors="replace").splitlines())


def packet_kind(packet: dict[str, Any]) -> str:
    """`<dir> 0x<channel><opcode>`, e.g. `to_server 0x30001` (the FLPACKET_* value)."""
    packet_id = (int(packet.get("ch", 0)) << 16) | int(packet.get("op", 0))
    return f"{packet.get('dir')} 0x{packet_id:05x}"


def packet_counts(packets: list[dict[str, Any]]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for packet in packets:
        kind = packet_kind(packet)
        counts[kind] = counts.get(kind, 0) + 1
    return dict(sorted(counts.items()))


def _first_difference(a: Any, b: Any, path: str = "") -> str | None:
    """The path of the first value that differs between two parsed JSON values."""
    if isinstance(a, dict) and isinstance(b, dict):
        for key in list(a) + [k for k in b if k not in a]:
            if key not in a or key not in b:
                return f"{path}.{key}"
            sub = _first_difference(a[key], b[key], f"{path}.{key}")
            if sub is not None:
                return sub
        return None
    if isinstance(a, list) and isinstance(b, list):
        for index, (x, y) in enumerate(zip(a, b)):
            sub = _first_difference(x, y, f"{path}[{index}]")
            if sub is not None:
                return sub
        return None if len(a) == len(b) else f"{path}[{min(len(a), len(b))}] (length {len(a)} / {len(b)})"
    return None if a == b and type(a) is type(b) else (path or "value")


def _values(value: Any) -> list[Any]:
    """The leaf values of a parsed JSON value in order: members of objects and items of lists,
    without their names."""
    if isinstance(value, dict):
        return [leaf for item in value.values() for leaf in _values(item)]
    if isinstance(value, list):
        return [leaf for item in value for leaf in _values(item)]
    return [value]


def _compared(packet: dict[str, Any], frames: bool, values_only: bool = False) -> dict[str, Any]:
    """What two packets must agree in: all but the game time, and the frame only with `frames`.
    With `values_only` the class and the member names are left out: the direction, channel,
    opcode and the member values in order."""
    view = {k: v for k, v in packet.items() if k != "t" and (frames or k != "f")}
    if values_only:
        view.pop("type", None)
        view["fields"] = _values(view.get("fields"))
    return view


def compare_local_packets(packets_a: list[dict[str, Any]], packets_b: list[dict[str, Any]],
                          frames: bool = True, values_only: bool = False) -> dict[str, Any]:
    """Two runs' packets: the counts per kind, then the packets in order (direction, channel,
    opcode, class and fields, and the frame with `frames`; with `values_only` the member values
    in order without the class and member names). `same` when both agree; otherwise `index` is
    the first packet that differs (0-based) and `detail` says how."""
    counts_a, counts_b = packet_counts(packets_a), packet_counts(packets_b)
    result: dict[str, Any] = {
        "count_a": len(packets_a),
        "count_b": len(packets_b),
        "count_diffs": [(kind, counts_a.get(kind, 0), counts_b.get(kind, 0))
                        for kind in sorted(set(counts_a) | set(counts_b))
                        if counts_a.get(kind, 0) != counts_b.get(kind, 0)],
        "frames": frames,
        "values_only": values_only,
        "same": True,
    }
    for index, (a, b) in enumerate(zip(packets_a, packets_b)):
        view_a, view_b = _compared(a, frames, values_only), _compared(b, frames, values_only)
        if view_a != view_b:
            kind_a, kind_b = packet_kind(a), packet_kind(b)
            what = (f"{kind_a} / {kind_b}" if kind_a != kind_b
                    else f"{kind_a}, {_first_difference(view_a, view_b)} differs")
            result.update(same=False, index=index, a_packet=a, b_packet=b,
                          detail=f"packet {index + 1}: {what}")
            return result
    if len(packets_a) != len(packets_b):
        index = min(len(packets_a), len(packets_b))
        result.update(same=False, index=index,
                      a_packet=packets_a[index] if index < len(packets_a) else None,
                      b_packet=packets_b[index] if index < len(packets_b) else None,
                      detail=f"{'A' if index == len(packets_a) else 'B'} ends after {index} packets")
    return result


def format_local_packet_comparison(cmp: dict[str, Any]) -> str:
    counts = f"{cmp['count_a']} / {cmp['count_b']} packets"
    if cmp.get("values_only"):
        counts += ", values only"
    if cmp["same"]:
        return f"local packets: same ({counts})"
    lines = [f"local packets: differ ({counts}): {cmp['detail']}"]
    lines += [f"  {kind}: {count_a} / {count_b}" for kind, count_a, count_b in cmp["count_diffs"]]
    for label, key in (("A", "a_packet"), ("B", "b_packet")):
        packet = cmp.get(key)
        lines.append(f"  {label}: " + ("(none)" if packet is None else json.dumps(packet)))
    return "\n".join(lines)


def compare_local_packet_files(path_a: Path, path_b: Path, frames: bool = True,
                               values_only: bool = False) -> dict[str, Any] | None:
    """`compare_local_packets` of two traces or baselines; None when neither has local packets."""
    packets_a, packets_b = read_local_packets(path_a), read_local_packets(path_b)
    if not packets_a and not packets_b:
        return None
    return compare_local_packets(packets_a, packets_b, frames, values_only)


def save_local_packets(trace: Path, out: Path) -> int:
    """Writes the `local_packet` lines of a trace to `out` (a baseline), unchanged and in order;
    returns their number."""
    lines = [line.strip() for line in trace.read_text(encoding="utf-8", errors="replace").splitlines()
             if line.strip() and json.loads(line).get("event") == LOCAL_PACKET_EVENT]
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("".join(line + "\n" for line in lines), encoding="utf-8", newline="\n")
    return len(lines)
