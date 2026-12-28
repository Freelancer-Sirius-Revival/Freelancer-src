// The base class of the space objects that Content keeps for each system: NPC ships, player ships
// and solar NPCs.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentRef.h"
#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/FixedString.h"
#include "Common/IDTypes.h"

#include <vector>

struct CContentPlayerStateBase;
struct CContentBase;
struct CSystemInfo;

struct ContentSpaceObjParams
{
    RefHandle<CContentPlayerStateBase> ReputationHandle;
    CContentBase* Base = nullptr;
    FixedString<0x30> Nickname;
    CSystemInfo* System = nullptr;
    // -1 for the hit points of the archetype.
    int HitPoints = -1;

    ContentSpaceObjParams();
    ~ContentSpaceObjParams();
    ContentSpaceObjParams(ContentSpaceObjParams const& other);
    ContentSpaceObjParams& operator=(ContentSpaceObjParams const&) = delete;
};

// How much a player has provoked an object. The slots belong to the ship of the player.
struct SpaceObjAttacker
{
    WorldObjectID VictimID = NO_OBJECT_ID;  // 0 for a free slot
    // 25 warns the player, 50 makes the victim hostile.
    float Hostility = 0.0f;
    float LastTime = 0.0f;                  // game time of the last hit
    float HostilityTime = 0.0f;             // game time of the last fixed step
    bool Warned = false;
    bool Provoked = false;
};

// A line of a mission dialog that waits for another one to end.
struct SpaceObjPendingComm
{
    VoiceLineID Key;           // the line it waits for
    VoiceLineID TextID;
    WorldObjectID TargetID;
};

struct SpaceObjPlacement
{
    Matrix Orientation;
    Vector Position;

    void SetAt(Vector const& atPosition);
    Vector TransformPoint(Vector const& point) const;
};

class CContentSpaceObj
{
public:
    explicit CContentSpaceObj(ContentSpaceObjParams const* params);
    virtual ~CContentSpaceObj();

    // Replaces the waiting lines by those of a new dialog. A replaced line that comms does not have
    // is skipped when its turn comes: nobody speaks it, and its end is reported as cancelled.
    void SetPendingComms(std::vector<SpaceObjPendingComm> const& comms);
    // Sends the first line that waits for key, or skips it, and skips the first replaced one.
    void SendPendingComm(VoiceLineID key, bool skip);
    // -1 without a reputation.
    ReputationGroupID GetAffiliation() const;
    // -1 without a reputation.
    int GetReputation() const;
    void SetSystem(CSystemInfo* system);
    CSystemInfo* GetSystem() const
    {
        return System;
    }
    void GetPlacement(SpaceObjPlacement* out) const;
    void GetPosition(Vector* out) const;
    void GetOrientation(Matrix* out) const;
    void GetMotion(Vector& outLinear, Vector& outAngular) const;
    void DestroySpaceObj();
    // Finds the slot of the victim or clears one for it. Always true.
    bool FindOrAllocAttacker(WorldObjectID victimID, SpaceObjAttacker** out);

    WorldObjectID SpaceObjID;
    RefHandle<CContentPlayerStateBase> ReputationHandle;

    CContentBase* Base;

    CSystemInfo* System;

    static const int ATTACKER_SLOTS = 8;
    SpaceObjAttacker Attackers[ATTACKER_SLOTS];
    FixedString<0x30> Nickname;
    std::vector<SpaceObjPendingComm> PendingComms;
    // The replaced lines of earlier dialogs.
    std::vector<SpaceObjPendingComm> SkippedComms;
};
