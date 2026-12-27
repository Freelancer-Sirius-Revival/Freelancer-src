"""The original mission scripts (`DATA/MISSIONS/*/<name>.ini`): a reader, the `story.*` checks of a
scenario and two reports.

    python -m tools.harnesses.fl_probe.mission_script table [<script> ...]
    python -m tools.harnesses.fl_probe.mission_script coverage <log.jsonl> [<script>]

`table` lists the triggers, conditions and actions of the scripts and the names that Content.dll
knows and no script uses. `coverage` compares the trigger events of a run (`test_plugin =
story_server`) with the script: what did not fire, and why.

The checks read the script from the DATA folder at the time of the run, so a scenario names
triggers only and holds no copy of a mission."""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

# The trigger events carry the frame in which the probe wrote them. A trigger that fires is
# reported at once; the states of the others are read once per frame, so they may be one later.
FRAME_SLACK = 1
# Seconds that a Cnd_Timer may fire early, because its first heartbeat has the time since the last
# one, also the part before the activation, and late, because it waits for a heartbeat.
TIMER_EARLY = 0.25
TIMER_LATE = 0.25


@dataclass
class Trigger:
    name: str
    condition: str = ""
    condition_values: list[str] = field(default_factory=list)
    actions: list[tuple[str, list[str]]] = field(default_factory=list)
    initially_active: bool = False
    repeatable: bool = False

    def targets(self, action: str) -> list[str]:
        """The triggers that the lines `action` name (Act_ActTrig, Act_DeactTrig)."""
        return [values[0].lower() for name, values in self.actions if name == action and values]


@dataclass
class MissionScript:
    name: str
    triggers: dict[str, Trigger] = field(default_factory=dict)
    objectives: dict[str, int] = field(default_factory=dict)  # nickname -> string id
    dialogs: dict[str, list[str]] = field(default_factory=dict)  # nickname -> lines

    def lines_sent_by(self, trigger: Trigger) -> list[str]:
        """The voice lines that the trigger starts."""
        lines: list[str] = []
        for name, values in trigger.actions:
            if name == "Act_SendComm" and len(values) > 2:
                lines.append(values[2].lower())
            elif name == "Act_EtherComm" and len(values) > 3:
                lines.append(values[3].lower())
            elif name == "Act_StartDialog" and values:
                lines += self.dialogs.get(values[0].lower(), [])
        return lines


def _name(key: str) -> str:
    """A condition or action with one spelling: the scripts mix upper and lower case."""
    prefix, _, rest = key.partition("_")
    return f"{prefix.capitalize()}_{rest}"


def parse_mission(text: str, name: str) -> MissionScript:
    """The triggers, objectives and dialogs of a mission script in text form. As in the game, a
    second trigger of the same name is ignored and a further condition replaces the first."""
    script = MissionScript(name)
    section = ""
    nickname = ""
    trigger: Trigger | None = None
    spelling: dict[str, str] = {}
    for raw in text.splitlines():
        line = raw.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("["):
            section = line.strip("[]").strip().lower()
            nickname = ""
            trigger = None
            continue
        key, _, value = line.partition("=")
        key = key.strip()
        values = [part.strip() for part in value.split(",")] if value.strip() else []
        lower = key.lower()
        if lower == "nickname" and values:
            nickname = values[0].lower()
            if section == "trigger" and nickname not in script.triggers:
                trigger = script.triggers[nickname] = Trigger(nickname)
        elif section == "nnobjective" and lower == "type" and len(values) > 1:
            text_id = values[1] if values[0].lower() == "ids" else values[2] if len(values) > 2 else ""
            if text_id.isdigit():
                script.objectives[nickname] = int(text_id)
        elif section == "dialog" and lower == "line" and len(values) > 2:
            script.dialogs.setdefault(nickname, []).append(values[2].lower())
        elif trigger is not None and lower.startswith(("cnd_", "act_")):
            known = spelling.setdefault(lower, _name(key))
            if lower.startswith("cnd_"):
                trigger.condition, trigger.condition_values = known, values
            else:
                trigger.actions.append((known, values))
        elif trigger is not None and lower == "initstate":
            trigger.initially_active = bool(values) and values[0].lower() == "active"
        elif trigger is not None and lower == "repeatable":
            trigger.repeatable = bool(values) and values[0].lower() == "true"
    # A trigger without a condition is not loaded.
    script.triggers = {key: item for key, item in script.triggers.items() if item.condition}
    return script


