// Builds the names of NPC ships and pilots.
//
// Retail: Content.dll.

#include "NpcNames.h"

#include "FactionProps.h"
#include "Core/ContentInternal.h"
#include "Core/RandomIndex.h"
#include "NpcArchetypes.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"

#include <cstdint>

// Helpers local to this file.
namespace
{
    // False names freighters like large ships, if their faction has large_ship_names.
    bool s_FreightersNamedLikeFighters = true;

    const DecompExtended::Key NPC_NAME_KEYS[] = {
        DecompExtended::Bool("NpcNames", "freighters_named_like_fighters",
                           &s_FreightersNamedLikeFighters, true, DecompExtended::SIDE_SERVER,
                           "NPC freighters get pilot names like fighters; false gives them the "
                           "ship name, large ship designation and large ship name of capital "
                           "ships (only in factions with large_ship_names)."),
    };

    DecompExtended::Registration s_NpcNameKeysRegistration(NPC_NAME_KEYS);

    // The designation and number of the request, or free ones when it has none. They count as
    // used.
    void AppendFormationDesig(FactionNames* names, NpcNameRequest const& request, FmtStr* out)
    {
        int desig = request.Desig;
        int desigNumber = request.DesigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->AppendString((unsigned int)desig);
        out->AppendInt((unsigned int)desigNumber);
    }

    // The name counts as used.
    void AppendPilotName(FactionNames* names, CostumeGender gender, FmtStr* out)
    {
        int first = 0;
        int last = 0;
        names->PickPilotName(&first, &last, gender, true);
        out->AppendString((unsigned int)first);
        out->AppendString((unsigned int)last);
    }

    int NameValue(FmtStr::Val const* node)
    {
        return (int)node->Value;
    }
} // namespace

// The ids that BuildNpcName has reserved. An escort has only a last name, 1 stands for the first
// one.
// Retail: 0x06f322a0
bool __cdecl ReadPilotNameIDs(FmtStr const* second, int* outFirst, int* outLast)
{
    *outLast = 1;
    *outFirst = 1;
    switch (second->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER:
    case NPC_NAME_LEADER:
    case NPC_NAME_RANKED_PILOT:
    {
        FmtStr::Val const* node = second->GetHead()->Next;
        *outFirst = NameValue(node);
        *outLast = NameValue(node->Next);
        return true;
    }
    case NPC_NAME_PILOT:
    {
        FmtStr::Val const* node = second->GetHead();
        *outFirst = NameValue(node);
        *outLast = NameValue(node->Next);
        return true;
    }
    case NPC_NAME_ESCORT:
        *outLast = NameValue(second->GetHead()->Next->Next->Next);
        return true;
    default:
        return false;
    }
}

// The name of a large ship.
// Retail: 0x06f32320
bool __cdecl ReadLargeShipNameID(FmtStr const* second, int* out)
{
    *out = 1;
    if (second->GetMadLibID() != NPC_NAME_LONE_LARGE_SHIP && second->GetMadLibID() != NPC_NAME_LARGE_SHIP)
        return false;
    *out = NameValue(second->GetHead()->Next->Next);
    return true;
}

// The formation designation. A named leader has no name word before it.
// Retail: 0x06f32350
bool __cdecl ReadFormationDesig(FmtStr const* first, int* out)
{
    *out = 1;
    switch (first->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER_FIRST:
    case NPC_NAME_LONE_LARGE_SHIP_FIRST:
    case NPC_NAME_LARGE_SHIP_FIRST:
    case NPC_NAME_ESCORT_FIRST:
    case NPC_NAME_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next);
        return true;
    case NPC_NAME_NAMED_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next);
        return true;
    default:
        return false;
    }
}

// The number after the formation designation.
// Retail: 0x06f323c0
bool __cdecl ReadFormationNumber(FmtStr const* first, int* out)
{
    *out = -1;
    switch (first->GetMadLibID())
    {
    case NPC_NAME_LONE_FIGHTER_FIRST:
    case NPC_NAME_LONE_LARGE_SHIP_FIRST:
    case NPC_NAME_LARGE_SHIP_FIRST:
    case NPC_NAME_ESCORT_FIRST:
    case NPC_NAME_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next->Next);
        return true;
    case NPC_NAME_NAMED_LEADER_FIRST:
        *out = NameValue(first->GetHead()->Next->Next);
        return true;
    default:
        return false;
    }
}

// Always returns false, but calls rand.
// Retail: 0x06f32420
bool __cdecl RollNpcNameValue(int* out)
{
    *out = RandomIndex(5) + 1;
    return false;
}

// Retail: 0x06f31670
NpcNameRequest::NpcNameRequest(int nameIndex, int formationSize, int escortNumber,
                                 int desig, int desigNumber)
    : NameIndex(nameIndex)
    , Desig(desig)
    , DesigNumber(desigNumber)
    , FormationSize(formationSize)
    , EscortNumber(escortNumber)
{
}

CNpcNameReputation::CNpcNameReputation(NpcNameParams const* params)
{
    pub::Reputation::Alloc(m_Reputation, params->First, params->Second);
    pub::Reputation::SetAffiliation(m_Reputation, params->Affiliation);
}

