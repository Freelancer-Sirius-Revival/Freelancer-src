// The mbases.ini loader and the base code declared in BaseDB.h.
//
// Retail: Content.dll.

// Included first, so that the static ids are initialised before s_ContentBases.
#include "Core/StaticIDs.h"

#include "BaseDB.h"
#include "Core/ContentFileNames.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "GenericScripts.h"
#include "Core/ContentRef.h"
#include "RandomMissions/RandomMissionDB.h"
#include "Universe/SystemInfo.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <cstring>
#include <utility>

// Helpers local to this file.
namespace
{
    // By base id.
    std::map<UniverseBaseID, CContentBase> s_ContentBases;

    // Logs a value of the current line that names nothing. problem goes on after "which".
    void ReportWrongName(INIReader* reader, char const* section, char const* what, unsigned int index,
                         char const* problem)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s line %d: [%s] names %s %s, which %s\n", __FILE__,
                __LINE__, reader->GetFileName(), reader->GetLineNum(), section, what,
                reader->GetValueString(index), problem);
    }

    bool RoomExists(BaseRoomID roomID)
    {
        int placement = 0;
        return pub::GF::GetCharacterPlacementByName(roomID, "", placement) != PUB_RESULT_NOT_FOUND;
    }
} // namespace

// Retail: 0x06ea7f60
bool __cdecl LoadBaseNpc(IDString* outNickname, BaseNpc* npc, INIReader* reader,
                         UniverseBaseID baseID)
{
    while (reader->ReadValue())
    {
        if (npc->Desc.ParseValue(reader, outNickname))
            continue;

        if (reader->IsValue("misn"))
        {
            BaseNpcMission mission;
            mission.Type = reader->GetValueString(0);
            mission.MinDifficulty = ClampRmDifficulty(reader->GetValueFloat(1));
            mission.MaxDifficulty = ClampRmDifficulty(reader->GetValueFloat(2));
            npc->Missions.push_back(mission);
        }
        else if (reader->IsValue("bribe"))
        {
            BaseNpcBribe bribe;
            if (bribe.Parse(reader))
                npc->Bribes.push_back(bribe);
        }
        else if (reader->IsValue("know"))
        {
            BaseNpcKnow know;
            if (know.Parse(reader))
                npc->Knows.push_back(know);
        }
        else if (reader->IsValue("rumor") || reader->IsValue("rumor_type2"))
        {
            BaseNpcRumor rumor;
            memset(&rumor, 0, sizeof(rumor));
            if (rumor.Parse(reader))
            {
                npc->Rumors.push_back(rumor);
            }
            else
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s line %d: %s names a story stage or a reputation "
                        "level that does not exist; the line is left out\n",
                        __FILE__, __LINE__, reader->GetFileName(), reader->GetLineNum(),
                        reader->GetNamePtr());
            }
        }
        else if (reader->IsValue("room"))
        {
            BaseRoomID roomID = pub::GF::FindLocation(baseID, reader->GetValueString());
            npc->Rooms.push_back(roomID);
            if (!RoomExists(roomID))
                ReportWrongName(reader, "GF_NPC", "room", 0, "the base does not have; the npc is not there");
        }
    }

    if (outNickname->IsEmpty())
        return false;
    return npc->Desc.IsComplete();
}

CBaseFixture::CBaseFixture()
    : Npc(nullptr), Placement(0)
{
    Fidget.Clear();
    Role.Clear();
}

// Retail: 0x06ea8f80
CContentBase::CContentBase(UniverseBaseID baseID)
    : BaseID(baseID)
{
}

// Helpers local to this file.
namespace
{
    BaseFaction ReadBaseFaction(INIReader* reader)
    {
        BaseFaction faction;
        faction.Weight = -1.0f;
        while (reader->ReadValue())
        {
            if (reader->IsValue("faction"))
            {
                if (pub::Reputation::GetReputationGroup(faction.Group, reader->GetValueString()) != 0)
                    ReportWrongName(reader, "BaseFaction", "faction", 0, "does not exist; it offers no jobs");
            }
            else if (reader->IsValue("weight"))
            {
                faction.Weight = reader->GetValueFloat(0);
            }
            else if (reader->IsValue("mission_type"))
            {
                BaseMissionType missionType;
                missionType.Type = "DestroyMission";
                missionType.MinDifficulty = reader->GetValueFloat(1);
                missionType.MaxDifficulty = reader->GetValueFloat(2);
                missionType.Weight = reader->IsValueEmpty(3) ? 1.0f : reader->GetValueFloat(3);
                faction.MissionTypes.push_back(missionType);
            }
            else if (reader->IsValue("npc"))
            {
                AppendUnique(&faction.Npcs, CreateID(reader->GetValueString()));
            }
        }
        return faction;
    }
} // namespace

