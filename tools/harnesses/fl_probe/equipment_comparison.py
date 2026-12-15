"""Capture the equipment dealer guide from a local game installation.

From the repo root, with the client and probe built:
python -m tools.harnesses.fl_probe.equipment_comparison --ffmpeg ffmpeg

Requires FFmpeg with drawtext, -/filter_complex, libx264 and Windows Arial.
The runner stages the INIs and profiles. Only rendered media goes under docs.
"""
import argparse
import json
import math
import re
import subprocess
import sys
from pathlib import Path

from .flight_comparison import label
from .runner import PACKAGE_DIR as PROBE, REPO_ROOT, bini_to_text


SCENARIOS = PROBE / "scenarios"
WORK = PROBE / ".out" / "upgrades"
MEDIA = REPO_ROOT / "docs/architecture/media/engine-and-light-upgrades"


def good(nickname, price, name_id):
    return f"""[Good]
nickname = {nickname}
equipment = {nickname}
category = equipment
price = {price}
combinable = false
item_icon = equipment\\models\\commodities\\nn_icons\\equipicon_engine.3db
ids_name = {name_id}
ids_info = {name_id + 1000}

"""


def prepare():
    # Keep stock sounds and effects without checking the game data into the repo.
    equipment = REPO_ROOT / "DATA/EQUIPMENT"
    engines = bini_to_text((equipment / "engine_equip.ini").read_bytes()).replace("\r", "")
    engine = next(section for section in re.split(r"(?m)(?=^\[)", engines)
                  if "nickname = ge_lf_engine_01\n" in section)
    for field, value in [("nickname", "guide_engine"), ("max_force", 72000), ("cruise_charge_time", 2)]:
        engine, count = re.subn(rf"(?m)^{field} = .*", f"{field} = {value}", engine)
        if count != 1:
            raise ValueError(f"Expected one {field} in ge_lf_engine_01")
    (WORK / "engine.ini").write_text(engine, encoding="ascii")
    goods = good("ge_le_engine_01", 2000, 263688) + good("guide_engine", 1250, 263687)
    (WORK / "good.ini").write_text(goods, encoding="ascii")
    (WORK / "market.ini").write_text("""[BaseGood]
base = Li01_01_base
MarketGood = guide_engine, 0, -1, 10, 10, 0, 1
MarketGood = ge_le_engine_01, 0, -1, 0, 0, 1, 1
""", encoding="ascii")

    perf = (SCENARIOS / "regress/repair_perf.ini").read_text().replace("count = 1", "count = 4")
    perf = perf.replace("[PerfOptions]", """[PerfOptions]
cockpit = 0.00
star_sphere = 1.00
space_dust_detail = 1.00""")
    (WORK / "perf.ini").write_text(perf, encoding="ascii")

    space = (SCENARIOS / "shipanatomy/li_elite_save.fl").read_text().replace("infinite_power", "li_elite_power01")
    (WORK / "stock.fl").write_text(space, encoding="ascii")
    (WORK / "tuned.fl").write_text(space.replace("ge_le_engine_01", "guide_engine"), encoding="ascii")
    lamps = space.replace("SlowSmallBlue, HpRunningLight03", "guide_lamp, HpRunningLight03")
    (WORK / "lamps.fl").write_text(lamps, encoding="ascii")
    lamp = """[Light]
nickname = guide_lamp
inherit = SmallBlue
ids_name = 263751
color = 255, 75, 15
bulb_size = 0.12
glow_size = 0.9
"""
    timing = "avg_delay = 2\nblink_duration = 3\n"
    (WORK / "tint_lamp.ini").write_text(lamp + timing, encoding="ascii")
    glow = "glow_color = 255, 75, 15\nmin_color = 64, 15, 0\n"
    (WORK / "glow_lamp.ini").write_text(lamp + glow + timing, encoding="ascii")

    docked = (SCENARIOS / "regress/repair_save.fl").read_text().replace("money = 2000", "money = 15000")
    loadout = space[space.index("ship_archetype"):space.index("equip = armor_scale_2")]
    loadout = loadout.replace("ge_s_scanner_02", "ge_s_scanner_01")
    loadout += "".join(f"equip = SlowSmallBlue, HpRunningLight0{i}\n" for i in range(1, 5))
    loadout += "equip = LargeWhiteSpecial, HpHeadlight\n"
    loadout += "equip = DockingLightRedSmall, HpDockLight01\nequip = DockingLightRedSmall, HpDockLight02\n\n"
    trial = docked[:docked.index("ship_archetype")] + loadout + docked[docked.index("[Time]"):]
    (WORK / "trial.fl").write_text(trial, encoding="ascii")