def corrections_source(repo_root: Path) -> str:
    return (repo_root / "src/Game/Content/Missions/MissionCorrections.cpp").read_text(encoding="latin1")


def add_corrections(script: MissionScript, source: str) -> None:
    """Adds the actions and triggers that Content.dll adds to the original script, from the tables in
    `source` (corrections_source)."""
    for path, trigger, _, line in re.findall(r'\{"([^"]+)",\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)"\}', source):
        if path.lower().endswith(f"\\{script.name}.ini") and trigger.lower() in script.triggers:
            key, _, value = line.partition("=")
            values = [part.strip() for part in value.split(",")]
            script.triggers[trigger.lower()].actions.append((_name(key.strip()), values))
    # {path, nickname, "line\n" "line\n" "line"}
    for path, trigger, lines in re.findall(r'\{"([^"]+)",\s*"([^"]+)",\s*("(?:[^"]+"\s*")+[^"]+")\}', source):
        if path.lower().endswith(f"\\{script.name}.ini"):
            text = "".join(re.findall(r'"([^"]+)"', lines)).replace("\\n", "\n")
            added = parse_mission(f"[Trigger]\nnickname = {trigger}\n{text}", script.name)
            script.triggers.update(added.triggers)


def name_added_triggers(script: MissionScript, events: list[dict[str, Any]]) -> None:
    """Gives the triggers of the script their names in `events`. The probe knows only the names in the
    file and writes the id of an added trigger."""
    names = {f"0x{nickname_id(name):08x}": name for name in script.triggers}
    for event in events:
        if event.get("event") == "trigger":
            event["name"] = names.get(event.get("name", ""), event.get("name", ""))


def _id_table() -> list[int]:
    table = []
    for value in range(256):
        for _ in range(8):
            value = value >> 1 ^ (0xA001 << 14 if value & 1 else 0)
        table.append(value)
    return table


_ID_TABLE = _id_table()


def nickname_id(name: str) -> int:
    """The id of a nickname as CreateID (Common.dll) makes it, for the numbers in a save."""
    crc = 0
    for char in name.lower().encode("latin-1"):
        crc = crc >> 8 ^ _ID_TABLE[(crc ^ char) & 0xFF]
    return int.from_bytes(crc.to_bytes(4, "little"), "big") >> 2 | 0x80000000


def find_script(data_dir: Path, name: str) -> Path | None:
    """`DATA/MISSIONS/*/<name>.ini`, case ignored."""
    for folder in sorted((data_dir / "MISSIONS").iterdir()):
        if folder.is_dir():
            for path in folder.glob("*.ini"):
                if path.stem.lower() == name.lower():
                    return path
    return None


# ---- Start of a mission from a save ----


@dataclass(frozen=True)
class StoryStart:
    controller: str  # `Mission` in [StoryInfo]
    stage: int  # `MissionNum`: the mission is loaded and not yet accepted (StoryChapter)
    base: str  # where the player reads the offer
    rank: int  # the level that a player has reached by then


STORY_STARTS = {
    "m01a": StoryStart("Mission_01a", 1, "Li01_01_Base", 0),
    "m01b": StoryStart("Mission_01b", 3, "Li01_02_Base", 1),
    "m02": StoryStart("Mission_02", 7, "Li01_01_Base", 3),
    "m03": StoryStart("Mission_03", 10, "Li01_01_Base", 5),
    "m04": StoryStart("Mission_04", 13, "Li01_01_Base", 7),
    "m05": StoryStart("Mission_05", 16, "Br03_01_Base", 9),
    "m06": StoryStart("Mission_06", 19, "Br05_01_Base", 11),
    "m07": StoryStart("Mission_07", 22, "Br04_01_Base", 12),
    "m08": StoryStart("Mission_08", 25, "Ku01_05_Base", 14),
    "m09": StoryStart("Mission_09", 28, "Ku06_01_Base", 16),
    "m10": StoryStart("Mission_10", 31, "Ku06_01_Base", 17),
    "m11": StoryStart("Mission_11", 34, "Li04_06_Base", 17),
    "m12": StoryStart("Mission_12", 37, "Li01_15_Base", 17),
    "m13": StoryStart("Mission_13", 40, "St01_01_Base", 17),
}


