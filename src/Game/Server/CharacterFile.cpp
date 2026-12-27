// Reads and writes the character files and copies a saved character into a player slot. The
// parser fills PlayerData::SavedCharacters; only the selection of a character changes the slot.
//
// Retail: Server.dll, Server\PlayerDB.cpp, class PlayerData.

#include "Common/PubAI.h"
#include "Server/Pub.h"
#include "Common/RemotePhysics.h"
#include "Server/Controller.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Common/Loadout.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/FLIDMaker.h"
#include "Common/Csys.h"
#include "Common/Reputation.h"
#include "Common/NewCharDB.h"
#include "Common/DecompExtended.h"
#include "Server/IServerTypes.h"
#include "DACOM/DACOM.h"
#include "RPC/IClient.h"
#include "RPC/Packet.h"
#include "Decomp/MsvcrtCompat.h"
#include "ServerInternal.h"
#include "ServerPluginApi.h"
#include "Space/SrvGameObject.h"
#include "Resources/StringIDs.h"
#include "Common/RichText.h"

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cwchar>
#include <ctime>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Constants, variables and helpers local to this file.
namespace
{

unsigned int const MISSION_LOG_VALUE_FIELDS = 3;

constexpr float FULL_FEELING_REPLACEMENT = 0.95f;
constexpr int DEFAULT_MONEY = 1968;
constexpr unsigned int DEFAULT_INTERFACE = 3;
constexpr int MAX_SAVE_NAME_ATTEMPTS = 200;
constexpr int AUTOSAVE_DESCRIPTION_CHARS = 512;

// The file that PlayerData::SaveGame has written last. MissionSave copies it.
char s_LastSavePath[MAX_PATH];

// Returns the characters copied, without the terminator.
// Retail: 0x06d03cf0
unsigned int CopyBoundedString(char* dst, unsigned int size, char const* src)
{
    if (src == nullptr)
        return 0;
    unsigned int length = (unsigned int)strlen(src);
    if (length >= size)
        length = size - 1;
    memcpy(dst, src, length);
    dst[length] = '\0';
    return length;
}

} // namespace

// Types and helpers local to this file.
namespace
{

// One of the two costumes and the tables for its parts.
struct CostumeTarget
{
    Costume* Target;
    CostumeDescriptions const* Descriptions;

    unsigned int FindPartID(int typeID, char const* name, char const* file) const;

    unsigned int FindAccessoryID(char const* name, char const* file) const;
};

// 0 and a warning for an unknown part.
// Retail: 0x06d48c80
unsigned int CostumeTarget::FindPartID(int typeID, char const* name, char const* file) const
{
    unsigned int id = 0;
    Bodypart const* part = Descriptions->FindBodypart(typeID, name);
    if (part != nullptr)
        id = part->ID;
    if (id == 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid costume part (%s) in (%s)\n",
              __FILE__, __LINE__, name, file);
    }
    return id;
}

// 0 and a warning for an unknown accessory.
// Retail: 0x06d48cd0
unsigned int CostumeTarget::FindAccessoryID(char const* name, char const* file) const
{
    unsigned int id = 0;
    Accessory const* accessory = Descriptions->FindAccessory(name);
    if (accessory != nullptr)
        id = accessory->ID;
    if (id == 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid accessory (%s) in character (%s)\n",
              __FILE__, __LINE__, name, file);
    }
    return id;
}

// Reads what Server_FormatMissionLogEntry has written. The entry ends when the line has no more
// fields. A nav marker is written as a pointer, so it gets an empty NavMarker.
// Retail: 0x06d4ca60
FmtStr ReadMissionLogEntry(INIReader const& reader, unsigned int& index)
{
    unsigned int const madLibID = (unsigned int)reader.GetValueInt(index++);
    int const count = reader.GetValueInt(index++);

    FmtStr local;
    local.BeginMadLib(madLibID);

    for (int i = 0; i < count; ++i)
    {
        if (index + MISSION_LOG_VALUE_FIELDS > reader.GetNumParameters())
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: a log line counts %d values for text 0x%08x but "
                  "holds only %d; the rest is left out\n",
                  __FILE__, __LINE__, reader.GetFileName(), count, madLibID, i);
            break;
        }
        int const data = reader.GetValueInt(index++);
        int const tag = reader.GetValueInt(index++);
        unsigned char const flags = (unsigned char)reader.GetValueInt(index++);
        void const* dataPointer = reinterpret_cast<void*>((intptr_t)data);
        if ((short)tag == FmtStr::TAG_FMT_STR)
        {
            // The Val owns it.
            dataPointer = new FmtStr(ReadMissionLogEntry(reader, index));
        }
        else if ((short)tag == FmtStr::TAG_NAV_MARKER)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: a log line holds a nav marker for text 0x%08x, "
                  "which a character file cannot restore; the marker is left empty\n",
                  __FILE__, __LINE__, reader.GetFileName(), madLibID);
            // The Val owns it.
            dataPointer = new FmtStr::NavMarker();
        }
        FmtStr::Val* node = new FmtStr::Val((unsigned short)tag, dataPointer, flags);
        local.Append(node);
    }
    return FmtStr(local);
}

// Gets the feeling of each group towards the group of the player. A feeling of 1.0 or more
// becomes 0.95.
struct CRepGroupRelationsCB : public ::Reputation::CRepGroupCB
{
private:
    PlayerData::SavedCharacter* m_Record;
    ReputationGroupID m_GroupID;

public:
    void SetRecord(PlayerData::SavedCharacter* value) { m_Record = value; }
    void SetGroupID(ReputationGroupID value) { m_GroupID = value; }

    // Retail: 0x06d46f10
    char Execute(ReputationGroupID const* otherGroupID) override
    {
        float feeling = 0.0f;
        ::Reputation::GetFeelingsTowards(*otherGroupID, m_GroupID, feeling);
        if (feeling >= 1.0)
            feeling = FULL_FEELING_REPLACEMENT;
        ::Reputation::Relation entry;
        entry.GroupID = *otherGroupID;
        entry.Feeling = feeling;
        m_Record->Relations.push_back(entry);
        return 1;
    }
};

FixedString<16> MakeGroupName(char const* text)
{
    FixedString<16> name;
    name = text;
    return name;
}

// For `name` and `description`.
std::wstring LoadHexTextKey(INIReader& reader)
{
    wchar_t wide[0x400];
    HexToWide(reader.GetValueString(), wide);
    return wide;
}

// For the counters and `money`. Cuts the fraction and keeps the low 32 bits.
int LoadCountKey(INIReader& reader)
{
    return (int)(long long)reader.GetValueFloat(0);
}

void LoadTimestampKey(INIReader const& reader, PlayerData::SavedCharacter& record)
{
    if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
    {
        record.TimestampHigh = 0;
        record.TimestampLow = 0;
        return;
    }
    record.TimestampHigh = (unsigned int)reader.GetValueInt(0);
    record.TimestampLow = (unsigned int)reader.GetValueInt(1);
}

