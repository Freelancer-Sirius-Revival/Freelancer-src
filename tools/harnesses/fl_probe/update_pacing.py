"""Pacing of the client's position updates in a multiplayer run (mp_position_updates.ini):
python -I tools/harnesses/fl_probe/update_pacing.py <out dir> <stem> <scenario.ini>.

Legs are taken from the scenario's step infos: a step whose info starts with "LEG <name>"
starts the leg <name>; the leg ends at the start of the first later step whose info starts
with "END <name>" (its end: the start of the step after it) or, without such a step, at the
start of the next step. For each leg: the client's UPDATEOBJECT sends (packet trace, side
client, id 0x0101): count, shortest and longest gap (client game time, s); the largest
distance between the client's own ship position and the server's position of the same ship
at the same wall-clock moment (server samples interpolated linearly), and the same at 1 s
steps for a reading by eye."""
import configparser
import json
import math
import sys
from pathlib import Path

UPDATEOBJECT = 0x0101


def load(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.open(encoding="utf-8") if line.strip()]


def legs_of(scenario: Path) -> list[tuple[str, int, int]]:
    cp = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=None)
    cp.read(scenario, encoding="utf-8")
    infos = {}
    for sec in cp.sections():
        if sec.startswith("step_"):
            infos[int(sec[5:])] = cp[sec].get("info", "")
    out = []
    for idx in sorted(infos):
        info = infos[idx]
        if not info.startswith("LEG "):
            continue
        name = info[4:].split(":")[0].strip()
        end = idx + 1
        for later in sorted(i for i in infos if i > idx):
            if f"END {name}" in infos[later]:
                end = later + 1
                break
        out.append((name, idx, end))
    return out


def interp(samples: list[tuple[float, list[float]]], wall: float):
    lo, hi = 0, len(samples) - 1
    if not samples or wall < samples[0][0] or wall > samples[-1][0]:
        return None
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if samples[mid][0] <= wall:
            lo = mid
        else:
            hi = mid
    (w0, p0), (w1, p1) = samples[lo], samples[hi]
    if w1 == w0:
        return p0
    a = (wall - w0) / (w1 - w0)
    return [p0[i] + (p1[i] - p0[i]) * a for i in range(3)]


def main() -> None:
    out_dir, stem, scenario = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    client = load(out_dir / f"{stem}.trace.jsonl")
    server = load(out_dir / f"{stem}.server.trace.jsonl")
    step_t = {e["step"]: e["t"] for e in client if e["event"] == "step"}
    sends = [e["t"] for e in client if e["event"] == "packet" and e.get("side") == "client" and e["id"] == UPDATEOBJECT]
    cpos = [(e["t"], e["wall_ms"], e["pos"]) for e in client if e["event"] == "ship_pos"]
    spos = [(e["wall_ms"], e["pos"]) for e in server if e["event"] == "ship_pos"]
    sgaps = [b[0] - a[0] for a, b in zip(spos, spos[1:])]
    result = {"server_samples": len(spos),
              "server_sample_gap_ms": [round(min(sgaps), 1), round(sum(sgaps) / len(sgaps), 1), round(max(sgaps), 1)] if sgaps else None}
    for name, s0, s1 in legs_of(scenario):
        if s0 not in step_t or s1 not in step_t:
            result[name] = "steps missing"
            continue
        t0, t1 = step_t[s0], step_t[s1]
        leg_sends = [t for t in sends if t0 <= t < t1]
        before = [t for t in sends if t < t0]
        gaps = [b - a for a, b in zip(leg_sends, leg_sends[1:])]
        first_gap = (leg_sends[0] - before[-1]) if leg_sends and before else None
        diffs = []
        for t, wall, pos in cpos:
            if not t0 <= t < t1:
                continue
            sp = interp(spos, wall)
            if sp is None:
                continue
            diffs.append((t, math.dist(pos, sp)))
        speed = None
        legpos = [(t, p) for t, w, p in cpos if t0 <= t < t1]
        if len(legpos) > 1:
            speed = math.dist(legpos[0][1], legpos[-1][1]) / (legpos[-1][0] - legpos[0][0])
        result[name] = {
            "t0": round(t0, 2), "t1": round(t1, 2), "seconds": round(t1 - t0, 2),
            "sends": len(leg_sends),
            "gap_min_s": round(min(gaps), 3) if gaps else None,
            "gap_max_s": round(max(gaps), 3) if gaps else None,
            "gap_before_first_s": round(first_gap, 3) if first_gap is not None else None,
            "mean_straight_speed_mps": round(speed, 1) if speed is not None else None,
            "pos_samples": len(diffs),
            "max_diff_m": round(max(d for _, d in diffs), 2) if diffs else None,
            "mean_diff_m": round(sum(d for _, d in diffs) / len(diffs), 2) if diffs else None,
            "diff_each_s": [round(d, 1) for _, d in diffs[::10]],
        }
    print(json.dumps(result, indent=1))


if __name__ == "__main__":
    main()