# The save points (Act_Save) that a run can start with: the system of the ship and its position, or
# the base. A trigger with Cnd_PlayerLaunch sets the position itself (Act_SetInitialPlayerPos). One
# with Cnd_SpaceEnter comes too late for that: the ship starts where the save has it.
SAVE_POINTS = {
    ("m01a", "saveit"): "Li01, -34680, -110, -26410",
    ("m01a", "w_tutorialsave"): "Li01, 3953, -200, -50300",
    ("m01b", "bse_save"): "Li01_02_Base",
    ("m01b", "key_save_debris_field"): "Li01, 57710, -576, -68758",
    ("m01b", "key_save_locate_base"): "Li01, 46300, 300, -66115",
    ("m01b", "key_save_back_to_pitts"): "Li01, 55371, 0, -51358",
    ("m02", "key_save_first_save_game"): "Li01, -28936, 0, -29266",
    ("m02", "key_save_fly_to_debris"): "Li03, 6640, 0, 83346",
    ("m02", "key_save_scan_ashcroft"): "Li03, -32678, 0, 37083",
    ("m02", "key_save_jump_new_york"): "Li03, -21245, 0, 58956",
    ("m03", "launch_key_save_passage_entrance"): "Li02",
    ("m03", "launch_key_save_to_willard_battle"): "Li02",
    ("m04", "key_save_station_attack"): "Li01",
    ("m05", "key_save_to_sprague"): "Bw01, -19439, -274, -14726",
    ("m05", "key_save_leaving_sprague"): "Bw01",
    ("m05", "key_save_battleship"): "Br03, 67434, 74, -45322",
    ("m06", "winner"): "Br05, -11231, 0, -11180",
    ("m06", "glor_leave_save"): "Br05_02_Base",
    ("m07", "launch_key_save_after_agents"): "Br04",
    ("m07", "launch_key_save_after_stokes"): "Br04",
    ("m07", "launch_key_save_to_broken_tradelane"): "Bw10",
    ("m07", "launch_key_save_outside_shinkaku"): "Bw09",
    ("m07", "launch_key_save_at_fleet_battle"): "Bw09",
    ("m09", "key_save_at_ryuku"): "Ku07, -52600, 0, 7600",
    ("m09", "launch_key_save_escape"): "Ku07",
    ("m10", "key_save_post-holstein"): "Rh04",
    ("m10", "save_post-bund"): "Rh04",
    ("m10", "key_save_hamburg"): "Rh02",
    ("m11", "key_save_buffalo"): "Li01_12_Base",
    ("m11", "rendez"): "Li01, 60436, -384, 19823",
    ("m11", "key_save_akescape"): "Li05",
    ("m12", "key_to_core"): "St02c",
    ("m13", "key_save_land_osiris"): "St01",
}


# The reputations that a mission gives the player before its save points (Act_SetRep). They decide who
# is hostile after the load.
SAVE_POINT_REPUTATIONS = {
    "m10": {"fc_bd_grp": "0.6"},
    "m11": {"li_lsf_grp": "-1", "li_p_grp": "-1", "li_n_grp": "-1", "fc_ln_grp": "-1", "fc_rn_grp": "-1",
            "fc_or_grp": "0.6", "fc_lr_grp": "0.6"},
    "m12": {"fc_or_grp": "1", "li_lsf_grp": "1", "li_p_grp": "1", "li_n_grp": "1"},
    "m13": {"fc_or_grp": "0.6", "li_lsf_grp": "0.6", "li_n_grp": "0.6"},
}