// Sets the ship, by its ID or its nickname, and its undamaged collision groups. false for an
// unknown ship: the character cannot be loaded.
bool LoadShipKey(INIReader& reader, PlayerData::SavedCharacter& record, char const* path)
{
    // Ids are written as unsigned numbers, which the atoi of the UCRT would limit to 0x7fffffff.
    record.ShipArchetype = (GameArchetypeID)MsvcrtAtoi(reader.GetValueString());
    if (record.ShipArchetype == NO_ARCHETYPE_ID)
    {
        IDString nickname;
        nickname.ID = CreateID(reader.GetValueString());
        record.ShipArchetype = Archetype::GetShipID(nickname);
    }
    Archetype::CShipArchetype const* ship = Archetype::GetShip(record.ShipArchetype);
    if (ship == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: %s: [Player] ship_archetype = %s names no ship; "
              "the character is not loaded\n",
              __FILE__, __LINE__, path, reader.GetValueString());
        return false;
    }
    ship->GetUndamagedCollisionGroupList(record.CollisionGroups);
    ship->GetUndamagedCollisionGroupList(record.BaseCollisionGroups);
    return true;
}

// 0 and an error line for an unknown system.
StarSystemID LoadSystemKey(INIReader& reader, char const* path)
{
    StarSystemID const systemID = Universe::GetSystemID(reader.GetValueString());
    if (systemID == NO_SYSTEM_ID)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: game (%s) has invalid system name (%s) in player file (%s)\n",
              __FILE__, __LINE__, reader.GetFileName(), reader.GetValueString(), path);
    }
    return systemID;
}

// For `base` and `last_base`. 0 and an error line for an unknown base.
UniverseBaseID LoadBaseKey(INIReader& reader, char const* key, char const* path)
{
    UniverseBaseID const baseID = Universe::GetBaseID(reader.GetValueString());
    if (baseID == NO_BASE_ID)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: game (%s) has invalid %s name (%s) in player file (%s)\n",
              __FILE__, __LINE__, reader.GetFileName(), key, reader.GetValueString(), path);
    }
    return baseID;
}

// Whether a character can be on the base: the game has the base and its system.
bool IsKnownBase(UniverseBaseID baseID)
{
    Universe::IBase const* const base = Universe::GetBase(baseID);
    return base != nullptr && Universe::GetSystem(base->SystemID) != nullptr;
}

// A callback of ForEachFaction. Ends the search at a home base that the game has.
bool __cdecl FindKnownHomeBase(unsigned /*factionID*/, NewCharFaction const* faction, void* outBaseID)
{
    for (UniverseBaseID const baseID : faction->Bases)
    {
        if (IsKnownBase(baseID))
        {
            *static_cast<UniverseBaseID*>(outBaseID) = baseID;
            return false;
        }
    }
    return true;
}

// For a `base` that the game does not have, such as one of a removed mod. Docks the character at
// last_base or, because the game writes the same name for both keys, at the home base of new
// characters. Without either the character stays in space (GA-250).
void ReplaceUnknownBase(PlayerData::SavedCharacter& record, char const* unknownBase, char const* path)
{
    bool const useLastBase = IsKnownBase(record.LastBaseID);
    UniverseBaseID baseID = record.LastBaseID;
    if (!useLastBase)
    {
        baseID = NO_BASE_ID;
        NewChar::g_TheDB->ForEachFaction(FindKnownHomeBase, &baseID);
        if (baseID == NO_BASE_ID)
            return;
    }
    Universe::IBase const* const base = Universe::GetBase(baseID);
    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: %s: [Player] base = %s is no base of the game; the character is "
          "docked at %s, %s\n",
          __FILE__, __LINE__, path, unknownBase, base->Nickname.Value,
          useLastBase ? "its last_base" : "the home base of new characters");
    record.BaseID = baseID;
    record.SystemID = base->SystemID;
    // A room of the unknown base.
    record.LocationID = NO_ROOM_ID;
}

// For `group` and `initial_rep`: the relations of a new member of the group.
void LoadInitialReputationKey(INIReader& reader, PlayerData::SavedCharacter& record)
{
    CRepGroupRelationsCB callback;
    callback.SetRecord(&record);
    callback.SetGroupID(::Reputation::GetID(MakeGroupName(reader.GetValueString())));
    record.Relations.clear();
    ::Reputation::Enumerate(&callback);
}

// For `house`: the feeling of one group.
void LoadHouseKey(INIReader& reader, PlayerData::SavedCharacter& record)
{
    ::Reputation::Relation entry;
    entry.Feeling = (float)reader.GetValueFloat(0);
    entry.GroupID = ::Reputation::GetID(MakeGroupName(reader.GetValueString(1)));
    record.Relations.push_back(entry);
}

// One key of a costume without its prefix. Case matters here. Other keys are ignored.
void LoadCostumeKey(INIReader& reader, CostumeTarget const& holder, char const* suffix,
                    char const* file)
{
    if (strcmp(suffix, "body") == 0)
    {
        holder.Target->PartIDs[COSTUME_BODY] =
            holder.FindPartID(BODYPART_BODY, reader.GetValueString(), file);
    }
    else if (strcmp(suffix, "head") == 0)
    {
        holder.Target->PartIDs[COSTUME_HEAD] =
            holder.FindPartID(BODYPART_HEAD, reader.GetValueString(), file);
    }
    else if (strcmp(suffix, "lefthand") == 0)
    {
        holder.Target->PartIDs[COSTUME_LEFT_HAND] =
            holder.FindPartID(BODYPART_LEFT_HAND, reader.GetValueString(), file);
    }
    else if (strcmp(suffix, "righthand") == 0)
    {
        holder.Target->PartIDs[COSTUME_RIGHT_HAND] =
            holder.FindPartID(BODYPART_RIGHT_HAND, reader.GetValueString(), file);
    }
    else if (strcmp(suffix, "hair") == 0)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: hair is no longer a valid bodypart in character (%s)\n",
              __FILE__, __LINE__, file);
    }
    else if (strcmp(suffix, "accessory") == 0)
    {
        unsigned int const id =
            holder.FindAccessoryID(reader.GetValueString(), file);
        if (holder.Target->AccessoryCount >= COSTUME_ACCESSORY_CAPACITY)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Player] has more than %u %s lines in one costume; "
                  "accessory %s is left out\n",
                  __FILE__, __LINE__, file, COSTUME_ACCESSORY_CAPACITY,
                  reader.GetNamePtr(), reader.GetValueString());
            return;
        }
        holder.Target->AddAccessory(id); // also an id of 0
    }
    else if (strcmp(suffix, "costume") == 0)
    {
        holder.Descriptions->GetCostume(reader.GetValueString(), *holder.Target);
    }
}

// For `equip`, `cargo` and the same keys with `base_`.
void LoadEquipKey(INIReader& reader, PlayerData::SavedCharacter& record,
                  EquipDescList& list, bool cargo)
{
    EquipDesc item;
    if (cargo)
        Loadout::ReadCargoLine(reader, item);
    else
        Loadout::ReadEquipLine(reader, item);
    if (Archetype::GetEquipment(item.ArchID) == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: [Player] %s = %s names no equipment; the item is left out\n",
                __FILE__, __LINE__, reader.GetNamePtr(), reader.GetValueString(0));
        return;
    }
    item.SetID(record.EquipIDGenerator.CreateEquipID());
    list.Add(item);
}

// For `collision_group` and `base_collision_group`.
void LoadCollisionGroupKey(INIReader& reader, PlayerData::SavedCharacter const& record,
                           std::list<CollisionGroupDesc>& groups)
{
    CacheString name;
    name.Value = StringAlloc(reader.GetValueString(0), false);
    if (record.ShipArchetype == NO_ARCHETYPE_ID)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: collision_group %s specified BEFORE ship. Skipping.",
              __FILE__, __LINE__, name.Value);
        return;
    }
    // Not null: a character with an unknown ship is refused before.
    Archetype::CShipArchetype const* ship = Archetype::GetShip(record.ShipArchetype);
    Archetype::CollisionGroup const* group = ship->GetGroupByName(name);
    if (group == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: collision_group(%s) not found on ship(%s). Skipping.",
              __FILE__, __LINE__, name.Value, ship->Nickname.GetLogString());
        return;
    }
    // An unknown group is ignored.
    for (CollisionGroupDesc& entry : groups)
    {
        if (entry.ID == group->ID)
        {
            entry.Health = (float)reader.GetValueFloat(1);
            return;
        }
    }
}

