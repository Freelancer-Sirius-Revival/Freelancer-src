// Builds the names of NPC ships and pilots.
//
// Retail: Content.dll.

#include "NpcNames.h"

#include "FactionProps.h"
#include "Core/ContentInternal.h"
#include "NpcArchetypes.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"

#include <cstdint>

int g_NpcNameReputationCount = 0;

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
} // namespace

// Retail: 0x06f31650
NpcNameRequest::NpcNameRequest()
    : NameIndex(0)
    , Desig(0)
    , DesigNumber(0)
    , FormationSize(1)
    , EscortNumber(0)
    , RankLevel(0)
    , ShipArchID(0)
{
}

// The caller must set RankLevel and ShipArchID.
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
    ++g_NpcNameReputationCount;
}

// The names can be used again after 30 seconds.
// Retail: 0x06f316c0
CNpcNameReputation::~CNpcNameReputation()
{
    int pilotFirst;
    int pilotLast;
    int largeShipName = 1;
    int desig = 1;
    int desigNumber;
    {
        FmtStr first;
        FmtStr second;
        pub::Reputation::GetName(m_Reputation, first, second);
        GetSecondNameValues(&first, &second, &pilotFirst, &pilotLast);
        if (second.GetMadLibID() == NPC_NAME_LONE_LARGE_SHIP || second.GetMadLibID() == NPC_NAME_LARGE_SHIP)
            largeShipName = (int)second.GetHead()->Next->Next->Value;
        GetFirstNameValue(&first, &second, &desig);
        // The value is not used; the call of rand is kept.
        GetFirstNameLastValue(&first, &second, &desigNumber);
        int unused;
        RollNpcNameValue(&first, &second, &unused);
    }

    unsigned int affiliation = GetAffiliation();
    FactionNames* names = GetFactionNames(&affiliation);
    if (pilotFirst != 1 || pilotLast != 1)
        names->ReleasePilotName(pilotFirst, pilotLast, false);
    if (largeShipName != 1)
        names->ReleaseLargeShipName(largeShipName, false);
    if (desig != 1)
        names->ReleaseFormationDesig(desig, desigNumber, false);

    if (m_Reputation != -1)
        pub::Reputation::Free(m_Reputation);
    --g_NpcNameReputationCount;
}

// Retail: 0x06f31ec0
bool CNpcNameReputation::GetFormationDesig(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameValue(&first, &second, out);
}

// Retail: 0x06f32020
bool CNpcNameReputation::GetFormationDesigNumber(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return GetFirstNameLastValue(&first, &second, out);
}

// Retail: 0x06f32190
bool CNpcNameReputation::RollNameValue(int* out) const
{
    FmtStr first;
    FmtStr second;
    pub::Reputation::GetName(m_Reputation, first, second);
    return RollNpcNameValue(&first, &second, out);
}

// Retail: 0x06f319b0
bool __cdecl PickNpcNameGender(unsigned int affiliation, NpcNameParams* params)
{
    return GetFactionProps(&affiliation)->PickGender(&params->Gender);
}

// Reserves the names it uses. The first string names the formation, the second the pilot or ship.
// Retail: 0x06f319d0
bool __cdecl BuildNpcName(unsigned int affiliation, NpcNameRequest const* request,
                          NpcNameParams* out, bool namedLeader)
{
    out->Affiliation = affiliation;
    FactionNames* names = GetFactionNames(&affiliation);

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
        int desig = request->Desig;
        int desigNumber = request->DesigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->First.AppendString((unsigned int)desig);
        out->First.AppendInt((unsigned int)desigNumber);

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
            int pilotFirst = 0;
            int pilotLast = 0;
            if (out->Second.GetMadLibID() != NPC_NAME_ESCORT)
            {
                out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
                names->PickPilotName(&pilotFirst, &pilotLast, out->Gender, true);
                out->Second.AppendString((unsigned int)pilotFirst);
                out->Second.AppendString((unsigned int)pilotLast);
                return true;
            }
            out->Second.AppendString(NPC_NAME_ESCORT_WORD);
            out->Second.AppendInt((unsigned int)request->EscortNumber);
            out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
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
        int desig = request->Desig;
        int desigNumber = request->DesigNumber;
        if (desig != 0)
            names->AddFormationDesigUse(desig, desigNumber);
        else
            names->PickFormationDesig(&desig, &desigNumber, true);
        out->First.AppendString((unsigned int)desig);
        out->First.AppendInt((unsigned int)desigNumber);
    }

    if (request->RankLevel != 0)
    {
        out->Second.BeginMadLib(NPC_NAME_RANKED_PILOT);
        out->Second.AppendString(names->GetRankDesig(&request->RankLevel));
    }
    else
    {
        out->Second.BeginMadLib(NPC_NAME_PILOT);
    }
    int pilotFirst = 0;
    int pilotLast = 0;
    names->PickPilotName(&pilotFirst, &pilotLast, out->Gender, true);
    out->Second.AppendString((unsigned int)pilotFirst);
    out->Second.AppendString((unsigned int)pilotLast);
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