def start_save(save: str, start_name: str) -> str:
    """The save `save` (plain text, on a base) changed so that the mission `start_name` starts with
    it, or with `<mission>, <trigger>` goes on at that save point."""
    mission, _, trigger = (part.strip().lower() for part in start_name.partition(","))
    start = STORY_STARTS.get(mission)
    if start is None:
        raise ValueError(f"story_start {start_name}: one of {', '.join(STORY_STARTS)}")
    changed = {"rank": str(start.rank), "system": start.base.partition("_")[0], "base": start.base}
    story = [f"Mission = {start.controller}", f"MissionNum = {start.stage}", "delta_worth = -1"]
    state: list[str] = []
    position = ""
    reputations: dict[str, str] = {}
    if trigger:
        if (mission, trigger) not in SAVE_POINTS:
            raise ValueError(f"story_start {start_name}: one of {', '.join(map(', '.join, SAVE_POINTS))}")
        place, _, position = SAVE_POINTS[mission, trigger].partition(",")
        base = place if "_" in place else None
        changed = {"rank": str(start.rank), "system": place.partition("_")[0], "base": base}
        reputations = SAVE_POINT_REPUTATIONS.get(mission, {})
        story[1] = f"MissionNum = {start.stage + 1}"
        state = ["[MissionState]", "mission_accepted = 1", "", "[TriggerSave]", f"trigger = {nickname_id(trigger)}", ""]
    lines: list[str] = []
    section = ""
    for line in save.splitlines():
        text = line.strip()
        if text.startswith("["):
            section = text.strip("[]").lower()
            if section == "storyinfo":
                lines += state
            lines.append(line)
            if section == "storyinfo":
                lines += ["ship_bought = false", *story, ""]
            continue
        key = text.partition("=")[0].strip().lower()
        if section == "storyinfo":
            continue
        if section == "player" and key in changed:
            line = f"{key} = {changed[key]}" if changed[key] is not None else f"pos = {position.strip() or '0, 0, 0'}"
        elif section == "player" and key == "house":
            group = text.rpartition(",")[2].strip().lower()
            line = f"house = {reputations[group]}, {group}" if group in reputations else line
        lines.append(line)
    return "\r\n".join(lines) + "\r\n"


# ---- Checks of a run ----


def trigger_events(events: list[dict[str, Any]], mission: str) -> list[dict[str, Any]]:
    return [ev for ev in events if ev.get("event") == "trigger" and ev.get("mission") == mission]


def first_mission(events: list[dict[str, Any]]) -> str:
    """The script of the first mission of the run, "" when there is none."""
    return next((str(ev.get("mission", "")) for ev in events if ev.get("event") == "story_mission"), "")


def split_loads(events: list[dict[str, Any]], mission: str) -> list[list[dict[str, Any]]]:
    """The events in parts, one for each time that the mission was loaded. A part begins behind the
    last trigger event of the part before it, because texts of a start come before its first event."""
    parts: list[list[dict[str, Any]]] = [[]]
    end = 0  # behind the last event of the mission in the present part
    started = False
    for event in events:
        ours = event.get("mission") == mission and event.get("event") in ("story_mission", "trigger",
                                                                          "story_mission_end")
        if ours and event.get("event") == "story_mission":
            if started:
                parts.append(parts[-1][end:])
                del parts[-2][end:]
            started = True
        parts[-1].append(event)
        if ours:
            end = len(parts[-1])
    return parts