// The start values of each [Player] section. LastBaseID and the values without a line here keep what
// an earlier section has set.
void ResetForPlayerSection(PlayerData::SavedCharacter& record)
{
    record.Position = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(record.Orientation);
    record.SystemID = NO_SYSTEM_ID;
    record.BaseID = NO_BASE_ID;
    record.LocationID = NO_ROOM_ID;
    record.Description = L"";
    record.DescripStrID = 0;
    record.Money = DEFAULT_MONEY;
    record.InterfaceValue = DEFAULT_INTERFACE;
    record.WeaponGroups.clear();
    record.Visits.clear();
}

// Reads the keys of [Player]. false for a character that cannot be loaded.
bool LoadPlayerSection(INIReader& reader, PlayerData::SavedCharacter& record, char const* path)
{
    ResetForPlayerSection(record);

    CostumeDescriptions const* const descriptions = GetCostumeDescriptions();
    CostumeTarget const comCostume = { &record.ComCostume, descriptions };
    CostumeTarget const baseCostume = { &record.BaseCostume, descriptions };

    std::string unknownBase;
    int commentDepth = 0;
    while (reader.ReadValue())
    {
        if (reader.IsValue("/*"))
            ++commentDepth;
        else if (reader.IsValue("*/"))
            --commentDepth;
        if (commentDepth > 0)
            continue;

        if (reader.IsValue("name"))
        {
            record.Name = LoadHexTextKey(reader);
        }
        else if (reader.IsValue("description"))
        {
            record.Description = LoadHexTextKey(reader);
        }
        else if (reader.IsValue("descrip_strid"))
        {
            record.DescripStrID = (unsigned int)reader.GetValueInt(0);
        }
        else if (reader.IsValue("tstamp"))
        {
            LoadTimestampKey(reader, record);
        }
        else if (reader.IsValue("ship_archetype"))
        {
            if (!LoadShipKey(reader, record, path))
                return false;
        }
        else if (reader.IsValue("system"))
        {
            record.SystemID = LoadSystemKey(reader, path);
        }
        else if (reader.IsValue("base"))
        {
            record.BaseID = LoadBaseKey(reader, "base", path);
            unknownBase = record.BaseID == NO_BASE_ID ? reader.GetValueString() : "";
        }
        else if (reader.IsValue("last_base"))
        {
            record.LastBaseID = LoadBaseKey(reader, "last_base", path);
        }
        else if (reader.IsValue("location"))
        {
            record.LocationID = (BaseRoomID)reader.GetValueInt(0);
        }
        else if (reader.IsValue("rank"))
        {
            record.Rank = (unsigned int)reader.GetValueInt(0);
        }
        else if (reader.IsValue("group") || reader.IsValue("initial_rep"))
        {
            LoadInitialReputationKey(reader, record);
        }
        else if (reader.IsValue("rep_group"))
        {
            FixedString<16> const groupName =
                MakeGroupName(reader.IsValueEmpty(0) ? "" : reader.GetValueString(0));
            record.RepGroup = ::Reputation::GetID(groupName);
        }
        else if (reader.IsValue("house"))
        {
            LoadHouseKey(reader, record);
        }
        else if (reader.IsValue("voice"))
        {
            record.Voice = reader.GetValueString();
        }
        else if (reader.IsValue("money"))
        {
            record.Money = LoadCountKey(reader);
        }
        else if (reader.IsValue("num_kills"))
        {
            record.NumKills = LoadCountKey(reader);
        }
        else if (reader.IsValue("num_misn_successes"))
        {
            record.NumMissionSuccesses = LoadCountKey(reader);
        }
        else if (reader.IsValue("num_misn_failures"))
        {
            record.NumMissionFailures = LoadCountKey(reader);
        }
        else if (reader.IsValue("pos"))
        {
            record.Position = reader.GetVector();
        }
        else if (reader.IsValue("rotate"))
        {
            record.Orientation = EulerMatrix(reader.GetVector());
        }
        else if (reader.IsValue("starting_ring"))
        {
            record.StartingRing = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("equip"))
        {
            LoadEquipKey(reader, record, record.Equipment, false);
        }
        else if (reader.IsValue("base_equip"))
        {
            LoadEquipKey(reader, record, record.BaseEquipment, false);
        }
        else if (reader.IsValue("cargo"))
        {
            LoadEquipKey(reader, record, record.Equipment, true);
        }
        else if (reader.IsValue("base_cargo"))
        {
            LoadEquipKey(reader, record, record.BaseEquipment, true);
        }
        else if (reader.IsValue("collision_group"))
        {
            LoadCollisionGroupKey(reader, record, record.CollisionGroups);
        }
        else if (reader.IsValue("base_collision_group"))
        {
            LoadCollisionGroupKey(reader, record, record.BaseCollisionGroups);
        }
        else if (reader.IsValue("wg"))
        {
            // The line as it is.
            record.WeaponGroups.append(reader.GetLinePtr());
            record.WeaponGroups.append("\n");
        }
        else if (reader.IsValue("hull_status"))
        {
            record.HullStatus = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("base_hull_status"))
        {
            record.BaseHullStatus = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("visit"))
        {
            unsigned int const id = (unsigned int)reader.GetValueInt(0);
            record.Visits[id] = (unsigned char)reader.GetValueInt(1);
        }
        else if (reader.IsValue("interface"))
        {
            record.InterfaceValue = (unsigned int)reader.GetValueInt(0);
        }
        else if (reader.IsValue("log"))
        {
            unsigned int logIndex = 0;
            record.MissionLog.push_back(ReadMissionLogEntry(reader, logIndex));
        }
        else
        {
            // The costume keys. Those of ComCostume start with "com_".
            char const* const key = reader.GetNamePtr();
            char const* const file = reader.GetFileName();
            size_t const prefixLength = strlen("com_");
            if (strncmp(key, "com_", prefixLength) == 0)
                LoadCostumeKey(reader, comCostume, key + prefixLength, file);
            else
                LoadCostumeKey(reader, baseCostume, key, file);
        }
    }
    if (!unknownBase.empty())
        ReplaceUnknownBase(record, unknownBase.c_str(), path);
    return true;
}

} // namespace

// Reads the [Player] sections into record; the keys of a later one win. false without a [Player]
// section or for a character that cannot be loaded.
// Retail: 0x06d47120
bool PlayerData::LoadSaveRecord(char const* path, PlayerData::SavedCharacter& record)
{
    SaveFileBuffer buffer;
    if (!buffer.Load(path))
        return false;

    INIReader reader;
    reader.OpenMemory(buffer.Contents.c_str(), (unsigned int)buffer.Contents.size());

    bool sawPlayer = false;
    while (reader.ReadHeader())
    {
        RefreshLoadingProgress();
        if (!reader.IsHeader("Player"))
            continue;
        sawPlayer = true;
        if (!LoadPlayerSection(reader, record, path))
            return false;
    }

    // "Deck2" is the same room as "Deck".
    if (MakeLocationID(record.BaseID, "Deck2") == record.LocationID)
        record.LocationID = MakeLocationID(record.BaseID, "Deck");

    return sawPlayer;
}

