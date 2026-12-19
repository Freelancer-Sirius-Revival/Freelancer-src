"""Launch handover and throttle bytes of a multiplayer run (mp_launch_handover.ini):
python -I tools/harnesses/fl_probe/launch_handover.py <out dir> [<label> ...].

Each label names one run of the scenario in <out dir> (`--label <label>`; `-` for a run without
a label; default `-`). Two tables in Markdown:

GA-211: the first 0.5 s after the server receives the client's first position report, every
25 ms up to 200 ms, then every 100 ms: the client's own ship (`ship_pos`, side client) and the server's copy of it (`ship_pos`,
side server, every server tick) of each run, as the offset in metres along the copy's forward
axis (`rc_handover` `forward`) from the first report's position. Each value is the last sample
at or before that moment (wall clock, `wall_ms`). The client's column is from the first run.

CB-137: for each phase of the first run, the ship's throttle (`ship_throttle`, log_throttle) and
the throttle bytes of the client's UPDATEOBJECT packets (packet trace, side client, id 0x0101).
The phase `launch` starts at the first packet; a step whose info starts with "PHASE <name>"
starts the phase <name>.

The original behaviour of GA-211 needs a build that has the switch [Fixes] launch_copy_on_path
(builds before it was removed): run the scenario with that build in `--bin`, once with
`--setting "[Fixes] launch_copy_on_path = false" --label original` and once with `= true`."""
import configparser
import json
import sys
from pathlib import Path

UPDATEOBJECT = 0x0101
MOMENTS_MS = list(range(0, 201, 25)) + [300, 400, 500]
SCENARIO = Path(__file__).resolve().parent / "scenarios" / "mp_launch_handover.ini"


def load(path: Path) -> list[dict]:
    return [json.loads(line) for line in path.open(encoding="utf-8") if line.strip()]


def run_files(out_dir: Path, label: str) -> dict[str, Path]:
    stem = "mp_launch_handover" + ("" if label == "-" else "." + label)
    return {kind: out_dir / f"{stem}.{kind}.jsonl"
            for kind in ("log", "trace", "server.log", "server.trace")}


def last_at(samples: list[tuple[float, float]], moment: float) -> float | None:
    value = None
    for at, offset in samples:
        if at > moment:
            break
        value = offset
    return value


def handover_tracks(files: dict[str, Path]):
    server_log = load(files["server.log"])
    handover = next(e for e in server_log if e["event"] == "rc_handover")
    forward = handover["forward"]
    server_trace = load(files["server.trace"])
    first = next(e for e in server_trace if e["event"] == "rc_set" and e["id"] == handover["id"])
    origin, start = first["pos"], first["wall_ms"]

    def along(pos):
        return sum((pos[axis] - origin[axis]) * forward[axis] for axis in range(3))

    copy = [(e["wall_ms"] - start, along(e["pos"])) for e in server_trace
            if e["event"] == "ship_pos" and e.get("side") == "server" and e["id"] == handover["id"]]
    client = [(e["wall_ms"] - start, along(e["pos"])) for e in load(files["trace"])
              if e["event"] == "ship_pos" and e.get("side") == "client"]
    return client, copy


def fmt(value: float | None) -> str:
    return "-" if value is None else f"{value:.1f}"


def handover_table(runs: dict[str, dict[str, Path]]) -> list[str]:
    tracks = {label: handover_tracks(files) for label, files in runs.items()}
    client = next(iter(tracks.values()))[0]
    names = ["no label" if label == "-" else label for label in tracks]
    lines = ["| ms after the first report | client's ship | " + " | ".join(f"server's copy, {n}" for n in names) + " |",
             "|" + "---:|" * (2 + len(names))]
    for moment in MOMENTS_MS:
        cells = [str(moment), fmt(last_at(client, moment))]
        cells += [fmt(last_at(copy, moment)) for _, copy in tracks.values()]
        lines.append("| " + " | ".join(cells) + " |")
    return lines


def phase_starts(trace: list[dict]) -> list[tuple[str, int]]:
    cp = configparser.ConfigParser(interpolation=None, strict=False, inline_comment_prefixes=None)
    cp.read(SCENARIO, encoding="utf-8")
    names = {int(sec[5:]): cp[sec].get("info", "")[6:].split(":")[0].strip()
             for sec in cp.sections()
             if sec.startswith("step_") and cp[sec].get("info", "").startswith("PHASE ")}
    return [(names[e["step"]], e["f"]) for e in trace if e["event"] == "step" and e["step"] in names]


def throttle_table(files: dict[str, Path]) -> list[str]:
    trace = load(files["trace"])
    packets = [e for e in trace if e["event"] == "packet" and e["side"] == "client"
               and e["id"] == UPDATEOBJECT and "throttle" in e]
    throttle = [(e["frame"], e["value"]) for e in load(files["log"]) if e["event"] == "ship_throttle"]
    starts = [("launch", packets[0]["f"] if packets else 0)] + phase_starts(trace)
    lines = ["| Phase | ship's throttle | UPDATEOBJECT sent | throttle bytes |", "|---|---|---:|---|"]
    for index, (name, begin) in enumerate(starts):
        end = starts[index + 1][1] if index + 1 < len(starts) else 1 << 30
        sent = [e["throttle"] for e in packets if begin <= e["f"] < end]
        before = [value for frame, value in throttle if frame < begin]
        values = ([before[-1]] if before else []) + [value for frame, value in throttle if begin <= frame < end]
        counts = {value: sent.count(value) for value in dict.fromkeys(sent)}
        shown = f"{values[0]:.3f}" if values and values[0] == values[-1] else f"{values[0]:.3f} to {values[-1]:.3f}"
        lines.append(f"| {name} | {shown if values else '-'} | {len(sent)} | "
                     + ", ".join(f"{value} ({count}x)" for value, count in counts.items()) + " |")
    return lines


def main() -> None:
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out_dir = Path(sys.argv[1])
    labels = sys.argv[2:] or ["-"]
    runs = {label: run_files(out_dir, label) for label in labels}
    print("GA-211: offset along the copy's forward axis from the first report (m)")
    print("\n".join(handover_table(runs)))
    print()
    print(f"CB-137: throttle bytes of the client's UPDATEOBJECT packets ({labels[0]})")
    print("\n".join(throttle_table(runs[labels[0]])))


if __name__ == "__main__":
    main()