// The names can be used again after 30 seconds.
// Retail: 0x06f316c0
CNpcNameReputation::~CNpcNameReputation()
{
    int pilotFirst;
    int pilotLast;
    int largeShipName;
    int desig;
    int desigNumber;
    {
        FmtStr first;
        FmtStr second;
        pub::Reputation::GetName(m_Reputation, first, second);
        ReadPilotNameIDs(&second, &pilotFirst, &pilotLast);
        ReadLargeShipNameID(&second, &largeShipName);
        ReadFormationDesig(&first, &desig);
        ReadFormationNumber(&first, &desigNumber);
        // The value is not used; the call of rand is kept.
        int unused;
        RollNpcNameValue(&unused);
    }

    FactionNames* names = GetFactionNames(GetAffiliation());
    if (pilotFirst != 1 || pilotLast != 1)
        names->ReleasePilotName(pilotFirst, pilotLast, false);
    if (largeShipName != 1)
        names->ReleaseLargeShipName(largeShipName, false);
    if (desig != 1)
        names->ReleaseFormationDesig(desig, desigNumber, false);

    if (m_Reputation != -1)
        pub::Reputation::Free(m_Reputation);
}

// Retail: 0x06f31ec0
bool CNpcNameReputation::GetFormationDesig(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return ReadFormationDesig(&first, out);
}

// Retail: 0x06f32020
bool CNpcNameReputation::GetFormationDesigNumber(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return ReadFormationNumber(&first, out);
}

// Retail: 0x06f32190
bool CNpcNameReputation::RollNameValue(int* out) const
{
    return RollNpcNameValue(out);
}

// Retail: 0x06f319b0
bool __cdecl PickNpcNameGender(ReputationGroupID affiliation, NpcNameParams* params)
{
    return GetFactionProps(affiliation)->PickGender(&params->Gender);
}

// Reserves the names it uses. The first string names the formation, the second the pilot or ship.
// Retail: 0x06f319d0
bool __cdecl BuildNpcName(ReputationGroupID affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader)
{
    out->Affiliation = affiliation;
    FactionNames* names = GetFactionNames(affiliation);

    if (request->NameIndex != 0)
    {
        unsigned int shipType;
        pub::GetType(request->ShipArchID, shipType);
        unsigned int fighterNamedTypes = OBJ_FIGHTER | OBJ_FREIGHTER;
        if (!s_FreightersNamedLikeFighters && names->HasLargeShipNames())
            fighterNamedTypes = OBJ_FIGHTER;
        bool const fighterNamed = (shipType & fighterNamedTypes) != 0;

        unsigned int firstID;
        if (request->FormationSize == 1)
            firstID = fighterNamed ? NPC_NAME_LONE_FIGHTER_FIRST : NPC_NAME_LONE_LARGE_SHIP_FIRST;
        else if (fighterNamed)
            firstID = request->EscortNumber == 0 ? NPC_NAME_LEADER_FIRST : NPC_NAME_ESCORT_FIRST;
        else
            firstID = NPC_NAME_LARGE_SHIP_FIRST;
        out->First.BeginMadLib(firstID);
        out->First.AppendString(names->GetShortGroupName());
        out->First.AppendString(names->GetNameID(request->NameIndex));
        AppendFormationDesig(names, *request, &out->First);

        if (fighterNamed)
        {
            unsigned int secondID;
            if (request->FormationSize == 1)
                secondID = NPC_NAME_LONE_FIGHTER;
            else if (request->EscortNumber == 0)
                secondID = NPC_NAME_LEADER;
            else
                secondID = NPC_NAME_ESCORT;
            out->Second.BeginMadLib(secondID);
            if (out->Second.GetMadLibID() != NPC_NAME_ESCORT)
            {
                out->Second.AppendString(names->GetRankDesig(request->RankLevel));
                AppendPilotName(names, out->Gender, &out->Second);
                return true;
            }
            out->Second.AppendString(NPC_NAME_ESCORT_WORD);
            out->Second.AppendInt((unsigned int)request->EscortNumber);
            out->Second.AppendString(names->GetRankDesig(request->RankLevel));
            int pilotLast = 0;
            names->PickPilotName(nullptr, &pilotLast, out->Gender, true);
            out->Second.AppendString((unsigned int)pilotLast);
            return true;
        }

        out->Second.BeginMadLib(request->FormationSize == 1 ? NPC_NAME_LONE_LARGE_SHIP : NPC_NAME_LARGE_SHIP);
        unsigned int shipName;
        pub::GetShipArchSTRID(request->ShipArchID, shipName);
        out->Second.AppendString(shipName);
        out->Second.AppendString((unsigned int)names->GetLargeShipDesig());
        int largeShipName;
        names->PickLargeShipName(&largeShipName, true);
        out->Second.AppendString((unsigned int)largeShipName);
        return true;
    }

    if (namedLeader)
    {
        out->First.BeginMadLib(NPC_NAME_NAMED_LEADER_FIRST);
        out->First.AppendString(names->GetShortGroupName());
        AppendFormationDesig(names, *request, &out->First);
    }

    if (request->RankLevel != 0)
    {
        out->Second.BeginMadLib(NPC_NAME_RANKED_PILOT);
        out->Second.AppendString(names->GetRankDesig(request->RankLevel));
    }
    else
    {
        out->Second.BeginMadLib(NPC_NAME_PILOT);
    }
    AppendPilotName(names, out->Gender, &out->Second);
    return true;
}

// Retail: 0x06f31910
bool __cdecl CreateNpcNameReputation(NpcNameParams const* params, CContentPlayerStateBase** out)
{
    CNpcNameReputation* object = new CNpcNameReputation(params);
    *out = object;
    return object != nullptr;
}

// Retail: 0x06f31d40
bool __cdecl CreateMsnNpcReputation(MsnNpc const* npc, CContentPlayerStateBase** out)
{
    NpcNameParams name;
    name.Second.BeginMadLib((unsigned int)npc->IndividualName);
    name.Affiliation = npc->Affiliation;

    CNpcNameReputation* object = new CNpcNameReputation(&name);
    *out = object;
    return object != nullptr;
}