// Retail: 0x06eab350
void CContentBase::LoadFactions(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("local_faction"))
            pub::Reputation::GetReputationGroup(LocalFaction, reader->GetValueString());
        else if (reader->IsValue("diff"))
            Diff = reader->GetValueInt(0);
        else
            ReadCommINIData(*reader);
    }

    while (reader->ReadHeader() && !reader->IsHeader("mBase"))
    {
        if (reader->IsHeader("BaseFaction"))
            Factions.push_back(ReadBaseFaction(reader));
    }
}

// Finds the [MBase] section of this base. The next ReadHeader returns the section after it.
void CContentBase::FindBaseSection(INIReader* reader) const
{
    if (!OpenContentDataINI("missions\\mBases.ini", reader))
        return;

    char nickname[0x40] = "";
    UniverseBaseID const id = BaseID;
    pub::GetBaseNickname(nickname, sizeof(nickname), id);
    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("MBase"))
            continue;
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname") &&
                _stricmp(nickname, reader->GetValueString()) == 0)
                return;
        }
    }
}

void CContentBase::LoadRoom(INIReader* reader)
{
    BaseRoom room;
    bool roomExists = false;
    while (reader->ReadValue())
    {
        if (reader->IsValue("nickname"))
        {
            room.RoomID = pub::GF::FindLocation(BaseID, reader->GetValueString());
            roomExists = RoomExists(room.RoomID);
            if (!roomExists)
                ReportWrongName(reader, "MRoom", "room", 0, "the base does not have; its persons are missing");
        }
        else if (reader->IsValue("character_density"))
        {
            room.CharacterDensity = reader->GetValueInt(0);
        }
        else if (reader->IsValue("fixture"))
        {
            RefHandle<CBaseFixture> const fixture = MakeRef<CBaseFixture>();
            unsigned int npcID = CreateID(reader->GetValueString(0));
            std::map<unsigned int, BaseNpc>::iterator npcIt = Npcs.find(npcID);
            if (npcIt != Npcs.end())
            {
                fixture->Npc = &npcIt->second;
                if (pub::GF::GetCharacterPlacementByName(room.RoomID,
                        reader->GetValueString(1), fixture->Placement) == 0)
                {
                    fixture->Fidget = reader->GetValueString(2);
                    fixture->Role = reader->GetValueString(3);
                    room.Fixtures.push_back(fixture);
                }
                else if (roomExists)
                {
                    ReportWrongName(reader, "MRoom", "place", 1, "the room does not have; the person is missing");
                }
            }
            else
            {
                ReportWrongName(reader, "MRoom", "person", 0,
                                "has no [GF_NPC] above this line; the person is missing");
            }
        }
    }
    if (IsSetID(room.RoomID))
        Rooms.push_back(room);
}

// Gives the npcs of each faction its affiliation. An npc without a [GF_NPC] leaves the faction,
// because BasePop needs a record for every npc it draws.
void CContentBase::AssignNpcFactions()
{
    for (BaseFaction& faction : Factions)
    {
        std::vector<unsigned int>::iterator npcID = faction.Npcs.begin();
        while (npcID != faction.Npcs.end())
        {
            std::map<unsigned int, BaseNpc>::iterator npcIt = Npcs.find(*npcID);
            if (npcIt == Npcs.end())
            {
                char baseNickname[0x40] = "";
                UniverseBaseID const baseID = BaseID;
                pub::GetBaseNickname(baseNickname, sizeof(baseNickname), baseID);
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: mBases.ini: [mBase] %s: [BaseFaction] 0x%08x names "
                        "npc 0x%08x, which has no [GF_NPC]; the npc is left out\n",
                        __FILE__, __LINE__, baseNickname, (unsigned int)faction.Group, *npcID);
                npcID = faction.Npcs.erase(npcID);
                continue;
            }
            npcIt->second.Desc.Affiliation = faction.Group;
            ++npcID;
        }
    }
}

// Retail: 0x06eaa820
void CContentBase::Load(INIReader* reader)
{
    int previousCount = LoadCount;
    ++LoadCount;
    if (previousCount != 0)
        return;

    INIReader ownReader;
    INIReader* current = reader;
    if (current == nullptr)
    {
        current = &ownReader;
        FindBaseSection(current);
        current->WarnUnknownNames(MBASES_NAMES);
    }

    while (current->ReadHeader())
    {
        if (current->IsHeader("MVendor"))
        {
            while (current->ReadValue())
            {
                if (current->IsValue("num_offers"))
                {
                    VendorOffersMin = current->GetValueInt(0);
                    VendorOffersMax = current->GetValueInt(1);
                }
            }
        }
        else if (current->IsHeader("GF_NPC"))
        {
            BaseNpc npc;
            IDString nickname;
            nickname.Clear();
            if (!LoadBaseNpc(&nickname, &npc, current, BaseID))
            {
                char baseNickname[0x40] = "";
                UniverseBaseID const baseID = BaseID;
                pub::GetBaseNickname(baseNickname, sizeof(baseNickname), baseID);
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: mBases.ini: [mBase] %s: [GF_NPC] 0x%08x lacks a "
                        "nickname, body, voice or individual_name; the npc is left out\n",
                        __FILE__, __LINE__, baseNickname, nickname.ID);
                continue;
            }
            Npcs.insert(std::pair<unsigned int const, BaseNpc>(nickname.ID, npc));
        }
        else if (current->IsHeader("mRoom"))
        {
            LoadRoom(current);
        }
        else if (current->IsHeader("mBase"))
        {
            break;
        }
    }

    AssignNpcFactions();
}