// Retail: 0x06d48d50
bool PlayerData::LoadSavedCharacter(char const* dir, char const* fileName)
{
    CharacterID key;
    SafeStrcpy(key.Buffer, sizeof(key.Buffer), fileName);
    PlayerData::SavedCharacter& record = SavedCharacters[key];

    char path[MAX_PATH];
    _makepath(path, nullptr, dir, fileName, nullptr);

    if (LoadSaveRecord(path, record))
    {
        SafeStrcpy(record.FileName, sizeof(record.FileName), fileName);
        return true;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load saved game %s",
          __FILE__, __LINE__, path);
    SavedCharacters.erase(key);
    return false;
}

// Retail: 0x06d4b5a0
void PlayerData::ReloadSavedCharacter(char const* fileName)
{
    // In multiplayer fileName has its extension.
    char keyName[MAX_PATH];
    _makepath(keyName, nullptr, nullptr, fileName, IsMPServer() ? nullptr : "fl");

    char accountDir[MAX_PATH];
    Server_BuildAccountDir(accountDir, AccountName);

    LoadSavedCharacter(accountDir, keyName);
}

// Retail: 0x06d4c800
bool PlayerData::SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID)
{
    std::string fileName;
    if (name[0] != '\0')
    {
        // The extension is cut off.
        char copy[0x200];
        strncpy(copy, name, sizeof(copy) - 1);
        copy[sizeof(copy) - 1] = '\0';
        char* dot = strchr(copy, '.');
        if (dot != nullptr)
            *dot = '\0';
        fileName.assign(copy, strlen(copy));
    }
    else
    {
        char accountDir[MAX_PATH];
        Server_BuildAccountDir(accountDir, AccountName);

        // Tries up to 200 names; without a free one the name is empty.
        int seed = rand();
        for (int attempt = 1; ; ++attempt)
        {
            char candidate[0x20];
            sprintf(candidate, "Save%04x", (int)(short)seed);
            char probe[MAX_PATH];
            _makepath(probe, nullptr, accountDir, candidate, "fl");
            if (GetFileAttributesA(probe) == INVALID_FILE_ATTRIBUTES &&
                GetLastError() == ERROR_FILE_NOT_FOUND)
            {
                fileName.assign(candidate, strlen(candidate));
                break;
            }
            ++seed;
            if (attempt >= MAX_SAVE_NAME_ATTEMPTS)
                break;
        }
    }

    if (SerializeToFile(fileName.c_str(), description, descripStrID))
    {
        ReloadSavedCharacter(fileName.c_str());
        return true;
    }
    ++SaveFailureCount;
    return false;
}

// Retail: 0x06d4c600
bool PlayerData::MissionSave(unsigned int descripStrID)
{
    if (!SaveGame("", nullptr, descripStrID))
        return false;

    char accountDir[MAX_PATH];
    Server_BuildAccountDir(accountDir, AccountName);

    char destination[MAX_PATH];
    _makepath(destination, nullptr, accountDir, "AutoSave", "fl");

    return CopyFileA(s_LastSavePath, destination, FALSE) != 0;
}

// Multiplayer writes the file of the selected character. Single player asks the base and the skip
// flag.
// Retail: 0x06d4c430
bool PlayerData::AutoSave()
{
    if (IsMPServer())
    {
        if (!SelectedCharacter.IsValid() || SystemID == NO_SYSTEM_ID)
            return false;

        // The record exists as long as the character is selected.
        std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
            SavedCharacters.find(SelectedCharacter);

        char time[0x10];
        char date[0x10];
        wchar_t description[AUTOSAVE_DESCRIPTION_CHARS];
        _tzset();
        _strtime(time);
        _strdate(date);
        swprintf(description, AUTOSAVE_DESCRIPTION_CHARS, L"%S %S", date, time);
        return SerializeToFile(it->second.FileName, description, 0);
    }

    bool allowed = true;
    if (IsSetID(CurrentBase))
    {
        Universe::IBase const* base = Universe::GetBase(CurrentBase);
        if (base->AutosaveForbidden)
            allowed = false;
    }
    if (!AutosaveSkipPending && allowed)
    {
        return SaveGame("AutoSave", nullptr, IDS_AUTO_SAVE);
    }
    AutosaveSkipPending = false;
    return false;
}

// Retail: 0x06d4c5f0
void PlayerData::SkipNextAutosave()
{
    AutosaveSkipPending = true;
}

namespace GlobalReputation = ::Reputation;

// Helpers local to this file.
namespace
{
    // Writes the parts and accessories of a costume. Unknown ones and those with id 0 are left
    // out. prefix is "" or "com_".
    // Retail: 0x06d46930
    void Server_WriteCostume(ISave& save, char const* prefix, Costume const& cost)
    {
        CostumeDescriptions const* descriptions = GetCostumeDescriptions();
        if (descriptions == nullptr)
            return;

        struct CostumePart
        {
            int TypeID;
            int PartSlot;
            char const* Format;
        };
        static const CostumePart parts[BODYPART_TYPE_COUNT] = {
            { BODYPART_BODY, COSTUME_BODY, "%sbody" },
            { BODYPART_HEAD, COSTUME_HEAD, "%shead" },
            { BODYPART_LEFT_HAND, COSTUME_LEFT_HAND, "%slefthand" },
            { BODYPART_RIGHT_HAND, COSTUME_RIGHT_HAND, "%srighthand" },
        };

        for (int i = 0; i < BODYPART_TYPE_COUNT; ++i)
        {
            unsigned int const partID = cost.PartIDs[parts[i].PartSlot];
            if (partID == 0)
                continue;
            char const* partName = descriptions->GetPartName(parts[i].TypeID, partID);
            if (partName == nullptr)
                continue;
            char key[128];
            sprintf_s(key, parts[i].Format, prefix);
            save.WriteString(key, partName);
        }

        for (unsigned int index = 0;
             index < cost.AccessoryCount && index < COSTUME_ACCESSORY_CAPACITY; ++index)
        {
            Accessory const* accessory = descriptions->FindAccessory(cost.AccessoryIDs[index]);
            if (accessory == nullptr)
                continue;
            char key[128];
            sprintf_s(key, "%saccessory", prefix);
            save.WriteString(key, accessory->GetName());
        }
    }

    // Writes "id, count" and ", value, tag, flags" for each value. A nested text (TAG_FMT_STR)
    // follows its value after a "," without a space, as in the files of Freelancer 1.1. out must
    // have room for the text: the size is not tested here but in IServerImpl::SetMissionLog
    // (LOG_LINE_SIZE).
    // Retail: 0x06d4cc20
    void Server_FormatMissionLogEntry(char* out, FmtStr const& entry)
    {
        int count = 0;
        for (FmtStr::Val const* node = entry.GetHead(); node != nullptr; node = node->Next)
            ++count;

        sprintf(out, "%u, %u", entry.GetMadLibID(), count);

        FmtStr::Val const* node = entry.GetHead();
        for (int remaining = count; remaining > 0; --remaining)
        {
            sprintf(out + strlen(out), ", %u, %u, %u",
                    node->Value,   // the 32 bits as they are, also for a pointer
                    (unsigned int)node->TypeTag,
                    (unsigned int)node->Flags);

            if (node->TypeTag == FmtStr::TAG_FMT_STR)
            {
                char* const tail = out + strlen(out);
                *tail = ',';
                Server_FormatMissionLogEntry(tail + 1, *node->Subtree);
            }
            node = node->Next;
        }
    }

