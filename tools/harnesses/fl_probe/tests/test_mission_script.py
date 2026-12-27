"""Unit tests for mission_script.py: the reader of mission scripts, the comparison of a run with its
script and the `story.*` checks, on a small script and synthetic events."""

from __future__ import annotations

import contextlib
import io
import unittest

from tools.harnesses.fl_probe import mission_script


SCRIPT = """
[Mission]
mission_title = 1

[NNObjective]
nickname = obj_fly
state = HIDDEN
type = navmarker, Li01, 500, 600, 1, 2, 3

[NNObjective]
nickname = obj_wait
type = ids, 510

[Dialog]
nickname = dlg_hello
Line = king, Player, DX_HELLO
Line = king, Player, DX_BYE

[Trigger]
Cnd_True = no_params ; without effect: in front of the nickname
nickname = Start
InitState = ACTIVE
Cnd_SpaceEnter = no_params
Act_SetNNObj = obj_fly
Act_ActTrig = wait
ACT_ACTTRIG = left
Act_StartDialog = dlg_hello

[Trigger]
nickname = wait
Cnd_Timer = 2
Act_NNIds = 700, HISTORY
Act_ActTrig = bye
Act_DeactTrig = left

[Trigger]
nickname = left
Cnd_SpaceExit = no_params
Act_ChangeState = FAIL, 1

[Trigger]
nickname = bye
repeatable = true
Cnd_CommComplete = DX_BYE
Act_ActTrig = watch

[Trigger]
nickname = watch
Cnd_WatchTrigger = left, OFF
Act_ChangeState = SUCCEED

[Trigger]
nickname = wait
Cnd_True = no_params

[Trigger]
nickname = no_condition
Act_ActTrig = wait

[Trigger]
nickname = test_only
Cnd_True = no_params
Act_AdjAcct = 5
"""


def trigger(frame: int, change: str, name: str, tick: int | None = None) -> dict:
    return {"event": "trigger", "mission": "m99", "change": change, "name": name, "frame": frame,
            "tick": frame if tick is None else tick}


GOOD_RUN = [
    {"event": "story_mission", "mission": "m99", "frame": 1},
    trigger(1, "on", "start"),
    trigger(10, "fired", "start"),
    {"event": "mission_objectives", "text_id": 500, "frame": 10},
    trigger(11, "on", "wait"),
    trigger(11, "on", "left"),
    trigger(131, "fired", "wait"),
    {"event": "mission_message", "type": "history", "text_id": 700, "frame": 131},
    trigger(132, "off", "left"),
    trigger(132, "on", "bye"),
    trigger(200, "fired", "bye"),
    trigger(200, "on", "watch"),
    trigger(200, "fired", "watch"),
    {"event": "story_mission_end", "mission": "m99", "active": ["bye"], "frame": 201},
]


def script() -> mission_script.MissionScript:
    return mission_script.parse_mission(SCRIPT, "m99")


def run_without(*dropped: int) -> list[dict]:
    return [event for index, event in enumerate(GOOD_RUN) if index not in dropped]