def capture(name, save, steps, extra=""):
    scenario = WORK / f"upgrade_{name}.ini"
    header = f"""[probe]
tier = guide
title = Defender equipment upgrades
max_seconds = 120
freelancer_ini = [Developer] allow_multiple_instances = true
freelancer_ini = [Login] name = SinglePlayer
freelancer_ini = [Login] char = fl_probe_pilot
decomp_extended = [Paths] folders_beside_game = true
decomp_extended = [Paths] documents_folder = upgrade_{name}_profile
stage_file = {save}.fl -> upgrade_{name}_profile/Freelancer/Accts/SinglePlayer/fl_probe_repair.fl
stage_file = perf.ini -> upgrade_{name}_profile/Freelancer/PerfOptions.ini
virtual_clock = 60
virtual_clock_pace = none
seed = 7
window_size = 1280, 960
video_width = 1280
video_height = 960
video_bitrate = 9000000
video_fps = 30
decomp_extended = [Inventory] extra_equipment_stats = true
decomp_extended = [Interface] base_bar_animation_time = 0.3
trace = true
trace_interval = 0.1
fault_log = true
random_population = false
data_append = engine.ini -> EQUIPMENT/engine_equip.ini
data_file = good.ini -> EQUIPMENT/engine_good.ini
data_append = market.ini -> EQUIPMENT/market_misc.ini
{extra}
"""
    actions = "".join(f"\n[step_{i}]\naction = {action}\n" for i, action in enumerate(steps + ["quit"]))
    scenario.write_text(header + actions, encoding="utf-8")
    subprocess.run([sys.executable, "-I", PROBE, "run", scenario, "--bin", REPO_ROOT / "bin",
                    "--label", "equip", "--out-dir", WORK / f"out-{name}"], check=True, cwd=REPO_ROOT)


def record():
    def wait(seconds):
        return f"wait\nseconds = {seconds}"

    def click(x, y):
        return f"mouse_click\nat = {x / 1280:.6f}, {y / 960:.6f}"

    def video(name):
        return f"video_start\nclock = frames\nannotate = false\npath = {name}.mp4"

    escape = "key_tap\nkey = ESCAPE"
    away = "mouse_move\nto = 0.54, 0.10\nseconds = 0.1"
    capture("purchase", "trial", [
        "wait_event\nevent = entered_base\ntimeout = 60", "wait_state\nanimation = none\ntimeout = 30",
        "mouse_click\ncontrol_parent = NavBar\ncontrol_data = 0x528\nregion = 0.35, 0.01, 0.65, 0.08\ntimeout = 12",
        "wait_event\nevent = animation_started\ntimeout = 15", wait(0.65), escape, wait(2),
        click(742, 115), wait(0.65), escape, wait(3),
        video("dealer"), click(342, 610), wait(0.9), click(1050, 288), wait(1), away,
        wait(1), click(640, 230), wait(1.45),
        # EquipToggle1 is at the top left of the icon. The rest of the row just selects it.
        click(67, 267), wait(1.3), click(256, 331), wait(0.7), away, wait(1.5),
        "video_stop",
    ])
    space = ("virtual_input = true\n"
             f"stage_file = {SCENARIOS / 'shipanatomy/calm_msn.ini'} -> fl_probe_msn/shipanatomy_calm.ini\n")
    ready = ["wait_control\ncontrol = HUD_Status\ntimeout = 30",
             "wait_state\nanimation = none\nhud_pick = free\ntimeout = 30", wait(2)]
    for name in ("stock", "tuned"):
        capture(name, name, ready + [
            "key_tap\nkey = CTRL+V", wait(1), "interface\nhide = true", wait(1), video("flight"),
            "key_down\nkey = W", wait(3.5), "key_up\nkey = W", "key_tap\nkey = SHIFT+W", wait(7), "video_stop",
        ], space)
    for name in ("standard", "tint", "glow"):
        extra = "" if name == "standard" else f"data_append = {name}_lamp.ini -> EQUIPMENT/light_equip.ini\n"
        capture(name, "stock" if name == "standard" else "lamps", ready + [
            "interface\nhide = true", "camera\nmode = orbit\ntarget = player\ndistance = 16\nyaw = 0\npitch = 15",
            wait(0.35), "screenshot\npath = light.png",
        ], space + extra)


def flight(name):
    name = "upgrade_" + name
    logs = PROBE / ".out" / name
    events = (logs / f"{name}.equip.log.jsonl").read_text(encoding="utf-8").splitlines()
    events = [json.loads(line) for line in events]
    start = next(e["frame"] for e in events if e["event"] == "key_down" and e["key"] == "W")
    cruise = next(e["frame"] for e in events if e.get("key") == "SHIFT+W")
    stop = next(e for e in events if e["event"] == "video_stop")
    if not stop["frame_clock"] or stop["frames_written"] != stop["frames_submitted"]:
        raise ValueError(f"{name} dropped frames")

    # Only the player is present at the start. Keep its ID even if other ships arrive.
    speed = {}
    player = None
    with (logs / f"{name}.equip.trace.jsonl").open(encoding="utf-8") as trace:
        for line in trace:
            state = json.loads(line)
            if state["event"] != "state" or not state["objs"]:
                continue
            if player is None:
                player = state["objs"][0]["id"]
            for obj in state["objs"]:
                if obj["id"] == player:
                    speed[state["f"] - start] = math.hypot(*obj["vel"])
    return cruise - start, stop["frames_written"], speed