// Retail: 0x06eab1c0
void CContentBase::Unload()
{
    if (--LoadCount != 0)
        return;
    RoomStates.clear();
    Rooms.clear();
    Npcs.clear();
}

// Retail: 0x06eac110
BaseRoomState* CContentBase::FindRoomState(BaseRoomID roomID)
{
    std::map<BaseRoomID, BaseRoomState>::iterator it = RoomStates.find(roomID);
    if (it == RoomStates.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06eac0c0
CContentBase* FindContentBaseInfo(UniverseBaseID baseID)
{
    std::map<UniverseBaseID, CContentBase>::iterator it = s_ContentBases.find(baseID);
    if (it == s_ContentBases.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06eab770
BaseFaction* CContentBase::FindFaction(ReputationGroupID group)
{
    for (BaseFaction& faction : Factions)
    {
        if (faction.Group == group)
            return &faction;
    }
    return nullptr;
}

// The rooms and characters are read when the first player enters the base.
// Retail: 0x06eab790
void __cdecl BuildContentBases()
{
    UniverseBaseID baseID = NO_BASE_ID;
    while (pub::NextBaseID(baseID))
    {
        CContentBase base(baseID);
        s_ContentBases.insert(std::pair<UniverseBaseID const, CContentBase>(baseID, base));
    }

    INIReader reader;
    if (OpenContentDataINI("missions\\mBases.ini", &reader))
    {
        reader.WarnUnknownNames(MBASES_NAMES);
        reader.ReadHeader();
    }
    while (!reader.IsEnd())
    {
        // After an [MBase] with an unknown base its other sections follow.
        if (!reader.IsHeader("mBase"))
        {
            reader.ReadHeader();
            continue;
        }
        // Any first key counts as the nickname here, but FindBaseSection needs its name. This call
        // is only for the warning about unknown names.
        reader.ReadValue();
        (void)reader.IsValue("nickname");
        UniverseBaseID id;
        if (pub::GetBaseID(id, reader.GetValueString()) == 0)
        {
            std::map<UniverseBaseID, CContentBase>::iterator it = s_ContentBases.find(id);
            if (it != s_ContentBases.end())
            {
                it->second.LoadFactions(&reader);
                continue;
            }
        }
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: %s: line %d: [MBase] %s is no base of universe.ini; its "
              "sections are ignored\n",
              __FILE__, __LINE__, reader.GetFileName(), reader.GetLineNum(),
              reader.GetValueString());
        reader.ReadHeader();
    }
}

// The save adds nothing to the game data.
// Retail: 0x06eabf40
void __cdecl LoadDynBaseInfo(INIReader* reader)
{
    s_ContentBases.clear();
    BuildContentBases();

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("DynBaseInfo"))
            continue;
        while (reader->ReadValue())
        {
            if (!reader->IsValue("nickname"))
                continue;

            UniverseBaseID id;
            pub::GetBaseID(id, reader->GetValueString());
            break;
        }
    }
}

// Retail: 0x06eabe80
void __cdecl UnloadContentBases()
{
    s_ContentBases.clear();
}

// Retail: 0x06eac090
void __cdecl SaveContentBases(FILE* /*File*/)
{
}

// Retail: 0x06eacd40
unsigned int CContentRefObject::AddRef()
{
    ++m_ReferenceCount;
    return m_ReferenceCount;
}

// Retail: 0x06eacd50
unsigned int CContentRefObject::Release()
{
    unsigned int count = --m_ReferenceCount;
    if (count == 0)
        delete this;
    return count;
}

// Retail: 0x06ea9310
CSystemInfo* CContentBase::GetSystemInfo() const
{
    StarSystemID systemID;
    if (pub::GetSystem(systemID, BaseID) != 0)
        return nullptr;
    return FindSystemInfo(systemID);
}

// Types and helpers local to this file.
namespace
{
    // Finds the first object that docks with BaseID.
    struct CBaseDockObjectFinder : public pub::System::CSysObjEnumerator
    {
        UniverseBaseID BaseID = NO_BASE_ID;
        Vector* OutPosition = nullptr;
        WorldObjectID* OutNickname = nullptr;

        // Retail: 0x06eac560
        bool OnObject(pub::System::SysObj const* object) override
        {
            if (object->DockWith != BaseID)
                return true;
            *OutNickname = (WorldObjectID)pub::GetNicknameID(object->Nickname);
            *OutPosition = object->Pos;
            return false;
        }
    };
} // namespace

// Retail: 0x06eac4d0
WorldObjectID CContentBase::FindDockObject(Vector* outPosition) const
{
    WorldObjectID nickname = NO_OBJECT_ID;
    CBaseDockObjectFinder finder;
    finder.BaseID = BaseID;
    finder.OutPosition = outPosition;
    finder.OutNickname = &nickname;

    // A base outside every system has no dock object.
    StarSystemID systemID;
    CSystemInfo const* system = nullptr;
    if (pub::GetSystem(systemID, BaseID) == 0)
        system = FindSystemInfo(systemID);
    if (system == nullptr)
        return nickname;
    pub::System::EnumerateObjects(system->GetSystemID(), finder);
    return nickname;
}

// Retail: 0x06eac2c0
int CContentBase::GetRoomDensity(BaseRoomID roomID) const
{
    for (BaseRoom const& room : Rooms)
    {
        if (room.RoomID == roomID)
            return room.CharacterDensity;
    }
    return 0;
}

// Retail: 0x06eaa0f0
void CContentBase::GetCommoditiesForSale(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesForSale(BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<TradeGoodID> goods((size_t)count);
    pub::Market::GetCommoditiesForSale(BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        BaseCommodity const entry = {goods[index], 1};
        out->push_back(entry);
    }
}

// Retail: 0x06eaa250
void CContentBase::GetCommoditiesInDemand(std::vector<BaseCommodity>* out) const
{
    int count = 0;
    pub::Market::GetNumCommoditiesInDemand(BaseID, &count);
    if (count == 0)
    {
        out->clear();
        return;
    }
    std::vector<TradeGoodID> goods((size_t)count);
    pub::Market::GetCommoditiesInDemand(BaseID, goods.data(), &count);
    if (out->capacity() < (size_t)count)
        out->reserve((size_t)count);
    for (int index = 0; index < count; ++index)
    {
        int minInventory = 0;
        pub::Market::GetMinInventory(BaseID, goods[index], minInventory);
        BaseCommodity const entry = {goods[index], (unsigned int)minInventory};
        out->push_back(entry);
    }
}

// Helpers local to this file.
namespace
{
    // True when the placement is reserved, or when the player already sees a character in the
    // role. The character then gets one more use and keeps its offer.
    bool FillsFixture(BaseRoomState& state, CBaseFixture const& fixture, GameClientID playerID)
    {
        if (state.HasLock(playerID, fixture.Placement))
            return true;
        BarCharacterList::iterator character;
        if (!state.FindCharacter(fixture.Role, playerID, &character))
            return false;
        ++character->UseCount;
        state.CharacterRefs.push_back(character);
        return true;
    }
} // namespace

// Retail: 0x06eaa3e0
void CContentBase::OnPlayerEnter(GameClientID playerID)
{
    for (BaseRoom const& room : Rooms)
    {
        for (RefHandle<CBaseFixture> const& fixture : room.Fixtures)
        {
            BaseRoomState* state = FindRoomState(room.RoomID);
            if (state != nullptr && FillsFixture(*state, *fixture, playerID))
                continue;

            BaseNpc const* npc = fixture->Npc;
            BarCharacterDesc desc(npc->Desc, playerID, room.RoomID, fixture->Placement);
            desc.Role = fixture->Role.Data;
            desc.Fidget = fixture->Fidget.Data;
            desc.Nickname = npc->Desc.Nickname;

            BarCharacterList::iterator character = AddBarCharacter(&desc);
            RoomStates[room.RoomID].CharacterRefs.push_back(character);

            BarOffer offer;
            npc->ChooseOffer(&offer, FindContentPlayerState(playerID));
            character->Offer = offer;
            StartBarCharacterScript(character);
        }
    }
}

// Retail: 0x06eaa790
void CContentBase::OnPlayerExit(GameClientID playerID)
{
    for (auto& [roomID, state] : RoomStates)
    {
        std::list<BarCharacterList::iterator>& refs = state.CharacterRefs;
        std::list<BarCharacterList::iterator>::iterator ref = refs.begin();
        while (ref != refs.end())
        {
            if ((*ref)->PlayerID == playerID)
            {
                RemoveBarCharacter(-1, *ref, nullptr);
                ref = refs.erase(ref);
            }
            else
            {
                ++ref;
            }
        }
    }
}