    // lastBase uses the keys base_equip and base_cargo and leaves out mission items.
    void WriteLoadout(FILE* out, EquipDescList const& items, bool lastBase)
    {
        for (EquipDesc const& item : items)
        {
            if ((lastBase || !SinglePlayer()) && item.Mission)
                continue;

            Archetype::CEquipmentArchetype const* const equip = Archetype::GetEquipment(item.ArchID);
            if (equip == nullptr)
                continue;
            unsigned int const nicknameID = equip->Nickname.ID;

            char line[512];
            if (!item.Equipped)
            {
                // No health for undamaged cargo.
                if (item.Health == 1.0f)
                    sprintf(line, "%u, %d, , , %d", nicknameID, item.Count, item.Mission ? 1 : 0);
                else
                    sprintf(line, "%u, %d, , %g, %d", nicknameID, item.Count,
                            (double)item.Health, item.Mission ? 1 : 0);
                fprintf(out, "%s = %s\n", lastBase ? "base_cargo" : "cargo", line);
            }
            else
            {
                if (item.IsInternal())
                    sprintf(line, "%u, , %g", nicknameID, (double)item.Health);
                else
                    sprintf(line, "%u, %s, %g", nicknameID, item.Hardpoint.Value, (double)item.Health);
                fprintf(out, "%s = %s\n", lastBase ? "base_equip" : "equip", line);
            }
        }
        fprintf(out, "\n");
    }

    // The live ship has only its damaged groups.
    void WriteCollisionGroups(FILE* out, Archetype::CShipArchetype const* ship,
                              std::list<CollisionGroupDesc> const& groups, bool lastBase)
    {
        for (CollisionGroupDesc const& damage : groups)
        {
            // Also leaves out NaN, which a client can send.
            if (!lastBase && !(damage.Health < 1.0f))
                continue;
            Archetype::CollisionGroup const* group = ship->GetGroupByID(damage.ID);
            if (group == nullptr)
                continue;
            char line[256];
            if (lastBase)
                sprintf(line, "%s, %g", group->ObjName.Value, (double)damage.Health);
            else
                sprintf_s(line, "%s, %g", group->ObjName.Value, (double)damage.Health);
            fprintf(out, "%s = %s\n", lastBase ? "base_collision_group" : "collision_group", line);
        }
    }

    // Angles in degrees. The rounding differs between the axes, so that the text is the same as
    // in Freelancer 1.1.
    void WriteShipRotation(FILE* out, Matrix const& m)
    {
        double const degPerRad = 57.2957763671875f;
        double const singularityThreshold = 1.9073486328125e-06; // 2^-19
        double const hypotExact = sqrt((double)m.e[0][0] * m.e[0][0] +
                                       (double)m.e[1][0] * m.e[1][0]);
        float const hypot = (float)hypotExact;
        double angleX;
        double angleY;
        float angleZ;
        if (hypotExact > singularityThreshold)
        {
            angleX = atan2((double)m.e[2][1], (double)m.e[2][2]);
            angleY = atan2(-(double)m.e[2][0], (double)hypot);
            angleZ = (float)atan2((double)m.e[1][0],
                                              (double)m.e[0][0]);
        }
        else
        {
            angleX = atan2(-(double)m.e[1][2], (double)m.e[1][1]);
            angleY = atan2(-(double)m.e[2][0], (double)hypot);
            angleZ = 0.0f;
        }
        float const degreesX = (float)(angleX * degPerRad);
        double const degreesY = angleY * degPerRad;
        double const degreesZ = (double)angleZ * degPerRad;

        char rotBuf[128];
        sprintf(rotBuf, "%g,%g,%g", (double)degreesX, degreesY, degreesZ);
        fprintf(out, "%s = %s\n", "rotate", rotBuf);
        fprintf(out, "\n");
    }

    // The local time as FILETIME, the high half first.
    void WriteTimestamp(FILE* out)
    {
        SYSTEMTIME sysTime;
        FILETIME fileTime;
        GetLocalTime(&sysTime);
        SystemTimeToFileTime(&sysTime, &fileTime);
        char tstampBuf[64];
        sprintf_s(tstampBuf, "%u,%u", fileTime.dwHighDateTime, fileTime.dwLowDateTime);
        fprintf(out, "%s = %s\n", "tstamp", tstampBuf);
    }
} // namespace

// On a base: also stores the ship and equipment with which a multiplayer character starts again.
// In space: the position from the last report of the client.
void PlayerData::WriteSaveLocation(FILE* out, WrittenState& written)
{
    if (ShipObjectID == NO_OBJECT_ID && !IsSetID(CurrentBase))
        CurrentBase = LastBaseID;

    Universe::IBase const* base = Universe::GetBase(CurrentBase);
    if (base != nullptr)
    {
        fprintf(out, "%s = %s\n", "base", base->Nickname.Value);
        fprintf(out, "\n");

        if (!SinglePlayer())
        {
            SavedCharacter& baseRecord = SavedCharacters[SelectedCharacter];
            baseRecord.BaseHullStatus = RelativeHealth;
            baseRecord.BaseCollisionGroups = CollisionGroups;
            baseRecord.BaseEquipment = Equipment;
        }
        return;
    }

    CSrvGameObject* const liveObj = Server_LookupLiveObject(ShipObjectID);
    if (liveObj == nullptr)
        return;

    if (SinglePlayer())
    {
        written.Position = liveObj->GetPosition();
    }
    else
    {
        // The id can belong to another object by now. Without a remote controller the position
        // stays 0.
        CObject const* const ship = ObjectCast<CObject>(liveObj->Cobject(), CObject::CLASS_SHIP);
        IVP_Controller* const controller = ship != nullptr
            ? static_cast<IVP_Controller*>(ship->GolemController) : nullptr;
        CRemotePhysicsController* const remote = dynamic_cast<CRemotePhysicsController*>(controller);
        if (remote != nullptr)
        {
            if (remote->GetSampleCount() != 0)
                written.Position = remote->GetLatestUpdate();
            else
                written.Position = liveObj->GetPosition();
        }
    }

    char posBuf[128];
    sprintf(posBuf, "%g,%g,%g", (double)written.Position.x, (double)written.Position.y,
            (double)written.Position.z);
    fprintf(out, "%s = %s\n", "pos", posBuf);
    written.Orientation = liveObj->GetTransform().rotation;
    WriteShipRotation(out, written.Orientation);
}

void PlayerData::WriteSaveShip(FILE* out) const
{
    Archetype::CShipArchetype const* const ship = ShipArchetype != NO_ARCHETYPE_ID ? Archetype::GetShip(ShipArchetype) : nullptr;
    if (ship != nullptr)
    {
        char archBuf[32];
        sprintf_s(archBuf, "%u", (unsigned int)ship->GetID());
        fprintf(out, "%s = %s\n", "ship_archetype", archBuf);
        if (RelativeHealth < 1.0f)
            fprintf(out, "%s = %g\n", "hull_status", (double)RelativeHealth);
        WriteCollisionGroups(out, ship, CollisionGroups, false);
    }
    fprintf(out, "\n");
    WriteLoadout(out, Equipment, false);
}