class ParseMissionTest(unittest.TestCase):
    def test_triggers(self):
        parsed = script()
        self.assertEqual(sorted(parsed.triggers), ["bye", "left", "start", "test_only", "wait", "watch"])
        start = parsed.triggers["start"]
        self.assertTrue(start.initially_active)
        self.assertEqual(start.condition, "Cnd_SpaceEnter")
        self.assertEqual(start.targets("Act_ActTrig"), ["wait", "left"])
        self.assertTrue(parsed.triggers["bye"].repeatable)

    def test_second_trigger_of_a_name_is_ignored(self):
        self.assertEqual(script().triggers["wait"].condition, "Cnd_Timer")

    def test_objectives_and_dialogs(self):
        parsed = script()
        self.assertEqual(parsed.objectives, {"obj_fly": 500, "obj_wait": 510})
        self.assertEqual(parsed.lines_sent_by(parsed.triggers["start"]), ["dx_hello", "dx_bye"])

    def test_corrections(self):
        parsed = script()
        mission_script.add_corrections(parsed, r'''
            {"Missions\\M99\\m99.ini", "Watch",
             "Act_ChangeState = SUCCEED", "Act_DeactTrig = left"},
            {"Missions\\M98\\m98.ini", "bye", "Act_ActTrig = watch", "Act_DeactTrig = left"},''')
        self.assertEqual(parsed.triggers["watch"].targets("Act_DeactTrig"), ["left"])
        self.assertEqual(parsed.triggers["bye"].targets("Act_DeactTrig"), [])

    def test_added_trigger(self):
        parsed = script()
        mission_script.add_corrections(parsed, r'''
            {"Missions\\M99\\m99.ini", "near_hole",
             "Cnd_DistVec = inside, Player, 1, 2, 3, 100\n"
             "Act_DeactTrig = watch\n"
             "Act_DeactTrig = left"},''')
        self.assertEqual(parsed.triggers["near_hole"].condition_values, ["inside", "Player", "1", "2", "3", "100"])
        self.assertEqual(parsed.triggers["near_hole"].targets("Act_DeactTrig"), ["watch", "left"])
        # The probe writes the id, because the name is not in the file.
        events = [{"event": "trigger", "name": f"0x{mission_script.nickname_id('near_hole'):08x}"},
                  {"event": "trigger", "name": "watch"}]
        mission_script.name_added_triggers(parsed, events)
        self.assertEqual([event["name"] for event in events], ["near_hole", "watch"])

    def test_nickname_id(self):
        # Numbers of a log and of a save of the game.
        self.assertEqual(mission_script.nickname_id("Li01"), 2208796239)
        self.assertEqual(mission_script.nickname_id("space_enter"), 2274586500)

    def test_reachable(self):
        self.assertEqual(mission_script.reachable(script()), {"start", "wait", "left", "bye", "watch"})


