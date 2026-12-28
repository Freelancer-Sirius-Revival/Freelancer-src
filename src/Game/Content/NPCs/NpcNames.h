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
    NpcNameRequest() = default;
    // RankLevel and ShipArchID keep their initial values.
    NpcNameRequest(int nameIndex, int formationSize, int escortNumber, int desig,
                    int desigNumber);

    // GuideType of the formation. 0 builds only the name of the pilot.
    int NameIndex = 0;
    int Desig = 0;              // formation designation, 0 to draw one
    int DesigNumber = 0;        // number for Desig
    // Number of ships, 1 without a formation.
    int FormationSize = 1;
    // Place in the formation, 0 for the leader.
    int EscortNumber = 0;
    int RankLevel = 0;          // 0 for a pilot without a rank
    GameArchetypeID ShipArchID = NO_ARCHETYPE_ID;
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

// These read the ids from the two parts of a name that BuildNpcName has built. When the name has
// no such id they return false and set the output to 1, the number to -1.
bool __cdecl ReadPilotNameIDs(FmtStr const* second, int* outFirst, int* outLast);
bool __cdecl ReadLargeShipNameID(FmtStr const* second, int* out);
bool __cdecl ReadFormationDesig(FmtStr const* first, int* out);
bool __cdecl ReadFormationNumber(FmtStr const* first, int* out);

// Draws 1 to 5 and returns false.
bool __cdecl RollNpcNameValue(int* out);

// The faction must have [FactionProps].
bool __cdecl PickNpcNameGender(ReputationGroupID affiliation, NpcNameParams* params);

// The faction must have [FactionProps]. Always true.
bool __cdecl BuildNpcName(ReputationGroupID affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader);

bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out);

// The name is the individual_name of the NPC.
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out);
