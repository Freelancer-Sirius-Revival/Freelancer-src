"""Pair scene_flight_response recordings and label them from the probe logs.

Run each variant into its own directory and save that run's .log.jsonl as
trace.jsonl beside flight.mp4 before starting the next one. Requires FFmpeg
with drawtext, libx264 and the Windows Arial font.
"""
import argparse
import json
import math
import subprocess
from pathlib import Path


def flight(folder):
    samples = {}
    for line in (folder / "trace.jsonl").read_text(encoding="utf-8").splitlines():
        e = json.loads(line)
        if e["event"] == "positions":
            for obj in e["objects"]:
                if obj["id"] == e["player_ship"]:
                    samples[e["frame"]] = obj["pos"]
        elif e["event"] == "key_down" and e["key"] == "W":
            start = e["frame"] - 2  # two game frames for the initial Space tap
        elif e["event"] in ("key_down", "key_up") and e["key"] == "TAB":
            if e["event"] == "key_down":
                boost = e["frame"]
            else:
                release = e["frame"]
        elif e["event"] == "video_stop":
            assert e["frame_clock"] and e["frames_written"] == e["frames_submitted"]
            frames = e["frames_written"]
    return samples, start, boost, release, frames


def label(text, x, y, color="white", when="1"):
    return (f"drawtext=fontfile='C\\:/Windows/Fonts/arialbd.ttf':fontsize=30:"
            f"text='{text}':fontcolor={color}:x={x}:y={y}:enable='{when}'")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["camera", "dust"])
    parser.add_argument("left", type=Path)
    parser.add_argument("right", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    run = flight(args.left)
    if run != flight(args.right):
        raise ValueError("Flight path, timing or frame count differs between runs")
    positions, start, boost, release, frames = run
    if args.mode == "camera":
        titles = ["Look-ahead    0.05 s", "Look-ahead    0.15 s"]
    else:
        titles = ["System dust    0", "System dust    500"]
    filters = [
        "[0:v]crop=720:720[l];[1:v]crop=720:720[r];[l][r]hstack,pad=1440:844:0:62:0x091725",
        "drawbox=x=718:y=62:w=4:h=720:color=0x091725:t=fill",
        label(titles[0], 24, 17, "0x70dcff"),
        label(titles[1], 744, 17, "0xffc270"),
    ]
    # The simulation runs at 60 Hz and the output at 30 fps.
    for a, b, text in [(start, boost, "Throttle up"), (boost, release, "Thruster on"),
                       (release, start + frames * 2, "Thruster off")]:
        filters.append(label(text, 24, 800, when=f"gte(n,{(a-start)/2})*lt(n,{(b-start)/2})"))
    # Whole-metre samples 0.1 s apart. Average over 0.4 s to reduce rounding noise.
    for f in range(start, start + frames * 2, 6):
        center = min(positions, key=lambda frame: abs(frame - f))
        a, b = max(min(positions), center - 12), min(max(positions), center + 12)
        speed = math.dist(positions[a], positions[b]) * 60 / (b - a)
        n = (f - start) // 2
        filters.append(label(f"Both ships   ~{speed:.0f} m/s", "w-tw-24", 800,
                             when=f"between(n,{n},{n+2})"))
    subprocess.run([args.ffmpeg, "-v", "error", "-y", "-i", args.left / "flight.mp4",
                    "-i", args.right / "flight.mp4", "-filter_complex", ",".join(filters),
                    "-c:v", "libx264", "-crf", "17", "-pix_fmt", "yuv420p",
                    "-movflags", "+faststart", args.output], check=True)


if __name__ == "__main__":
    main()
