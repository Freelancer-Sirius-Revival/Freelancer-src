"""Capture the asteroid and nebula guide in a disposable profile.

From the repo root, run python tools/harnesses/fl_probe/field_comparison.py
with --bin bin and --ffmpeg PATH. Requires a local installation, a build with
symbols and FFmpeg with drawtext and libx264. Review the output under
.out/fields/media before replacing guide media and updating draw numbers.
--only <name>, ... runs only the named captures (tau31_frame, tau37_frame, orinoco,
tau31_full, tau31_far, malvinas, tau31_scale1, tau31_scale3) and assembles what they
produce. The frames and clips use [Asteroids] distance_scale = 1; tau31_scale1 and
tau31_scale3 are screenshots from the camera of the Tau-31 frame with distance_scale 1 and
3 (the default), joined into tau31_distance_scale.png.
"""
import argparse
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys

PROBE = Path(__file__).resolve().parent
SCENARIOS = PROBE / "scenarios"

CLOUD_START = (-5200, 600, 26740)
CLOUD_SPEED = 300

HEADER = """[probe]
tier = guide
title = Asteroid fields, billboards and nebulae
purpose = Compare distant billboards with nearby field geometry.
max_seconds = 160
freelancer_ini = [Developer] allow_multiple_instances = true
freelancer_ini = [Login] name = SinglePlayer
freelancer_ini = [Login] char = fl_probe_pilot
decomp_extended = [Paths] folders_beside_game = true
decomp_extended = [Paths] documents_folder = field_profile
decomp_extended = [Asteroids] distance_scale = {scale}
stage_file = {pilot}.fl -> field_profile/Freelancer/Accts/SinglePlayer/field.fl
stage_file = field_perf.ini -> field_profile/Freelancer/PerfOptions.ini
virtual_clock = 60
virtual_clock_pace = none
seed = 7
random_population = false
player_invulnerable = true
fault_log = true
window_size = 1280, 720
trace = true
trace_interval = 0.1
"""

START = ["wait_control\ncontrol = HUD_Status\ntimeout = 50",
         "wait_state\nanimation = none\ntimeout = 30", "interface\nhide = true", "wait\nseconds = 2"]


def prepare(work):
    (work / "field_perf.ini").write_text("""[PerfVersion]
version = 5
[PerfCount]
count = 6
[PerfOptions]
cockpit = 0.00
Asteroids = 1.00
Nebula = 1.00
star_sphere = 1.00
SunEffect = 1.00
skip_transition_scripts = 1.00
[Display]
size = 1280, 720
color_bpp = 32
""")
    # Use a disposable Starflier pilot in each system.
    save = (SCENARIOS / "sysanatomy/open_space_save.fl").read_bytes()
    save = save.replace(b"li_fighter", b"ge_fighter").replace(b"ge_lf_engine_01", b"ge_gf1_engine_01")
    for name, system, pos in [("ice", "Bw10", "17300, 1000, 19300"),
                              ("rocks", "Ew01", "-5400, 500, 11800"),
                              ("cross", "Ew01", "-5200, 600, 28900"),
                              ("theta", "Ew04", "-5000, 5500, -2000")]:
        pilot = save.replace(b"system = Li01", b"system = " + system.encode())
        (work / (name + ".fl")).write_bytes(pilot.replace(b"pos = -15000, 0, -10000", b"pos = " + pos.encode()))