class FollowScriptTest(unittest.TestCase):
    def problems(self, events: list[dict]) -> list[str]:
        return mission_script.follow_script(events, script(), 60.0).problems

    def assert_problem(self, events: list[dict], text: str):
        found = self.problems(events)
        self.assertTrue(any(text in problem for problem in found), found)

    def test_good_run(self):
        self.assertEqual(self.problems(GOOD_RUN), [])

    def test_activation_without_a_cause(self):
        self.assert_problem(run_without(2), "wait became active, and no trigger that fired names it")

    def test_missing_activation(self):
        self.assert_problem(run_without(4, 6, 7, 8, 9, 10, 11, 12, 13), "start fired, and wait did not become active")

    def test_deactivation_without_a_cause(self):
        events = GOOD_RUN[:6] + [trigger(50, "off", "left")] + GOOD_RUN[6:]
        self.assert_problem(events, "left became inactive")

    def test_missing_deactivation(self):
        self.assert_problem(run_without(8), "wait fired, and left stayed active")

    def test_restarted_trigger(self):
        # Act_DeactTrig and Act_ActTrig in one frame: the trigger is active before and after it.
        restart = script()
        restart.triggers["wait"].actions.append(("Act_ActTrig", ["left"]))
        events = run_without(8, 12)
        self.assertEqual(mission_script.follow_script(events, restart, 60.0).problems, [])
        self.assert_problem(events, "wait fired, and left stayed active")
        self.assert_problem(run_without(8), "watch fired, and left was not OFF")

    def test_fired_before_the_start(self):
        # start fired and was activated again before the plugin found the mission.
        events = [trigger(1, "on", "start"), trigger(1, "on", "wait"), trigger(1, "on", "left")]
        self.assertEqual(self.problems([GOOD_RUN[0], *events]), [])
        self.assert_problem([GOOD_RUN[0], *events, trigger(9, "on", "bye")], "bye became active")
        self.assert_problem([GOOD_RUN[0], trigger(1, "on", "wait")], "wait became active")

    def test_timer(self):
        early = [dict(event, tick=60) if event.get("change") == "fired" and event.get("name") == "wait" else event
                 for event in GOOD_RUN]
        self.assert_problem(early, "wait fired 0.82 s after its activation")
        # The ticks count, not the frames: the server stood still for a part of the time.
        paused = [dict(event, tick=event["tick"] - 300) if event.get("frame", 0) >= 131 and "tick" in event else event
                  for event in [dict(event, frame=event["frame"] + (300 if event["frame"] >= 131 else 0),
                                     tick=event["frame"] + (300 if event["frame"] >= 131 else 0))
                                for event in GOOD_RUN]]
        self.assertEqual(self.problems(paused), [])

    def test_restarted_timer(self):
        text = "\n".join(["[Trigger]", "nickname = begin", "InitState = ACTIVE", "Cnd_True = no_params",
                          "Act_ActTrig = limit", "Act_ActTrig = gate", "[Trigger]", "nickname = gate",
                          "Cnd_Timer = 1", "Act_DeactTrig = limit", "Act_ActTrig = limit",
                          "[Trigger]", "nickname = limit", "Cnd_Timer = 2"])
        events = [GOOD_RUN[0], trigger(1, "on", "begin"), trigger(1, "fired", "begin"), trigger(2, "on", "limit"),
                  trigger(2, "on", "gate"), trigger(62, "fired", "gate"), trigger(182, "fired", "limit")]
        parsed = mission_script.parse_mission(text, "m99")
        self.assertEqual(mission_script.follow_script(events, parsed, 60.0).problems, [])
        parsed.triggers["gate"].actions.clear()
        found = mission_script.follow_script(events, parsed, 60.0).problems
        self.assertTrue(any("limit fired 3.00 s after its activation" in problem for problem in found), found)

    def test_line_that_nobody_sent(self):
        changed = mission_script.parse_mission(SCRIPT.replace("Act_StartDialog = dlg_hello", "")
                                               .replace("Act_AdjAcct = 5", "Act_StartDialog = dlg_hello"), "m99")
        found = mission_script.follow_script(GOOD_RUN, changed, 60.0).problems
        self.assertTrue(any("which no fired trigger has sent" in problem for problem in found), found)

    def test_missing_texts(self):
        self.assert_problem(run_without(3), "the objective obj_fly (500) was not sent")
        self.assert_problem(run_without(7), "the message 700 was not sent")

    def test_unknown_trigger(self):
        self.assert_problem(GOOD_RUN + [trigger(200, "on", "other")], "other is not in the script")

    def test_active_at_end(self):
        self.assertEqual(mission_script.follow_script(GOOD_RUN, script(), 60.0).active_at_end(), ["bye"])


class CheckStoryTest(unittest.TestCase):
    def check(self, *checks: tuple[str, str], events: list[dict] | None = None) -> list[bool]:
        results = mission_script.check_story(GOOD_RUN if events is None else events, list(checks), script(), 60.0)
        return [result["ok"] for result in results]

    def test_mission_of_the_checks(self):
        self.assertEqual(mission_script.checked_mission(GOOD_RUN, [("story.fired", "start")]), "m99")
        self.assertEqual(mission_script.checked_mission(GOOD_RUN, [("story.script", "M02")]), "m02")
        self.assertEqual(mission_script.checked_mission([], []), "")

    def test_script(self):
        self.assertEqual(self.check(("story.script", "m99")), [True])
        self.assertEqual(self.check(("story.script", "m99"), events=run_without(2)), [False])
        self.assertEqual(self.check(("story.script", "m99"), events=[]), [False])

    def test_script_that_does_not_exist(self):
        empty = mission_script.parse_mission("", "m98")
        [result] = mission_script.check_story(GOOD_RUN, [("story.fired", "start")], empty, 60.0)
        self.assertFalse(result["ok"])

    def test_order(self):
        self.assertEqual(self.check(("story.order", "start, wait, watch")), [True])
        self.assertEqual(self.check(("story.order", "wait, start")), [False])
        # The second line goes on behind the first one.
        self.assertEqual(self.check(("story.order", "start, wait"), ("story.order", "bye")), [True, True])
        self.assertEqual(self.check(("story.order", "start, wait"), ("story.order", "start")), [True, False])

    def test_fired_and_not_fired(self):
        self.assertEqual(self.check(("story.fired", "wait, bye"), ("story.fired", "wait, left")), [True, False])
        self.assertEqual(self.check(("story.not_fired", "left"), ("story.not_fired", "left, bye")), [True, False])

    def test_active_at_end(self):
        self.assertEqual(self.check(("story.active_at_end", "bye, left"), ("story.active_at_end", "left")),
                         [True, False])
        self.assertEqual(self.check(("story.active_at_end", "bye"), events=run_without(13)), [False])

    def test_unknown_names(self):
        self.assertEqual(self.check(("story.not_fired", "lefft"), ("story.speed", "start")), [False, False])


