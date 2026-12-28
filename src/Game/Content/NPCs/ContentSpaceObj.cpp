// The base class of ships and solar NPCs.
//
// Retail: Content.dll.

#include "ContentSpaceObj.h"
#include "Core/ContentPlayerState.h"
#include "Universe/SystemInfo.h"
#include "Core/StaticIDs.h"
#include "Server/Pub.h"
#include "Server/SpaceObjInfo.h"

#include <algorithm>

// Retail: 0x06eb7260
ContentSpaceObjParams::ContentSpaceObjParams()
{
    Nickname.Clear();
}

ContentSpaceObjParams::~ContentSpaceObjParams() = default;

ContentSpaceObjParams::ContentSpaceObjParams(ContentSpaceObjParams const& other) = default;

// Retail: 0x06f5be70
void SpaceObjPlacement::SetAt(Vector const& atPosition)
{
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    Position = atPosition;
}

// Retail: 0x06f5c6d0
Vector SpaceObjPlacement::TransformPoint(Vector const& point) const
{
    Transform placement;
    placement.rotation = Orientation;
    placement.translation = Position;
    return ::TransformPoint(placement, point);
}

// Retail: 0x06eb7190
CContentSpaceObj::CContentSpaceObj(ContentSpaceObjParams const* params)
    : SpaceObjID(NO_OBJECT_ID)
    , ReputationHandle(params->ReputationHandle)
    , Base(params->Base)
    , System(params->System)
    , Nickname(params->Nickname)
{
}

// Retail: 0x06eb7230
CContentSpaceObj::~CContentSpaceObj() = default;

void CContentSpaceObj::SetPendingComms(std::vector<SpaceObjPendingComm> const& comms)
{
    SkippedComms.insert(SkippedComms.end(), PendingComms.begin(), PendingComms.end());
    PendingComms = comms;

    // The first line of a dialog has no key and has been sent.
    auto const isDone = [&comms](SpaceObjPendingComm const& skipped)
    {
        return !IsSetID(skipped.Key) ||
            std::any_of(comms.begin(), comms.end(), [&skipped](SpaceObjPendingComm const& comm)
                        { return comm.TextID == skipped.TextID; });
    };
    SkippedComms.erase(std::remove_if(SkippedComms.begin(), SkippedComms.end(), isDone),
                       SkippedComms.end());
}

// Retail: 0x06eb6e00
void CContentSpaceObj::SendPendingComm(VoiceLineID key, bool skip)
{
    auto const waitsForKey = [key](SpaceObjPendingComm const& comm) { return comm.Key == key; };

    std::vector<SpaceObjPendingComm>::iterator const pending =
        std::find_if(PendingComms.begin(), PendingComms.end(), waitsForKey);
    if (pending != PendingComms.end())
    {
        if (skip)
            System->AddSkippedComm(SpaceObjID, pending->TargetID, pending->TextID);
        else
            System->SendComm(SpaceObjID, pending->TargetID, pending->TextID, NO_VOICE_ID, 0, nullptr, 0.5f);
        PendingComms.erase(pending);
    }

    std::vector<SpaceObjPendingComm>::iterator const skipped =
        std::find_if(SkippedComms.begin(), SkippedComms.end(), waitsForKey);
    if (skipped != SkippedComms.end())
    {
        System->AddSkippedComm(SpaceObjID, skipped->TargetID, skipped->TextID);
        SkippedComms.erase(skipped);
    }
}

// Retail: 0x06eb7070
ReputationGroupID CContentSpaceObj::GetAffiliation() const
{
    if (ReputationHandle != nullptr)
        return ReputationHandle->GetAffiliation();
    return NO_AFFILIATION;
}

// Retail: 0x06eb7080
int CContentSpaceObj::GetReputation() const
{
    if (ReputationHandle != nullptr)
        return ReputationHandle->GetReputation();
    return -1;
}

// Retail: 0x06eb7090
void CContentSpaceObj::SetSystem(CSystemInfo* system)
{
    System = system;
}

// Retail: 0x06eb70a0
void CContentSpaceObj::GetPlacement(SpaceObjPlacement* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    out->Orientation = orientation;
    out->Position = position;
}

// Retail: 0x06eb70f0
void CContentSpaceObj::GetPosition(Vector* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    *out = position;
}

// Retail: 0x06eb7130
void CContentSpaceObj::GetOrientation(Matrix* out) const
{
    Vector position;
    Matrix orientation;
    pub::SpaceObj::GetLocation(SpaceObjID, position, orientation);
    *out = orientation;
}

// Retail: 0x06eb7170
void CContentSpaceObj::GetMotion(Vector& outLinear, Vector& outAngular) const
{
    pub::SpaceObj::GetMotion(SpaceObjID, outLinear, outAngular);
}

// Without a free slot the one with the oldest hit is used again.
// Retail: 0x06eb7280
bool CContentSpaceObj::FindOrAllocAttacker(WorldObjectID victimID, SpaceObjAttacker** out)
{
    float minTime = FLT_MAX;
    int oldestIndex = -1;
    int emptyIndex = -1;
    for (int index = 0; index < ATTACKER_SLOTS; ++index)
    {
        SpaceObjAttacker& slot = Attackers[index];
        if (slot.VictimID == victimID)
        {
            *out = &slot;
            return true;
        }
        if (slot.VictimID == NO_OBJECT_ID)
            emptyIndex = index;
        if (minTime > slot.LastTime)
        {
            oldestIndex = index;
            minTime = slot.LastTime;
        }
    }

    int chosen = emptyIndex;
    if (chosen == -1)
        chosen = oldestIndex;
    SpaceObjAttacker* slot = &Attackers[0] + chosen;
    *out = slot;
    slot->VictimID = NO_OBJECT_ID;
    slot->Hostility = 0.0f;
    slot->LastTime = 0.0f;
    slot->HostilityTime = 0.0f;
    slot->Warned = false;
    slot->Provoked = false;
    return true;
}

// Retail: 0x06f34670
void CContentSpaceObj::DestroySpaceObj()
{
    pub::SpaceObj::Destroy(SpaceObjID, DESTROY_VANISH);
}
