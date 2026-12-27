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
        // CB-X1: when the pirates die early, Juni's line 0740 sends the convoy on before her line
        // 0710 stops it. Then the order to stop is not given any more.
        {"Missions\\M03\\m03.ini", "commcomplete_DX_M03_0740_JUNI",
         "Act_GiveObjList = convoy_frm, ol_transport1_to_lab",
         "Act_DeactTrig = commcomplete_DX_M03_0710_JUNI"},
        // CB-X2: when Ashcroft's escorts die early, King gets the order to follow Ashcroft before
        // the end of his line 0770 stops him. Then the order to stop is not given any more.
        {"Missions\\M02\\m02.ini", "escorts_destroyed",
         "Act_ActTrig = start_stage4_attack",
         "Act_DeactTrig = wait_for_770"},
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
