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

    void AddLine(Trigger* trigger, char const* line)
    {
        std::string const section = std::string("[Trigger]\n") + line;
        INIReader reader;
        reader.OpenMemory(section.c_str(), (unsigned int)section.size());
        reader.ReadHeader();
        UnknownCondition unknown;
        trigger->Load(&reader, &unknown);
    }
} // namespace

void CorrectMissionTriggers(char const* iniPath, TriggerMap* triggers)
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
        AddLine(&triggers->at(CreateID(correction->Trigger)), correction->AddedLine);
}