void PlayerData::WriteRespawnShip(FILE* out)
{
    Universe::IBase const* const lastBase = Universe::GetBase(LastBaseID);
    if (lastBase == nullptr)
        return;

    SavedCharacter const& baseRecord = SavedCharacters[SelectedCharacter];
    fprintf(out, "%s = %s\n", "last_base", lastBase->Nickname.Value);
    fprintf(out, "\n");
    fprintf(out, "%s = %g\n", "base_hull_status",
            (double)baseRecord.BaseHullStatus);
    Archetype::CShipArchetype const* baseShip = Archetype::GetShip(ShipArchetype);
    WriteCollisionGroups(out, baseShip, baseRecord.BaseCollisionGroups, true);
    fprintf(out, "\n");
    WriteLoadout(out, baseRecord.BaseEquipment, true);
}

// Keeps SavedCharacters equal to the file.
void PlayerData::UpdateSavedCharacter(WrittenState const& written)
{
    SavedCharacter& record = SavedCharacters[SelectedCharacter];
    record.HullStatus = RelativeHealth;
    record.Equipment = Equipment;
    record.EquipIDGenerator = EquipIDGenerator;
    record.CollisionGroups = CollisionGroups;
    record.Money = Cash;
    record.NumKills = NumKills;
    record.NumMissionSuccesses = NumMissionSuccesses;
    record.NumMissionFailures = NumMissionFailures;
    record.Rank = written.Rank;
    record.Visits = VisitMap;
    record.WeaponGroups = WeaponGroupName;
    record.BaseID = CurrentBase;
    record.LastBaseID = LastBaseID;
    record.Position = written.Position;
    record.Orientation = written.Orientation;
    record.ShipArchetype = ShipArchetype;
    record.LocationID = CurrentLocation;
    record.SystemID = SystemID;
    record.MissionLog = MissionLog;
    record.StartingRing = StartingRing.ID;

    record.ComCostume.CopyFrom(&ComCostume);
    record.Voice = Voice;
    record.BaseCostume.CopyFrom(&BaseCostume);
    record.InterfaceValue = InterfaceState;
    record.Relations = written.Relations;
}

// Writes name, rank, house and rep_group.
void PlayerData::WriteSaveReputation(FILE* out, WrittenState& written) const
{
    written.Relations.resize(VIBE_RELATION_CAPACITY);
    ReputationGroupID affiliation = NO_AFFILIATION;
    unsigned char relationCount = 0;
    FmtStr unusedNameA;
    FmtStr unusedNameB;
    wchar_t const* displayName = nullptr;
    GlobalReputation::Vibe::Get(RepVibe, affiliation, written.Rank, relationCount,
                                written.Relations.data(), unusedNameA, unusedNameB, displayName);
    written.Relations.resize(relationCount);
    if (SinglePlayer())
        written.Rank = RankLevel;

    // Without a reputation the name is empty.
    char hexBuf[2048];
    WideToHex((displayName != nullptr) ? displayName : L"", hexBuf);
    fprintf(out, "%s = %s\n", "name", hexBuf);

    fprintf(out, "%s = %u\n", "rank", written.Rank);

    for (GlobalReputation::Relation const& relation : written.Relations)
    {
        FixedString<16> groupNick;
        groupNick.Clear();
        GlobalReputation::GetNickname(groupNick, relation.GroupID);
        char houseBuf[256];
        sprintf_s(houseBuf, "%g, %s", (double)relation.Feeling, groupNick.Data);
        fprintf(out, "%s = %s\n", "house", houseBuf);
    }

    if (affiliation != NO_AFFILIATION)
    {
        FixedString<16> affilNick;
        affilNick.Clear();
        GlobalReputation::GetNickname(affilNick, affiliation);
        fprintf(out, "%s = %s\n", "rep_group", affilNick.Data);
    }
}

// Writes [Player] in the order of the files of Freelancer 1.1.
PlayerData::WrittenState PlayerData::WritePlayerSection(CSaveGameWriter& writer,
                                                        wchar_t const* description,
                                                        unsigned int descripStrID)
{
    WrittenState written;
    FILE* const out = writer.File;

    fprintf(out, "\n[%s]\n", "Player");

    if (description != nullptr)
    {
        char hexBuf[2048];
        WideToHex(description, hexBuf);
        fprintf(out, "%s = %s\n", "description", hexBuf);
    }

    if (descripStrID != 0)
        fprintf(out, "%s = %u\n", "descrip_strid", descripStrID);

    fprintf(out, "\n");

    WriteTimestamp(out);
    WriteSaveReputation(out, written);

    fprintf(out, "%s = %d\n", "money", Cash);
    fprintf(out, "%s = %d\n", "num_kills", NumKills);
    fprintf(out, "%s = %d\n", "num_misn_successes", NumMissionSuccesses);
    fprintf(out, "%s = %d\n", "num_misn_failures", NumMissionFailures);

    fprintf(out, "\n");

    fprintf(out, "%s = %s\n", "voice", Voice);

    Server_WriteCostume(writer, "com_", ComCostume);
    Server_WriteCostume(writer, "", BaseCostume);

    fprintf(out, "\n");

    // A base of universe.ini can name a system that does not exist.
    Universe::ISystem const* sys = Universe::GetSystem(SystemID);
    if (sys != nullptr)
    {
        fprintf(out, "%s = %s\n", "system", sys->Nickname.Value);
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
            "%s(%d) : *** ERROR: system %u of a character does not exist; the save gets no system line\n",
            __FILE__, __LINE__, (unsigned int)SystemID);
    }

    WriteSaveLocation(out, written);
    if (CurrentLocation != NO_ROOM_ID)
        fprintf(out, "%s = %u\n", "location", (unsigned int)CurrentLocation);

    WriteSaveShip(out);
    if (!SinglePlayer())
        WriteRespawnShip(out);

    // Complete lines.
    fprintf(out, "%s", WeaponGroupName.c_str());

    fprintf(out, "\n");

    for (auto const& [solarID, visitFlags] : VisitMap)
    {
        char visitBuf[64];
        sprintf_s(visitBuf, "%u, %u", solarID, (unsigned int)visitFlags);
        fprintf(out, "%s = %s\n", "visit", visitBuf);
    }

    fprintf(out, "\n");

    for (FmtStr const& entry : MissionLog)
    {
        char logText[LOG_LINE_SIZE];
        Server_FormatMissionLogEntry(logText, entry);
        fprintf(out, "%s = %s\n", "log", logText);
    }

    fprintf(out, "\n");

    fprintf(out, "%s = %u\n", "interface", InterfaceState);

    fprintf(out, "\n");
    return written;
}

