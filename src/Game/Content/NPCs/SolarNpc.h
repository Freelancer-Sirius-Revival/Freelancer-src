// Solars with a behavior, base, docking target, reputation or message prefix. CSystemInfo creates
// them when it loads a system.
//
// Retail: Content.dll.

#pragma once

#include "ContentSpaceObj.h"
#include "Core/ContentPlayerState.h"
#include "Common/Watchable.h"
#include "Common/PubAI.h"

class INIReader;

// From an [Object] section.
struct CSolarNpcDesc : public CCommReferrable, public CContentSpaceObjParams
{
    int StateGraph = -1;                     // behavior
    pub::AI::Personality PilotPersonality;        // pilot
    bool HasPersonality = false;            // pilot is known
    unsigned int ReputationGroup = NO_AFFILIATION; // reputation
};

// False for a key that solar NPCs do not use.
bool __cdecl ParseSolarNpcKey(INIReader* reader, CSolarNpcDesc* desc);

struct CSolarNpcReputation : public CContentPlayerStateBase
{
    CSolarNpcReputation(char const* nickname, unsigned int const& group);
    ~CSolarNpcReputation() override = default;
};

class CSolarNpc : public CContentSpaceObj, public CCommReferrable, public pub::AI::CContentCallback
{
public:
    explicit CSolarNpc(CSolarNpcDesc const* desc);
    ~CSolarNpc() override = default;

    virtual bool IsInCombat();

    void CombatStateNotification(CSNType type, Uint objectID, Uint targetID) override;

    void DeleteReputationHandle();
    void SubmitPersonalityState(bool submit);

private:
    bool m_InCombat = false;
    int m_StateGraph;
    pub::AI::Personality m_Personality;
    bool m_HasPersonality;
};