class StartAndRepeatTest(unittest.TestCase):
    """The two gaps in the events: the frames before the plugin finds the mission, and a trigger that
    fires too often for the log."""

    def problems(self, events: list[dict]) -> list[str]:
        return mission_script.follow_script(events, script(), 60.0).problems

    def test_text_before_the_first_report(self):
        early = [{"event": "mission_objectives", "text_id": 500, "frame": 7}]
        run = [{"event": "story_mission", "mission": "m99", "frame": 10}, trigger(10, "on", "start"),
               trigger(10, "fired", "start"), trigger(11, "on", "wait"), trigger(11, "on", "left")]
        self.assertEqual(self.problems(early + run), [])
        self.assertEqual(len(self.problems(run)), 1)
        run[0]["frame"] = 1
        self.assertEqual(len(self.problems(early + run)), 1)

    def test_trigger_with_a_last_report(self):
        run = [dict(event) for event in GOOD_RUN]
        run.insert(-1, trigger(5000, "on", "wait"))
        self.assertEqual(len(self.problems(run)), 1)
        run[2]["last"] = True
        self.assertEqual(self.problems(run), [])


class LoadedGameTest(unittest.TestCase):
    """A run that loads a saved game of the mission."""

    LOADED = [{"event": "mission_objectives", "text_id": 500, "frame": 300},
              {"event": "story_mission", "mission": "m99", "frame": 302},
              trigger(302, "on", "wait"), trigger(302, "on", "left")]

    def check(self, events: list[dict], text: str = SCRIPT) -> mission_script.RunCheck:
        return mission_script.follow_script(events, mission_script.parse_mission(text, "m99"), 60.0)

    def test_triggers_of_the_saved_game(self):
        first = GOOD_RUN[:6]
        check = self.check(first + self.LOADED)
        self.assertEqual(check.problems, [])
        self.assertEqual(check.active_at_end(), ["left", "wait"])
        self.assertEqual([trigger.name for _, trigger in check.fired], ["start"])
        # Not active in the first part.
        self.assertEqual(len(self.check(first + self.LOADED + [trigger(302, "on", "watch")]).problems), 1)
        # Active too late for the start.
        self.assertEqual(len(self.check(first + self.LOADED[:2] + [trigger(350, "on", "wait")]).problems), 1)

    def test_save_point(self):
        self.assertEqual(len(self.check(self.LOADED[:3]).problems), 1)
        saving = SCRIPT.replace("Act_AdjAcct = 5", "Act_Save = wait, 1")
        self.assertEqual(self.check(self.LOADED[:3], saving).problems, [])

    def test_save_of_another_run(self):
        script = mission_script.parse_mission(SCRIPT, "m99")
        self.assertEqual(mission_script.follow_script(self.LOADED, script, 60.0, from_save=True).problems, [])
        late = self.LOADED[:2] + [trigger(350, "on", "wait")]
        self.assertEqual(len(mission_script.follow_script(late, script, 60.0, from_save=True).problems), 1)

    def test_problems_of_every_part(self):
        self.assertEqual(len(self.check(run_without(3, 13) + self.LOADED).problems), 1)
        self.assertEqual(len(self.check(self.LOADED + run_without(3)).problems), 3)

    def test_text_belongs_to_the_part_of_its_trigger(self):
        parts = mission_script.split_loads(GOOD_RUN[:6] + self.LOADED, "m99")
        self.assertEqual([len(part) for part in parts], [6, 4])


