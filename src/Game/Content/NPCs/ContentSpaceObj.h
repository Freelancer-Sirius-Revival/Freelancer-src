// The base class of the space objects that Content keeps for each system: NPC ships, player ships
// and solar NPCs.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/Csys.h"
#include "Common/FixedString.h"

#include <vector>

struct CContentPlayerStateBase;
struct CContentBase;
struct CSystemInfo;

struct CContentSpaceObjParams
{
    CContentPlayerStateBase* ReputationHandle = nullptr;
    CContentBase* Base = nullptr;
    FixedString<0x30> Nickname;
    CSystemInfo* System = nullptr;
    // -1 for the hit points of the archetype.
    int HitPoints = -1;

    CContentSpaceObjParams();
    // Releases ReputationHandle.
    ~CContentSpaceObjParams();
    CContentSpaceObjParams(CContentSpaceObjParams const& other);
    CContentSpaceObjParams& operator=(CContentSpaceObjParams const&) = delete;
};

// How much a player has provoked an object. The slots belong to the ship of the player.
struct SpaceObjAttacker
{
    unsigned int VictimID;     // 0 for a free slot
    // 25 warns the player, 50 makes the victim hostile.
    float Hostility;
    float LastTime;            // game time of the last hit
    float HostilityTime;       // game time of the last fixed step
    bool Warned;
    bool Provoked;
};

// A line of a mission dialog that waits for another one to end.
struct SpaceObjPendingComm
{
    unsigned int Key;          // the line it waits for
    unsigned int TextID;
    unsigned int TargetID;
};

struct SpaceObjPlacement
{
    Matrix Orientation;
    Vector Position;

    void SetAt(Vector const* atPosition);
    Vector TransformPoint(Vector const* point) const;
};

class CContentSpaceObj
{
public:
    explicit CContentSpaceObj(CContentSpaceObjParams const* params);
    virtual ~CContentSpaceObj();

    // Sends the first line that waits for key.
    void SendPendingComm(unsigned int key);
    // -1 without a reputation.
    unsigned int GetAffiliation() const;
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
    bool FindOrAllocAttacker(unsigned int victimID, SpaceObjAttacker** out);

    unsigned int SpaceObjID;
    CContentPlayerStateBase* ReputationHandle;            // the derived classes release it

    CContentBase* Base;

    CSystemInfo* System;

    static const int ATTACKER_SLOTS = 8;
    SpaceObjAttacker Attackers[ATTACKER_SLOTS];
    FixedString<0x30> Nickname;
    std::vector<SpaceObjPendingComm> PendingComms;
};