class RunCheck:
    """Follows the trigger events of one mission and compares them with the script. `before`: the
    check of the same mission before a saved game was loaded in the run. `from_save`: the run
    starts with a saved game of another run, which can hold every trigger."""

    def __init__(self, events: list[dict[str, Any]], script: MissionScript, fps: float,
                 before: RunCheck | None = None, from_save: bool = False) -> None:
        self.script = script
        # The triggers that a saved game can start with: that of an Act_Save, or all active ones.
        self.saved = {name for item in script.triggers.values() for name in item.targets("Act_Save")}
        if before is not None:
            self.saved |= before.seen_active
        if from_save:
            self.saved |= set(script.triggers)
        self.seen_active: set[str] = set(before.seen_active) if before is not None else set()
        self.fps = fps
        self.problems: list[str] = []
        self.state = {name: "inactive" for name in script.triggers}
        self.changes: dict[str, list[tuple[int, str]]] = {name: [(-10, "inactive")] for name in script.triggers}
        self.on_tick: dict[str, int] = {}
        self.lines: set[str] = set()
        self.events = trigger_events(events, script.name)
        self.fired = [(int(ev.get("frame", 0)), script.triggers[str(ev.get("name"))]) for ev in self.events
                      if ev.get("change") == "fired" and ev.get("name") in script.triggers]
        # A repeatable trigger is reported a limited number of times: it may fire at any later time.
        self.silent_since = {str(ev.get("name")): int(ev.get("frame", 0)) for ev in self.events if ev.get("last")}
        self.texts = [(int(ev.get("frame", 0)), str(ev.get("event")), ev.get("text_id")) for ev in events
                      if ev.get("event") in ("mission_objectives", "mission_message")]
        # The mission has run for a few frames when the plugin finds it.
        self.start_frame = next((int(ev.get("frame", 0)) for ev in events if ev.get("event") == "story_mission"
                                 and ev.get("mission") == script.name), 0)
        self.end_frame = next((int(ev.get("frame", 0)) for ev in events if ev.get("event") == "story_mission_end"
                               and ev.get("mission") == script.name), None)

    def report(self, frame: int, text: str) -> None:
        self.problems.append(f"frame {frame}: {text}")

    def set_state(self, name: str, state: str, frame: int) -> None:
        self.state[name] = state
        self.changes[name].append((frame, state))

    def states_near(self, name: str, frame: int) -> set[str]:
        """The states that the trigger had from the frame before to the frame after."""
        found: set[str] = set()
        for index, (start, state) in enumerate(self.changes[name]):
            following = self.changes[name][index + 1][0] if index + 1 < len(self.changes[name]) else frame + 10
            if start <= frame + FRAME_SLACK and following >= frame - FRAME_SLACK:
                found.add(state)
        return found

    def named_by_fired(self, action: str, name: str, frame: int) -> bool:
        """Whether a trigger that fired at that time has the line `action = name`."""
        return any((abs(fired_frame - frame) <= FRAME_SLACK or self.silent_since.get(trigger.name, frame) < frame)
                   and name in trigger.targets(action) for fired_frame, trigger in self.fired)

    def named_before_start(self, name: str, frame: int) -> bool:
        """Whether a trigger can have activated it before the plugin found the mission: a trigger that
        fired and became active again in these frames is only reported as active. A saved game starts
        with the triggers that it names."""
        return frame <= self.start_frame + FRAME_SLACK and (name in self.saved or any(
            self.state[trigger.name] == "active" and name in trigger.targets("Act_ActTrig")
            for trigger in self.script.triggers.values()))

    def check_timer(self, trigger: Trigger, event: dict[str, Any], frame: int) -> None:
        values = [float(value) for value in trigger.condition_values[:2] if re.fullmatch(r"-?[\d.]+(e-?\d+)?", value)]
        if not values or trigger.name not in self.on_tick or "tick" not in event:
            return
        waited = (int(event["tick"]) - self.on_tick[trigger.name]) / self.fps
        only_in_space = any(value.upper() == "RUN_IN_SPACE_ONLY" for value in trigger.condition_values)
        if waited < min(values) - TIMER_EARLY or (waited > max(values) + TIMER_LATE and not only_in_space):
            self.report(frame, f"{trigger.name} fired {waited:.2f} s after its activation, "
                               f"Cnd_Timer = {', '.join(trigger.condition_values)}")

    def check_condition(self, trigger: Trigger, event: dict[str, Any], frame: int) -> None:
        if trigger.condition.lower() == "cnd_timer":
            self.check_timer(trigger, event, frame)
        elif trigger.condition.lower() == "cnd_commcomplete" and trigger.condition_values:
            line = trigger.condition_values[0].lower()
            senders = [item for item in self.script.triggers.values() if line in self.script.lines_sent_by(item)]
            if senders and line not in self.lines:
                self.report(frame, f"{trigger.name} fired at the end of {line}, which no fired trigger has sent")

    def follow(self) -> None:
        for event in self.events:
            name = str(event.get("name", "")).lower()
            frame = int(event.get("frame", 0))
            trigger = self.script.triggers.get(name)
            if trigger is None:
                self.report(frame, f"{name} is not in the script")
                continue
            change = event.get("change")
            if change == "on":
                if not (trigger.initially_active or self.named_by_fired("Act_ActTrig", name, frame)
                        or self.named_before_start(name, frame)):
                    self.report(frame, f"{name} became active, and no trigger that fired names it in Act_ActTrig")
                self.set_state(name, "active", frame)
                self.seen_active.add(name)
                self.on_tick[name] = int(event.get("tick", 0))
            elif change == "off":
                if not self.named_by_fired("Act_DeactTrig", name, frame):
                    self.report(frame, f"{name} became inactive, and no trigger that fired names it in Act_DeactTrig")
                self.set_state(name, "inactive", frame)
            elif change == "fired":
                self.check_condition(trigger, event, frame)
                self.set_state(name, "complete", frame)
                if trigger.repeatable:
                    self.set_state(name, "active", frame)
                    self.on_tick[name] = int(event.get("tick", 0))
                self.lines.update(self.script.lines_sent_by(trigger))
                # Deactivated and activated by the same trigger: the plugin reports no change.
                for restarted in set(trigger.targets("Act_DeactTrig")) & set(trigger.targets("Act_ActTrig")):
                    if self.state.get(restarted) == "active":
                        self.on_tick[restarted] = int(event.get("tick", 0))

    def check_effects(self) -> None:
        """What the actions of the fired triggers must have caused."""
        for frame, trigger in self.fired:
            self.check_watch(frame, trigger)
            # The end of the mission removes the triggers before they can be read again.
            if self.end_frame is not None and frame >= self.end_frame - FRAME_SLACK:
                continue
            for name in trigger.targets("Act_ActTrig"):
                if name not in self.script.triggers:
                    continue
                active = {"active", "complete"} & self.states_near(name, frame)
                if not active and not self.named_by_fired("Act_DeactTrig", name, frame):
                    self.report(frame, f"{trigger.name} fired, and {name} did not become active")
            for name in trigger.targets("Act_DeactTrig"):
                if name not in self.script.triggers:
                    continue
                # Act_ActTrig of the same frame restarts the trigger: its state stays "active".
                if (self.states_near(name, frame) == {"active"}
                        and not self.named_by_fired("Act_ActTrig", name, frame)):
                    self.report(frame, f"{trigger.name} fired, and {name} stayed active")
            self.check_texts(frame, trigger)

    def text_near(self, event: str, text_id: int, frame: int) -> bool:
        earliest = 0 if frame <= self.start_frame else frame - FRAME_SLACK
        return any(kind == event and found == text_id and earliest <= at <= frame + FRAME_SLACK
                   for at, kind, found in self.texts)

    def check_texts(self, frame: int, trigger: Trigger) -> None:
        for name, values in trigger.actions:
            if name.lower() == "act_setnnobj" and values and values[0].lower() in self.script.objectives:
                text_id = self.script.objectives[values[0].lower()]
                if not self.text_near("mission_objectives", text_id, frame):
                    self.report(frame, f"{trigger.name} fired, and the objective {values[0]} ({text_id}) was not sent")
            elif name.lower() == "act_nnids" and values and values[0].isdigit():
                if not self.text_near("mission_message", int(values[0]), frame):
                    self.report(frame, f"{trigger.name} fired, and the message {values[0]} was not sent")

    def check_watch(self, frame: int, trigger: Trigger) -> None:
        if trigger.condition.lower() != "cnd_watchtrigger" or len(trigger.condition_values) < 2:
            return
        name, wanted = trigger.condition_values[0].lower(), trigger.condition_values[1].upper()
        if name not in self.script.triggers:
            return
        states = {"ON": {"active"}, "OFF": {"inactive", "complete"}, "COMPLETE": {"complete"}}.get(wanted)
        if states is not None and not states & self.states_near(name, frame):
            self.report(frame, f"{trigger.name} fired, and {name} was not {wanted}")

    def active_at_end(self) -> list[str]:
        return sorted(name for name, state in self.state.items() if state == "active")