// Multiplayer writes temp.fl first and then replaces the file.
// Retail: 0x06d4ccd0
bool PlayerData::SerializeToFile(char const* fileName, wchar_t const* description,
                                   unsigned int descripStrID)
{
    if (CheckForCheats())
        return false;

    if (!SinglePlayer() && RelativeHealth <= 0.0f)
        ReloadShipData();

    // The visits must be complete before they are written.
    FlushPendingVisits();
    char accountDir[MAX_PATH];
    Server_BuildAccountDir(accountDir, AccountName);
    char savePath[MAX_PATH];
    _makepath(savePath, nullptr, accountDir, fileName, IsMPServer() ? nullptr : "fl");

    char tempPath[MAX_PATH];
    sprintf_s(tempPath, "%s\\temp.fl", Server_GetAccountsRoot());

    char const* const writePath = SinglePlayer() ? savePath : tempPath;

    // Close reads the file again in text mode, so an encoded file has LF and a plain one CRLF.
    CSaveGameWriter writer;
    if (!writer.Open(writePath))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open %s for writing",
              __FILE__, __LINE__, writePath);
        return false;
    }

    SafeStrcpy(s_LastSavePath, MAX_PATH, writePath);

    WrittenState const written = WritePlayerSection(writer, description, descripStrID);

    // Before the state of single player, because this order is that of the file.
    pub::Controller::PlayerSaveMessage saveEvent;
    saveEvent.PlayerID = ClientID;
    saveEvent.File = writer.File;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SAVE, &saveEvent);
    if (SinglePlayer())
        Server_SaveSinglePlayerState(&writer);
    ServerPluginsCharacterSave(ClientID, writer.File);

    if (!writer.Close())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Error writing %s\n",
              __FILE__, __LINE__, writePath);
        _unlink(writePath);
        return false;
    }

    // Replaces the file in one step, so that a failure does not lose the character.
    if (!SinglePlayer() && !MoveFileExA(tempPath, savePath, MOVEFILE_REPLACE_EXISTING))
    {
        g_Fdump(FDUMP_WARNING, "*** WARNING: Failed to replace %s (Windows error %lu)\n",
                savePath, GetLastError());
        _unlink(tempPath);
        return false;
    }

    if (!SinglePlayer())
        UpdateSavedCharacter(written);

    return true;
}

// Copies the record into the slot and creates the reputation again. The base gives the system.
void PlayerData::ApplySavedCharacter(PlayerData::SavedCharacter const& record,
                                       GameClientID sessionID)
{
    CurrentBase = record.BaseID;
    if (IsSetID(record.BaseID))
    {
        LastBaseID = record.BaseID;
        SystemID = Universe::GetBase(record.BaseID)->SystemID;
    }
    else
    {
        LastBaseID = record.LastBaseID;
        SystemID = record.SystemID;
    }

    // The number of ids is limited, so the id of the last character is given back.
    if (RepVibe != NO_VIBE_ID)
        pub::Reputation::Free(RepVibe);
    RepVibe = (int)Server_VibeID_Alloc();
    ::Reputation::Vibe::Alloc(RepVibe);
    ::Reputation::Vibe::SetClientID(RepVibe, sessionID);
    FmtStr const emptyName;
    ::Reputation::Vibe::Set(RepVibe, record.RepGroup, record.Rank,
                            (unsigned char)record.Relations.size(),
                            record.Relations.empty() ? nullptr : &record.Relations[0],
                            emptyName, emptyName, record.Name.c_str());

    ComCostume.CopyFrom(&record.ComCostume);

    CopyBoundedString(Voice, sizeof(Voice), record.Voice.Data);

    BaseCostume.CopyFrom(&record.BaseCostume);

    InitialPos = record.Position;
    InitialOrnt = record.Orientation;

    ShipArchetype = record.ShipArchetype;
    RelativeHealth = record.HullStatus;
    Equipment = record.Equipment;
    CollisionGroups = record.CollisionGroups;

    Cash = record.Money;
    EquipIDGenerator = record.EquipIDGenerator;
    NumKills = record.NumKills;
    NumMissionSuccesses = record.NumMissionSuccesses;
    NumMissionFailures = record.NumMissionFailures;
    SaveFailureCount = 0;
    CurrentLocation = NO_ROOM_ID;
    CharID = 0;
    ShipObjectID = NO_OBJECT_ID;
    CreatedShipID = NO_OBJECT_ID;
    LongEquipmentListPending = !SinglePlayer() && Equipment.Count() > CHARACTER_INFO_MAX_ITEMS;
    ExitedBaseID = NO_BASE_ID;
    AutosaveSkipPending = false;
    StartingRing.ID = record.StartingRing;
    RankLevel = record.Rank;

    WeaponGroupName = record.WeaponGroups;
    VisitMap = record.Visits;
    MissionLog = record.MissionLog;
    InterfaceState = record.InterfaceValue;
}

// Sends a VisitedStateHeader and one VisitedStateEntry for each visit. rpclocal frees the block.
// Retail: 0x06d4b520
void PlayerData::SendVisitedState(GameClientID sessionID)
{
    unsigned int const count = (unsigned int)VisitMap.size();
    unsigned int const size = count * sizeof(VisitedStateEntry) + sizeof(VisitedStateHeader);
    void* const block = ::operator new(size);
    VisitedStateHeader* const header = static_cast<VisitedStateHeader*>(block);
    header->Count = (int)count;
    VisitedStateEntry* entry = reinterpret_cast<VisitedStateEntry*>(header + 1);
    for (std::map<unsigned int, unsigned char>::const_iterator it = VisitMap.begin();
         it != VisitMap.end(); ++it, ++entry)
    {
        entry->ID = it->first;
        entry->VisitFlags = it->second;
    }
    g_ClientInterface->SendCommonSetVisitedState(sessionID, static_cast<unsigned char*>(block), size);
}

// The size of an entry in a mission log message.
// Retail: 0x06d50850
int FmtStr::MissionLogEntrySize() const
{
    int size = sizeof(FmtStrFlat);
    for (FmtStr::Val const* node = m_Head; node != nullptr; node = node->Next)
    {
        int const tag = node->TypeTag;
        if (tag == FmtStr::TAG_FMT_STR)
            size += node->Subtree->MissionLogEntrySize() + FMT_VAL_HEADER_BYTES;
        else
            size += (tag == FmtStr::TAG_NAV_MARKER)
                ? sizeof(FmtValFlat) : FMT_VAL_SIMPLE_BYTES;
    }
    return size;
}

// data must have been tested before.
// Retail: 0x06d505a0
void PlayerData::ApplyMissionLogUpdate(unsigned char* data, int dataLen)
{
    MissionLogDataHeader const* const header = reinterpret_cast<MissionLogDataHeader const*>(data);
    if (header->Type == MISSION_LOG_DATA_EMPTY)
    {
        MissionLog.clear();
    }
    else if (header->Type == MISSION_LOG_DATA_ONE_FMTSTR)
    {
        dataLen -= (int)sizeof(MissionLogDataHeader);
        int count = header->Count;
        unsigned char* cursor = data + sizeof(MissionLogDataHeader);
        for (; count > 0; --count)
        {
            FmtStr entry;
            ExtractMissionLogData(&entry, cursor, dataLen);
            MissionLog.push_front(entry);
        }
    }
}

// Sends a MissionLogDataHeader and the entries. rpclocal frees the block.
// Retail: 0x06d50740
void PlayerData::SendMissionLog(GameClientID sessionID)
{
    int size = (int)sizeof(MissionLogDataHeader);
    for (FmtStr const& entry : MissionLog)
        size += entry.MissionLogEntrySize();

    unsigned char* const block = static_cast<unsigned char*>(::operator new((size_t)size));
    MissionLogDataHeader* const header = reinterpret_cast<MissionLogDataHeader*>(block);
    header->Type = MISSION_LOG_DATA_ONE_FMTSTR;
    header->Count = (int)MissionLog.size();
    unsigned char* cursor = block + sizeof(MissionLogDataHeader);
    int offset = (int)sizeof(MissionLogDataHeader);
    for (FmtStr const& entry : MissionLog)
        AppendMissionLogData(&entry, cursor, offset, size);
    g_ClientInterface->SendCommonSetMissionLog(sessionID, block, (unsigned int)offset);
}

