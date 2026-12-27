// Names of NPC ships and pilots, and the reputation that carries a name.
//
// Retail: Content.dll.

#pragma once

#include "Core/ContentPlayerState.h"
#include "Common/Costume.h"
#include "Common/Reputation.h"

struct MsnNpc;

struct NpcNameRequest
{
    NpcNameRequest();
    // Does not set RankLevel and ShipArchID.
    NpcNameRequest(int nameIndex, int formationSize, int escortNumber, int desig,
                    int desigNumber);

    // GuideType of the formation. 0 builds only the name of the pilot.
    int NameIndex;
    int Desig;                  // formation designation, 0 to draw one
    int DesigNumber;            // number for Desig
    // Number of ships, 1 without a formation.
    int FormationSize;
    // Place in the formation, 0 for the leader.
    int EscortNumber;
    int RankLevel;              // 0 for a pilot without a rank
    GameArchetypeID ShipArchID;
};

struct NpcNameParams
{
    FmtStr First;                       // the formation
    FmtStr Second;                      // the pilot or the ship
    CostumeGender Gender = GENDER_NONE;
    ReputationGroupID Affiliation = NO_AFFILIATION;
};

// The reputation of an NPC. It carries the name.
class CNpcNameReputation : public CContentPlayerStateBase
{
public:
    explicit CNpcNameReputation(NpcNameParams const* params);
    // Releases the names after 30 seconds.
    ~CNpcNameReputation() override;

    // Values from the name. False when the name does not have one.
    bool GetFormationDesig(int* out) const;
    bool GetFormationDesigNumber(int* out) const;
    // Draws 1 to 5 and returns false.
    bool RollNameValue(int* out) const;
};

extern int g_NpcNameReputationCount;

// The faction must have [FactionProps].
bool __cdecl PickNpcNameGender(ReputationGroupID affiliation, NpcNameParams* params);

// The faction must have [FactionProps]. Always true.
bool __cdecl BuildNpcName(ReputationGroupID affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader);

bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out);

// The name is the individual_name of the NPC.
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out);