def follow_script(events: list[dict[str, Any]], script: MissionScript, fps: float,
                  from_save: bool = False) -> RunCheck:
    """Compares the run with the script. Every activation, deactivation, firing, objective and
    message must have its cause in a trigger that fired, and every fired trigger must have had its
    effects; `problems` lists what does not fit. A run that loads a saved game of the mission is
    compared in parts, and the result has the state at its end."""
    check: RunCheck | None = None
    for part in split_loads(events, script.name):
        before, check = check, RunCheck(part, script, fps, check, from_save)
        check.follow()
        check.check_effects()
        if before is not None:
            check.problems = before.problems + check.problems
            check.fired = before.fired + check.fired
            check.events = before.events + check.events
    assert check is not None
    return check


def _names(value: str) -> list[str]:
    return [name.strip().lower() for name in value.split(",") if name.strip()]


def checked_mission(events: list[dict[str, Any]], checks: list[tuple[str, str]]) -> str:
    """The mission of the `story.*` entries: the value of `story.script`, or the first of the run."""
    return next((value.strip().lower() for key, value in checks if key == "story.script"), first_mission(events))


def check_story(events: list[dict[str, Any]], checks: list[tuple[str, str]], script: MissionScript,
                fps: float, from_save: bool = False) -> list[dict[str, Any]]:
    """Evaluate the `story.*` entries of `[expect]` for the mission `script` of the run:

    - `story.script = <script>`: the run follows the script (follow_script).
    - `story.order = <trigger>, ...`: the triggers fired in this order. A further `story.order`
      goes on behind the last trigger of the one before it.
    - `story.fired`, `story.not_fired = <trigger>, ...`: each fired; none fired.
    - `story.active_at_end = <trigger>, ...`: no other trigger was active when the mission last ended."""
    mission = script.name
    results: list[dict[str, Any]] = []

    def add(key: str, expected: str, observed: Any, ok: bool) -> None:
        results.append({"key": key, "expected": expected, "observed": observed, "ok": ok})

    if not script.triggers:
        add("story.script", mission, "no such script in DATA\\MISSIONS", False)
        return results
    fired = [str(ev.get("name", "")).lower() for ev in trigger_events(events, mission) if ev.get("change") == "fired"]
    ended = next((ev for ev in reversed(events) if ev.get("event") == "story_mission_end"
                  and ev.get("mission") == mission), None)
    position = 0
    for key, expected in checks:
        names = _names(expected)
        unknown = [name for name in names if name not in script.triggers]
        if key != "story.script" and unknown:
            add(key, expected, f"not in the script: {', '.join(unknown)}", False)
        elif key == "story.script":
            check = follow_script(events, script, fps, from_save)
            if not fired:
                add(key, expected, "no trigger fired", False)
            else:
                add(key, expected, "; ".join(check.problems[:5]) if check.problems else f"{len(fired)} triggers fired",
                    not check.problems)
        elif key == "story.order":
            missing = ""
            for name in names:
                if name not in fired[position:]:
                    missing = name
                    break
                position = fired.index(name, position) + 1
            add(key, expected, f"{missing} did not fire here" if missing else "in order", not missing)
        elif key == "story.fired":
            missing_names = [name for name in names if name not in fired]
            add(key, expected, f"did not fire: {', '.join(missing_names)}" if missing_names else "all fired",
                not missing_names)
        elif key == "story.not_fired":
            found = [name for name in names if name in fired]
            add(key, expected, f"fired: {', '.join(found)}" if found else "none fired", not found)
        elif key == "story.active_at_end":
            if ended is None:
                add(key, expected, "the mission did not end", False)
                continue
            left = [name for name in ended.get("active", []) if name not in names]
            add(key, expected, f"also active: {', '.join(left)}" if left else "no other", not left)
        else:
            add(key, expected, "unknown story check", False)
    return results


