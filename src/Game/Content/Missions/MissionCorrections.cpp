// The table of the corrections declared in MissionCorrections.h, and the code that applies it.
//
// Decomp-only: no retail counterpart.

#include "MissionCorrections.h"

#include "Core/ContentInternal.h"
#include "MissionAct.h"
#include "MissionCnd.h"
#include "Common/INIReader.h"

#include <string>
#include <string.h>
#include <vector>

// Types and constants local to this file.
namespace
{
    // One action that a trigger gets behind its own actions.
    struct TriggerCorrection
    {
        char const* INIPath;       // as in StoryMissions.cpp
        char const* Trigger;
        char const* ExpectedLine;  // the correction needs this line in the trigger
        char const* AddedLine;
    };

    TriggerCorrection const TRIGGER_CORRECTIONS[] = {
        // CB-295: when the pirates die early, Juni's line 0740 sends the convoy on before her line
        // 0710 stops it. Then the order to stop is not given any more.
        {"Missions\\M03\\m03.ini", "commcomplete_DX_M03_0740_JUNI",
         "Act_GiveObjList = convoy_frm, ol_transport1_to_lab",
         "Act_DeactTrig = commcomplete_DX_M03_0710_JUNI"},
        // CB-296: when Ashcroft's escorts die early, King gets the order to follow Ashcroft before
        // the end of his line 0770 stops him. Then the order to stop is not given any more.
        {"Missions\\M02\\m02.ini", "escorts_destroyed",
         "Act_ActTrig = start_stage4_attack",
         "Act_DeactTrig = wait_for_770"},
        // CB-298: the trigger that fails the mission after the second false start waits for the end of
        // Dexter's line 0140, but gets active only when the line has ended.
        {"Missions\\M06\\m06.ini", "dst_jumpthegunfail",
         "Act_ActTrig = com_jtgun_finalfail",
         "Act_ActTrig = com_0140"},
        // CB-299: the parts tm_2 and tm_1 of the countdown go on after a false start.
        {"Missions\\M06\\m06.ini", "dst_jumpthegun",
         "Act_DeactTrig = tm_getset",
         "Act_DeactTrig = tm_2"},
        {"Missions\\M06\\m06.ini", "dst_jumpthegun",
         "Act_DeactTrig = tm_getset",
         "Act_DeactTrig = tm_1"},
        // CB-297: the battle in front of Tekagi's arch waits for the visit to the base of the Blood
        // Dragons. Act_DeactTrig takes the trigger from the queue of Act_ActTrig.
        {"Missions\\M09\\m09.ini", "tr_to_ku07",
         "Act_ActTrig = at_nebula_attack",
         "Act_DeactTrig = at_nebula_attack"},
        {"Missions\\M09\\m09.ini", "near_blood_dragon_base",
         "Act_ActTrig = commcomplete_DX_M09_0380_OZU",
         "Act_ActTrig = at_nebula_attack"},
        // CB-300: King gets the protection of pause1 when he appears at the Osiris.
        {"Missions\\M13\\m13.ini", "goto_hole_story",
         "Act_ActTrig = wait_until_after_launch",
         "Act_Invulnerable = king, true, false, 0.9"},
        // CB-301: the messages of mission 11 for the death of King and Juni. The last Act_ChangeState
        // of a trigger counts.
        {"Missions\\M12\\m12.ini", "king_dies",
         "Act_ChangeState = FAIL, 24355",
         "Act_ChangeState = FAIL, 24152"},
        {"Missions\\M12\\m12.ini", "juni_dies",
         "Act_ChangeState = FAIL, 24350",
         "Act_ChangeState = FAIL, 24150"},
        // CB-302: the offer that mrp_reject repeats.
        {"Missions\\M10\\m10.ini", "mrp_accept",
         "Act_RemoveRTC = missions//m10//M010_s055a_Ku06_01_offer.ini",
         "Act_RemoveRTC = missions//m10//M010_s055d_Ku06_01_reoffer.ini"},
        // CB-303: the time limits at the three jump holes end when the player is 100 m from the hole,
        // also while the last line before the failure is spoken.
        {"Missions\\M10\\m10.ini", "approaching_bw05_hole",
         "Act_ActTrig = fail_timer_60",
         "Act_ActTrig = near_bw05_hole"},
        {"Missions\\M10\\m10.ini", "reap_hakkera_and_cobo",
         "Act_Jumper = hakkera, false",
         "Act_DeactTrig = fail_timer_bw05_30"},
        {"Missions\\M10\\m10.ini", "reap_hakkera_and_cobo",
         "Act_Jumper = hakkera, false",
         "Act_DeactTrig = fail_timer_bw05_60"},
        {"Missions\\M10\\m10.ini", "reap_hakkera_and_cobo",
         "Act_Jumper = hakkera, false",
         "Act_DeactTrig = fail_23962"},
        {"Missions\\M10\\m10.ini", "kill_timers",
         "Act_DeactTrig = fail_timer_60_rh04",
         "Act_DeactTrig = fail_54501"},
    };

    // A trigger that the script does not have. A correction above activates it.
    struct AddedTrigger
    {
        char const* INIPath;
        char const* Nickname;
        char const* Lines;
    };

    AddedTrigger const ADDED_TRIGGERS[] = {
        // CB-303: like kill_timers at the third jump hole.
        {"Missions\\M10\\m10.ini", "near_bw05_hole",
         "Cnd_DistVec = inside, Player, 7962, 0, 2831, 100\n"
         "Act_DeactTrig = fail_timer_30\n"
         "Act_DeactTrig = fail_timer_60\n"
         "Act_DeactTrig = fail_23957"},
    };

    bool HasExpectedLine(TriggerCorrection const& correction)
    {
        INIReader reader;
        if (!OpenContentDataINI(correction.INIPath, &reader))
            return false;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Trigger"))
                continue;
            bool isTrigger = false;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                    isTrigger = _stricmp(reader.GetValueString(0), correction.Trigger) == 0;
                else if (isTrigger && _stricmp(reader.GetLinePtr(), correction.ExpectedLine) == 0)
                    return true;
            }
        }
        return false;
    }

    void AddLines(Trigger* trigger, char const* lines)
    {
        std::string const section = std::string("[Trigger]\n") + lines;
        INIReader reader;
        reader.OpenMemory(section.c_str(), (unsigned int)section.size());
        reader.ReadHeader();
        UnknownCondition unknown;
        trigger->Load(&reader, &unknown);
    }
} // namespace

void CorrectMissionTriggers(char const* iniPath, CMissionScript* mission, TriggerMap* triggers)
{
    std::vector<TriggerCorrection const*> corrections;
    for (TriggerCorrection const& correction : TRIGGER_CORRECTIONS)
    {
        if (_stricmp(correction.INIPath, iniPath) != 0)
            continue;
        if (triggers->count(CreateID(correction.Trigger)) == 0 || !HasExpectedLine(correction))
            return;
        corrections.push_back(&correction);
    }
    for (TriggerCorrection const* const correction : corrections)
        AddLines(&triggers->at(CreateID(correction->Trigger)), correction->AddedLine);
    for (AddedTrigger const& added : ADDED_TRIGGERS)
    {
        unsigned int const triggerID = CreateID(added.Nickname);
        if (_stricmp(added.INIPath, iniPath) != 0 || triggers->count(triggerID) != 0)
            continue;
        Trigger& trigger = (*triggers)[triggerID];
        trigger.Mission = mission;
        trigger.ID = triggerID;
        AddLines(&trigger, added.Lines);
    }
}