def capture(work, binary, name, pilot, pos, speed=0, seconds=0, hide_rocks=False, look_at=None, scale=1,
            shot=False):
    x, y, z = pos
    scenario = HEADER.format(pilot=pilot, scale=scale)
    if hide_rocks:
        scenario += "decomp_extended = [Asteroids] draw_near_field = false\n"
    tx, ty, tz = look_at or (x, y, z - 1)
    camera = f"camera\nmode = free\npos = {x}, {y}, {z}\nlook_at = {tx}, {ty}, {tz}"
    if speed:
        steps = [camera + f"\nvelocity = 0, 0, -{speed}",
                 "video_start\nclock = frames\nwidth = 1280\nheight = 720\nbitrate = 9000000\n"
                 "annotate = false\npath = flight.mp4", f"wait\nseconds = {seconds}", "video_stop"]
    elif shot:
        steps = [camera, "wait\nseconds = 0.6", "screenshot\npath = view.png"]
    else:
        settle = 1.5 if pilot == "theta" else 0.6
        steps = [camera, f"wait\nseconds = {settle}",
                 "frame_dissect\nthumb_width = 800\nthumb_height = 450\nthumb_quality = 78\n"
                 "annotate = false\nstage_overlays = true"]
    if pilot == "cross":
        # Fog follows the game camera. Keep the simulation just behind the probe view.
        steps[:0] = ["key_tap\nkey = SHIFT+W", "wait_state\nspeed_above = 290\ntimeout = 20",
                     "wait\nseconds = 3.2"]
    for i, action in enumerate(START + steps + ["quit"]):
        scenario += f"\n[step_{i}]\naction = {action}\n"
    if not speed and not shot:
        scenario += "\n[expect]\nframe_dissect.ok = true\n"
    path = work / (name + ".ini")
    path.write_text(scenario)
    subprocess.run([sys.executable, "-I", str(PROBE), "run", str(path), "--bin", binary,
                    "--label", "fields", "--out-dir", str(work / ("out-" + name))], check=True)


def check_system(name, expected):
    trace = PROBE / ".out" / name / (name + ".fields.trace.jsonl")
    with trace.open(encoding="utf-8") as lines:
        systems = {event["system"] for event in map(json.loads, lines) if event["event"] == "player"}
    if systems != {expected}:
        raise ValueError(f"{name}: expected system {expected}, recorded {systems}")


def check_clip(name, seconds):
    log = PROBE / ".out" / name / (name + ".fields.log.jsonl")
    events = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
    stop = next(e for e in events if e["event"] == "video_stop")
    if not stop["frame_clock"] or not (stop["frames_written"] == stop["frames_submitted"] == seconds * 30):
        raise ValueError(f"{name}: incomplete capture")
    return next(e["frame"] for e in events if e["event"] == "camera" and e["ok"])


def assemble(work, ffmpeg, names):
    # CreateID of the system nickname in UNIVERSE/universe.ini.
    systems = {"tau31_frame": 2610157064, "tau31_full": 2610157064, "tau31_far": 2610157064,  # Bw10
               "tau31_scale1": 2610157064, "tau31_scale3": 2610157064,
               "tau37_frame": 3148857860, "malvinas": 3148857860,  # Ew01
               "orinoco": 2611955204}  # Ew04
    for name in names:
        check_system(name, systems[name])
    if {"tau31_full", "tau31_far"} <= names and check_clip("tau31_full", 7) != check_clip("tau31_far", 7):
        raise ValueError("Camera start frames differ")
    if "malvinas" in names:
        check_clip("malvinas", 9)
    out = work / "media"
    out.mkdir(exist_ok=True)
    for name, folder in [("tau31_frame", "tau-31"), ("tau37_frame", "tau-37"), ("orinoco", "omicron-theta")]:
        if name not in names:
            continue
        target = out / folder
        shutil.copytree(work / ("out-" + name), target)
        # The scenario is generated locally. Link to its reproducible source.
        path = target / "frame.json"
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        data["capture"]["scenario"] = "tools/harnesses/fl_probe/field_comparison.py"
        path.write_text(json.dumps(data, separators=(",", ":")) + "\n", encoding="utf-8")

    if {"tau31_scale1", "tau31_scale3"} <= names:
        scale_pair(work, ffmpeg, out)
    encode_clips(work, ffmpeg, out, names)


def scale_pair(work, ffmpeg, out):
    title = r"drawtext=fontfile='C\:/Windows/Fonts/arialbd.ttf':fontsize=28:y=16:"
    pair = ("[0:v]scale=960:540[l];[1:v]scale=960:540[r];[l][r]hstack,pad=1924:600:0:60:0x091725,"
            "drawbox=x=960:y=60:w=4:h=540:color=0x091725:t=fill,"
            + title + "text='Tau-31   /   distance_scale = 1':fontcolor=0xffc270:x=24,"
            + title + "text='Tau-31   /   distance_scale = 3 (default)':fontcolor=0x70dcff:x=988")
    subprocess.run([ffmpeg, "-y", "-i", work / "out-tau31_scale1/view.png", "-i", work / "out-tau31_scale3/view.png",
                    "-filter_complex", pair, "-frames:v", "1", out / "tau31_distance_scale.png"], check=True)