# ---- Reports ----


def engine_names(repo_root: Path) -> set[str]:
    """The conditions and actions that Content.dll reads."""
    source = (repo_root / "src/Game/Content/Missions/MissionScript.cpp").read_text(encoding="latin1")
    return set(re.findall(r'\{"((?:Cnd|Act)_\w+)"', source))


def reachable(script: MissionScript) -> set[str]:
    """The triggers that a run of the mission can activate: those with InitState = ACTIVE, the ones
    of Act_Save, which a saved game starts with, and all that these activate."""
    pending = [name for name, item in script.triggers.items() if item.initially_active]
    for item in script.triggers.values():
        pending += item.targets("Act_Save")
    found: set[str] = set()
    while pending:
        name = pending.pop()
        if name in found or name not in script.triggers:
            continue
        found.add(name)
        pending += script.triggers[name].targets("Act_ActTrig")
    return found


def usage(script: MissionScript, names: set[str]) -> Counter[str]:
    """How often the triggers `names` use each condition and action."""
    counts: Counter[str] = Counter()
    for name in names:
        trigger = script.triggers[name]
        counts[trigger.condition] += 1
        counts.update(action for action, _ in trigger.actions)
    return counts


def _folded(counts: Counter[str], known: set[str]) -> Counter[str]:
    """The counts under the spelling of Content.dll."""
    spelling = {name.lower(): name for name in known}
    folded: Counter[str] = Counter()
    for name, count in counts.items():
        folded[spelling.get(name.lower(), name)] += count
    return folded