def compose(ffmpeg, work, media, inputs, graph, output, video=False):
    script = work / "filters.txt"
    script.write_text(graph, encoding="ascii")
    args = [ffmpeg, "-v", "error", "-y"]
    for path in inputs:
        args.extend(["-i", path])
    args.extend(["-/filter_complex", script])
    if video:
        args.extend(["-c:v", "libx264", "-crf", "18", "-pix_fmt", "yuv420p", "-movflags", "+faststart"])
    else:
        args.extend(["-frames:v", "1", "-update", "1"])
    subprocess.run([*args, media / output], check=True)


def compare_flights(ffmpeg, work, media):
    names = ["stock", "tuned"]
    runs = [flight(name) for name in names]
    if runs[0][:2] != runs[1][:2]:
        raise ValueError("Cruise commands or video lengths differ")
    cruise, frames = runs[0][:2]
    filters = [
        "[0:v]crop=680:526[l];[1:v]crop=680:526[r];[l][r]hstack,pad=1360:698:0:70:0x091725",
        "drawbox=x=678:y=70:w=4:h=526:color=0x091725:t=fill",
    ]
    for i, (title, color, charge) in enumerate([("Stock engine", "0x70dcff", 5), ("Test engine", "0xffc270", 2)]):
        x = i * 680 + 24
        filters.append(label(f"{title}    /    {charge} s charge", x, 18, color))
        samples = runs[i][2]
        # Check the overlays against the trace before giving a recording the stock or upgrade label.
        expected = 80 if i == 0 else 120
        at_cruise = min(samples, key=lambda tick: abs(tick - cruise))
        if abs(samples[at_cruise] - expected) > 1:
            raise ValueError(f"{title} did not reach {expected} m/s before cruise")
        onset = next((t for t in sorted(samples) if t > cruise and samples[t] > expected + 5), None)
        if onset is None or not charge <= (onset - cruise) / 60 <= charge + 0.5:
            raise ValueError(f"{title} did not accelerate after the expected charge time")
        filters.append(f"drawbox=x={x}:y=666:w=630:h=10:c=0x28455b:t=fill")
        # Two simulation ticks per picture. Hold each trace sample for three pictures.
        for n in range(0, frames, 3):
            tick = min(samples, key=lambda f: abs(f - n * 2))
            if abs(tick - n * 2) > 6:
                raise ValueError("Trace does not cover the flight")
            when = f"between(n,{n},{n+2})"
            filters.append(label(f"{samples[tick]:.0f} m/s", x + 477, 615, color, when))
            width = round(630 * samples[tick] / 300)
            if width:
                filters.append(f"drawbox=x={x}:y=666:w={width}:h=10:c={color}:t=fill:enable='{when}'")
        for a, b, text in [(0, cruise, "Full throttle"), (cruise, cruise + charge * 60, "Charging cruise"),
                           (cruise + charge * 60, frames * 2, "Cruise")]:
            filters.append(label(text, x, 615, when=f"gte(n,{a/2})*lt(n,{b/2})"))
    compose(ffmpeg, work, media, [work / f"out-{name}" / "flight.mp4" for name in names],
            ",".join(filters), "engine-flight.mp4", video=True)


def render(ffmpeg):
    folder = WORK / "out-purchase"
    compose(ffmpeg, WORK, MEDIA, [folder / "dealer.mp4"], "crop=1280:810:0:150", "dealer.mp4", video=True)
    compare_flights(ffmpeg, WORK, MEDIA)
    inputs = [WORK / f"out-{name}" / "light.png" for name in ("standard", "tint", "glow")]
    crops = "".join(f"[{i}:v]crop=720:180:280:365[p{i}];" for i in range(3))
    graph = crops + "[p0][p1][p2]vstack=inputs=3,pad=1100:540:380:0:0x091725"
    for i, (title, subtitle) in enumerate([("SlowSmallBlue", "Stock bulb and glow"),
                                           ("color", "Orange bulb, blue glow"),
                                           ("color + glow_color", "Orange bulb and glow")]):
        graph += "," + label(title, 24, 180 * i + 48, "0x70dcff" if i == 0 else "0xffc270")
        graph += "," + label(subtitle, 24, 180 * i + 95)
    compose(ffmpeg, WORK, MEDIA, inputs, graph, "light-colors.png")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--render-only", action="store_true", help="reuse the six existing probe runs")
    args = parser.parse_args()
    if not args.render_only:
        WORK.mkdir(parents=True, exist_ok=True)
        prepare()
        record()
    render(Path(args.ffmpeg).resolve() if Path(args.ffmpeg).is_file() else args.ffmpeg)