class StartSaveTest(unittest.TestCase):
    SAVE = "\n".join(["[Player]", "rank = 0", "money = 2000", "system = Li01", "base = Li01_01_Base", "",
                      "[StoryInfo]", "ship_bought = true", "Mission = No_Mission", "", "[Group]", "rank = 5"])

    def test_changes(self):
        lines = mission_script.start_save(self.SAVE, "M05").splitlines()
        self.assertEqual(lines[:5], ["[Player]", "rank = 9", "money = 2000", "system = Br03", "base = Br03_01_Base"])
        story = lines[lines.index("[StoryInfo]") + 1:lines.index("[Group]")]
        self.assertEqual(story, ["ship_bought = false", "Mission = Mission_05", "MissionNum = 16",
                                 "delta_worth = -1", ""])
        self.assertEqual(lines[-1], "rank = 5")

    def test_save_point(self):
        lines = mission_script.start_save(self.SAVE, "m10, key_save_hamburg").splitlines()
        self.assertEqual(lines[:5], ["[Player]", "rank = 17", "money = 2000", "system = Rh02", "pos = 0, 0, 0"])
        state = lines[lines.index("[MissionState]") + 1:lines.index("[StoryInfo]")]
        self.assertEqual(state, ["mission_accepted = 1", "", "[TriggerSave]",
                                 f"trigger = {mission_script.nickname_id('key_save_hamburg')}", ""])
        self.assertIn("MissionNum = 32", lines)
        lines = mission_script.start_save(self.SAVE, "m03, launch_key_save_to_willard_battle").splitlines()
        self.assertIn("system = Li02", lines)
        # A trigger that leaves the ship where it is.
        lines = mission_script.start_save(self.SAVE, "m01a, w_tutorialsave").splitlines()
        self.assertIn("pos = 3953, -200, -50300", lines)

    def test_reputations_at_a_save_point(self):
        save = self.SAVE.replace("money = 2000", "money = 2000\nhouse = 0.91, li_n_grp\nhouse = 0, br_n_grp")
        lines = mission_script.start_save(save, "m11, rendez").splitlines()
        self.assertIn("house = -1, li_n_grp", lines)
        self.assertIn("house = 0, br_n_grp", lines)
        self.assertIn("house = 0.91, li_n_grp", mission_script.start_save(save, "m11").splitlines())

    def test_unknown_mission(self):
        for name in ("m00", "m10, no_trigger"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                mission_script.start_save(self.SAVE, name)


class ReportsTest(unittest.TestCase):
    def test_coverage(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            mission_script.print_coverage(GOOD_RUN, script(), {"Act_ChangeState", "Cnd_SpaceExit"}, 60.0)
        lines = out.getvalue().splitlines()
        self.assertEqual(lines[0], "m99: 6 triggers, 5 reachable, 4 fired")
        self.assertIn("  activated and deactivated (1): left", lines)
        self.assertIn("  not reachable (1): test_only", lines)
        self.assertEqual(lines[-1], "  used by reachable triggers and not by a fired one: Cnd_SpaceExit")

    def test_table(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            mission_script.print_table([script()], {"Cnd_Timer", "Cnd_True", "Act_AdjAcct"})
        text = out.getvalue()
        self.assertIn("m99: 6 triggers, 5 reachable, 1 repeatable", text)
        self.assertIn("ActTrig 4", text)
        self.assertIn("not used by these scripts: Act_AdjAcct, Cnd_True", text)


if __name__ == "__main__":
    unittest.main()