def print_table(scripts: list[MissionScript], known: set[str]) -> None:
    total: Counter[str] = Counter()
    for script in scripts:
        live = reachable(script)
        counts = _folded(usage(script, live), known)
        total.update(counts)
        print(f"{script.name}: {len(script.triggers)} triggers, {len(live)} reachable, "
              f"{sum(item.repeatable for item in script.triggers.values())} repeatable")
        for prefix, title in (("Cnd_", "conditions"), ("Act_", "actions")):
            text = ", ".join(f"{name[4:]} {count}" for name, count in sorted(counts.items()) if name.startswith(prefix))
            print(f"  {title}: {text}")
    print(f"not used by these scripts: {', '.join(sorted(known - set(total))) or 'none'}")
    print(f"not known to Content.dll: {', '.join(sorted(set(total) - known)) or 'none'}")


def print_coverage(events: list[dict[str, Any]], script: MissionScript, known: set[str], fps: float) -> None:
    check = follow_script(events, script, fps)
    fired = {trigger.name for _, trigger in check.fired}
    live = reachable(script)
    seen_active = {str(ev.get("name")) for ev in check.events if ev.get("change") == "on"}
    waiting = sorted(name for name in seen_active - fired)
    print(f"{script.name}: {len(script.triggers)} triggers, {len(live)} reachable, {len(fired)} fired")
    for problem in check.problems:
        print(f"  problem: {problem}")
    groups = (("active at the end", check.active_at_end()),
              ("activated and deactivated", [name for name in waiting if check.state[name] != "active"]),
              ("reachable, never activated", sorted(live - seen_active - fired)),
              ("not reachable", sorted(set(script.triggers) - live)))
    for title, names in groups:
        print(f"  {title} ({len(names)}): {', '.join(names)}")
    missing = set(_folded(usage(script, live), known)) - set(_folded(usage(script, fired), known))
    print(f"  used by reachable triggers and not by a fired one: {', '.join(sorted(missing)) or 'none'}")


def main() -> int:
    from .runner import REPO_ROOT, bini_to_text, read_probe_events

    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    table = commands.add_parser("table", help="triggers, conditions and actions of the scripts")
    table.add_argument("script", nargs="*")
    coverage = commands.add_parser("coverage", help="the script against the log of a run")
    coverage.add_argument("log", type=Path)
    coverage.add_argument("script", nargs="?")
    args = parser.parse_args()
    data_dir = REPO_ROOT / "DATA"
    known = engine_names(REPO_ROOT)

    def load_script(name: str) -> MissionScript:
        path = find_script(data_dir, name)
        if path is None:
            parser.error(f"no script {name}.ini in {data_dir / 'MISSIONS'}")
        script = parse_mission(bini_to_text(path.read_bytes()), name.lower())
        add_corrections(script, corrections_source(REPO_ROOT))
        return script

    if args.command == "table":
        names = args.script or [path.stem for path in sorted((data_dir / "MISSIONS").glob("M*/m*.ini"))
                                if re.fullmatch(r"m\d\d[ab]?", path.stem.lower())]
        print_table([load_script(name) for name in names], known)
        return 0
    events = read_probe_events(args.log)
    clock = next((ev for ev in events if ev.get("event") == "virtual_clock"), {})
    script = load_script(args.script or first_mission(events))
    print_coverage(events, script, known, float(clock.get("fps", 60) or 60))
    return 0


if __name__ == "__main__":
    sys.exit(main())