def encode_clips(work, ffmpeg, out, names):
    title = r"drawtext=fontfile='C\:/Windows/Fonts/arialbd.ttf':fontsize=28:y=16:"
    pair = ("[0:v]crop=720:720[l];[1:v]crop=720:720[r];[l][r]hstack,pad=1440:780:0:60:0x091725,"
            "drawbox=x=718:y=60:w=4:h=720:color=0x091725:t=fill,"
            + title + "text='Tau-31   /   All layers':fontcolor=0x70dcff:x=24,"
            + title + "text='Tau-31   /   Static ice meshes hidden':fontcolor=0xffc270:x=744")
    encode = ["-an", "-c:v", "libx264", "-crf", "18", "-pix_fmt", "yuv420p", "-movflags", "+faststart"]
    if {"tau31_full", "tau31_far"} <= names:
        subprocess.run([ffmpeg, "-i", work / "out-tau31_full/flight.mp4", "-i", work / "out-tau31_far/flight.mp4",
                        "-filter_complex", pair, *encode, out / "ice.mp4"], check=True)
    if "malvinas" not in names:
        return
    # Intersect the camera path with Zone_Ew01_Malvinas_asteroids, an axis-aligned ellipsoid.
    x, y, z = CLOUD_START
    boundary_z = 17393 + 8000 * math.sqrt(1 - ((x + 1789) / 18000)**2 - (y / 8000)**2)
    entry = (z - boundary_z) / CLOUD_SPEED
    cloud = ("pad=1280:780:0:60:0x091725,"
             + title + "text='Tau-37   /   Malvinas cloud':fontcolor=0x70dcff:x=24,"
             + title + f"text='Outside asteroid zone':fontcolor=white:x=w-tw-24:enable='lt(t,{entry})',"
             + title + f"text='Inside asteroid zone':fontcolor=0xffc270:x=w-tw-24:enable='gte(t,{entry})'")
    subprocess.run([ffmpeg, "-i", work / "out-malvinas/flight.mp4", "-vf", cloud,
                    *encode, out / "cloud.mp4"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", default="bin")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--work", type=Path, default=PROBE / ".out/fields")
    parser.add_argument("--only", default="", help="comma-separated capture names")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    if (args.work / "media").exists():
        parser.error("Choose a fresh --work directory to avoid overwriting a previous capture")
    prepare(args.work)
    ice = (17300, 1100, 19300)
    captures = {
        "tau31_frame": dict(pilot="ice", pos=ice),
        "tau37_frame": dict(pilot="rocks", pos=(-5400, 600, 11800)),
        "orinoco": dict(pilot="theta", pos=(54000, 10000, 0), look_at=(21500, 0, 0)),
        "tau31_full": dict(pilot="ice", pos=ice, speed=240, seconds=7),
        "tau31_far": dict(pilot="ice", pos=ice, speed=240, seconds=7, hide_rocks=True),
        "malvinas": dict(pilot="cross", pos=CLOUD_START, speed=CLOUD_SPEED, seconds=9),
        "tau31_scale1": dict(pilot="ice", pos=ice, shot=True),
        "tau31_scale3": dict(pilot="ice", pos=ice, shot=True, scale=3),
    }
    names = {name.strip() for name in args.only.split(",") if name.strip()} or set(captures)
    if names - set(captures):
        parser.error(f"Unknown capture: {', '.join(sorted(names - set(captures)))}")
    for name, values in captures.items():
        if name in names:
            capture(args.work, args.bin, name, **values)
    assemble(args.work, shutil.which(args.ffmpeg) or str(Path(args.ffmpeg).resolve()), names)


if __name__ == "__main__":
    main()