bool PlayerData::LoadSelectedCharacter(PlayerData::SavedCharacter const& record,
                                         GameClientID sessionID)
{
    char accountDir[MAX_PATH];
    Server_BuildAccountDir(accountDir, AccountName);
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, record.FileName, nullptr);

    // Reads the file again for the controllers. When it cannot be read, the reader is empty.
    SaveFileBuffer buffer;
    INIReader reader;
    buffer.Load(path);
    reader.OpenMemory(buffer.Contents.c_str(),
                       (unsigned int)buffer.Contents.size());

    if (SinglePlayer())
        Server_LoadSinglePlayerState(reader);

    ApplySavedCharacter(record, sessionID);

    SendVisitedState(sessionID);

    // The packet copies the text.
    char const* const weaponGroups = WeaponGroupName.c_str();
    g_ClientInterface->SendCommonSetWeaponGroup(sessionID,
                                                 reinterpret_cast<const unsigned char*>(weaponGroups),
                                                 (unsigned int)strlen(weaponGroups));

    SendMissionLog(sessionID);

    // The packet takes over the block.
    unsigned int* const interfaceBlock = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
    *interfaceBlock = InterfaceState;
    g_ClientInterface->SendCommonSetInterfaceState(sessionID,
                                                    reinterpret_cast<unsigned char*>(interfaceBlock), sizeof(*interfaceBlock));

    pub::Controller::PlayerLoadMessage event;
    event.PlayerID = sessionID;
    event.Reader = &reader;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOAD, &event);

    return true;
}

// Helpers local to this file.
namespace
{
    // What the player has chosen for a new character.
    struct NewCharacterChoices
    {
        CreateCharacterInfo const& Info;
        NewCharFaction const* Faction;
        NewCharPackage const* Package;
        NewCharExtra const* HomeBase;
        NewCharPilot const* Pilot;
    };

    // The ship, equipment and cargo of the package.
    void WriteNewCharacterPackage(FILE* out, NewCharPackage const& package)
    {
        fprintf(out, "%s = %s\n", "ship_archetype", package.Ship.c_str());
        Loadout::Map const* const loadout = Loadout::Get(Loadout::GetID(package.Loadout.c_str()));
        if (loadout == nullptr)
        {
            g_Fdump(FDUMP_WARNING,
                    "%s(%d) : *** WARNING: new character package loadout (%s) not found; no equipment "
                    "written\n",
                    __FILE__, __LINE__, package.Loadout.c_str());
            return;
        }
        for (EquipDesc const& item : loadout->Items)
        {
            Archetype::CEquipmentArchetype const* const equipment = Archetype::GetEquipment(item.ArchID);
            if (equipment == nullptr)
                continue;
            if (item.Equipped)
                fprintf(out, "equip = %u, %s\n", equipment->Nickname.ID, item.Hardpoint.Value);
            else
                fprintf(out, "cargo = %u, %d\n", equipment->Nickname.ID, item.Count);
        }
    }

    // The text for a %%...%% value of the template. Other values stay as they are.
    std::string ResolveNewCharacterValue(char const* value, NewCharacterChoices const& choices)
    {
        if (_stricmp(value, "%%Name%%") == 0)
        {
            char name[0x400];
            WideToHex(choices.Info.Name, name);
            return name;
        }
        if (_stricmp(value, "%%Faction%%") == 0)
            return choices.Faction->RepGroup.c_str();
        if (_stricmp(value, "%%Money%%") == 0)
            return std::to_string((unsigned int)choices.Package->Money);
        if (_stricmp(value, "%%Base_Costume%%") == 0)
            return choices.Pilot->Body.c_str();
        if (_stricmp(value, "%%Comm_Costume%%") == 0)
            return choices.Pilot->Comm.c_str();
        if (_stricmp(value, "%%Voice%%") == 0)
            return choices.Pilot->Voice.c_str();
        if (_stricmp(value, "%%Home_Base%%") == 0)
            return choices.HomeBase->Value.c_str();
        if (_stricmp(value, "%%Home_System%%") == 0)
        {
            // The text stays when the base or system is unknown.
            Universe::IBase const* const base = Universe::GetBase(choices.Info.BaseID);
            Universe::ISystem const* const system =
                base != nullptr ? Universe::GetSystem(base->SystemID) : nullptr;
            if (system != nullptr)
                return system->Nickname.Value;
        }
        return value;
    }

    // Copies the sections of the template and fills in the choices.
    void WriteNewCharacter(INIReader& reader, NewCharacterChoices const& choices, FILE* out)
    {
        // A key without values repeats the text of the key before it.
        std::string joined;
        while (reader.ReadHeader())
        {
            fprintf(out, "\n[%s]\n", reader.GetHeaderPtr());
            while (reader.ReadValue())
            {
                char const* const key = reader.GetNamePtr();
                if (_stricmp(key, "%%Package%%") == 0)
                {
                    WriteNewCharacterPackage(out, *choices.Package);
                    continue;
                }

                int const count = (int)reader.GetNumParameters();
                if (count > 0)
                    joined.clear();
                for (int index = 0; index < count; ++index)
                {
                    if (index != 0)
                        joined += ", ";
                    joined += ResolveNewCharacterValue(reader.GetValueString((unsigned int)index), choices);
                }
                fprintf(out, "%s = %s\n", key, joined.c_str());
            }
            fprintf(out, "\n");
        }
    }
} // namespace

// Writes the file of a new character: the template NewCharacter.fl or MPNewCharacter.fl next to
// the exe with its %%...%% texts replaced by the choices of the player (NewChar::g_TheDB).
// Retail: 0x06d4b790
bool PlayerData::CreateNewCharacter(CreateCharacterInfo const& info)
{
    // A hash of the character's name, also in single player.
    char hashName[MAX_PATH];
    Server_AccountDirName(hashName, info.Name);

    char accountDir[MAX_PATH];
    Server_BuildAccountDir(accountDir, AccountName);
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, hashName, "fl");

    NewChar::IDatabase const* const database = NewChar::g_TheDB;
    NewCharacterChoices const choices = {
        info,
        database->FindFaction(info.FactionID),
        database->FindPackage(info.PackageID),
        database->FindExtra(info.BaseID),
        database->FindPilot(info.PilotID),
    };

    // Only when all four are missing no file is written. When one is missing the file is empty.
    if (choices.Faction == nullptr && choices.Package == nullptr && choices.HomeBase == nullptr &&
        choices.Pilot == nullptr)
        return false;
    bool const complete = choices.Faction != nullptr && choices.Package != nullptr &&
                          choices.HomeBase != nullptr && choices.Pilot != nullptr;

    CSaveGameWriter writer;
    if (!writer.Open(path))
        return false;

    char modulePath[MAX_PATH];
    GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
    char drive[_MAX_DRIVE];
    char dir[MAX_PATH];
    _splitpath(modulePath, drive, dir, nullptr, nullptr);
    char templatePath[MAX_PATH];
    _makepath(templatePath, drive, dir, SinglePlayer() ? "NewCharacter.fl" : "MPNewCharacter.fl", nullptr);

    SaveFileBuffer templateFile;
    bool const written = templateFile.Load(templatePath) && complete;
    if (written)
    {
        INIReader reader;
        reader.OpenMemory(templateFile.Contents.c_str(), (unsigned int)templateFile.Contents.size());
        WriteNewCharacter(reader, choices, writer.File);
        reader.Close();
    }
    if (!writer.Close() || !written)
        return false;

    ReloadSavedCharacter((std::string(hashName) + ".fl").c_str());
    if (!SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "LOG: Create character on account %S (\"%s\")\n",
                Server_LogName(AccountName).c_str(), path);
    }
    return true;
}
