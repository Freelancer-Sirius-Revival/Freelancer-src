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

// Constants and helpers local to this file.
namespace
{

unsigned int const MISSION_LOG_VALUE_FIELDS = 3;

constexpr float FULL_FEELING_REPLACEMENT = 0.95f;
constexpr int DEFAULT_MONEY = 1968;
constexpr unsigned int DEFAULT_INTERFACE = 3;
constexpr int MAX_SAVE_NAME_ATTEMPTS = 200;
constexpr int AUTOSAVE_DESCRIPTION_CHARS = 512;

// Returns the characters copied, without the terminator.
// Retail: 0x06d03cf0
unsigned int CopyBoundedString(char* dst, unsigned int size, char const* src)
{
    if (src == nullptr)
        return 0;
    unsigned int length = (unsigned int)strlen(src);
    if (!(length < size))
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
FmtStr ReadMissionLogEntry(INIReader& reader, unsigned int& index)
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
        void* dataPointer = reinterpret_cast<void*>((intptr_t)data);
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
    unsigned int m_GroupID;

public:
    void SetRecord(PlayerData::SavedCharacter* value) { m_Record = value; }
    void SetGroupID(unsigned int value) { m_GroupID = value; }

    // Retail: 0x06d46f10
    char Execute(unsigned const* otherGroupID) override
    {
        float feeling = 0.0f;
        ::Reputation::GetFeelingsTowards(*otherGroupID, m_GroupID, feeling);
        if (!(feeling < 1.0))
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
    name.Clear();
    if (text != nullptr)
        name.Length = CopyBoundedString(name.Data, sizeof(name.Data), text);
    return name;
}

// One key of a costume without its prefix. Case matters here. false for another key.
bool LoadCostumeKey(INIReader& reader, CostumeTarget const& holder, char const* suffix,
                    char const* file)
{
    if (strcmp(suffix, "body") == 0)
    {
        holder.Target->PartIDs[COSTUME_BODY] =
            holder.FindPartID(BODYPART_BODY, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "head") == 0)
    {
        holder.Target->PartIDs[COSTUME_HEAD] =
            holder.FindPartID(BODYPART_HEAD, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "lefthand") == 0)
    {
        holder.Target->PartIDs[COSTUME_LEFT_HAND] =
            holder.FindPartID(BODYPART_LEFT_HAND, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "righthand") == 0)
    {
        holder.Target->PartIDs[COSTUME_RIGHT_HAND] =
            holder.FindPartID(BODYPART_RIGHT_HAND, reader.GetValueString(), file);
        return true;
    }
    if (strcmp(suffix, "hair") == 0)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: hair is no longer a valid bodypart in character (%s)\n",
              __FILE__, __LINE__, file);
        return true;
    }
    if (strcmp(suffix, "accessory") == 0)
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
            return true;
        }
        holder.Target->AddAccessory(id); // also an id of 0
        return true;
    }
    if (strcmp(suffix, "costume") == 0)
    {
        holder.Descriptions->GetCostume(reader.GetValueString(), *holder.Target);
        return true;
    }
    return false;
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
void LoadCollisionGroupKey(INIReader& reader, PlayerData::SavedCharacter& record,
                           std::list<CollisionGroupDesc>& groups)
{
    CacheString name;
    name.Value = StringAlloc(reader.GetValueString(0), false);
    if (record.ShipArchetype == 0)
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

} // namespace

// A hash in multiplayer, the account name in single player.
void PlayerData::BuildAccountDirName(char* out) const
{
    if (IsMPServer())
    {
        Server_AccountDirName(out, AccountName);
    }
    else
    {
        out[0] = '\0';
        wcstombs(out, AccountName, MAX_PATH);
    }
}

void PlayerData::BuildAccountDir(char* out) const
{
    char accountDirName[MAX_PATH];
    BuildAccountDirName(accountDirName);
    _makepath(out, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
}

// Reads [Player] into record. false without a [Player] section or for a character that cannot be
// loaded.
// Retail: 0x06d47120
bool PlayerData::LoadSaveRecord(char const* path, PlayerData::SavedCharacter& record)
{
    (void)*this;

    bool sawPlayer = false;
    SaveFileBuffer buffer;
    INIReader reader;

    buffer.File = fopen(path, "rt");
    if (buffer.File == nullptr)
        return false;
    char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
    fread(magic, 1, sizeof(magic), buffer.File);
    if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
    {
        // Encoded with FLS1.
        fclose(buffer.File);
        buffer.File = fopen(path, "rb");
        if (buffer.File == nullptr)
            return false;
        buffer.ReadTail(SAVE_MAGIC_SIZE);
        buffer.Encode();
    }
    else if (memcmp(magic, "FLSG", sizeof(magic)) == 0)
    {
        // FLSG cannot be read.
        return false;
    }
    else
    {
        buffer.ReadTail(0);
    }

    reader.OpenMemory(buffer.Contents.c_str(),
                       (unsigned int)buffer.Contents.size());

    CostumeTarget comCostume = { &record.ComCostume, nullptr };
    CostumeTarget baseCostume = { &record.BaseCostume, nullptr };

    while (reader.ReadHeader())
    {
        RefreshLoadingProgress();
        int commentDepth = 0;
        if (!reader.IsHeader("Player"))
            continue;

        record.Position = {0.0f, 0.0f, 0.0f};
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                record.Orientation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        sawPlayer = true;
        record.SystemID = 0;
        record.BaseID = 0;
        record.LocationID = 0;             // LastBaseID is not reset
        record.Description = L"";
        record.DescripStrID = 0;
        record.Money = DEFAULT_MONEY;
        record.InterfaceValue = DEFAULT_INTERFACE;
        comCostume.Descriptions = GetCostumeDescriptions();
        baseCostume.Descriptions = comCostume.Descriptions;
        record.WeaponGroups.clear();
        record.Visits.clear();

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
                wchar_t wide[0x400];
                HexToWide(reader.GetValueString(), wide);
                record.Name.assign(wide, wcslen(wide));
                continue;
            }
            if (reader.IsValue("description"))
            {
                wchar_t wide[0x400];
                HexToWide(reader.GetValueString(), wide);
                record.Description.assign(wide, wcslen(wide));
                continue;
            }
            if (reader.IsValue("descrip_strid"))
            {
                record.DescripStrID = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("tstamp"))
            {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
                {
                    record.TimestampHigh = 0;
                    record.TimestampLow = 0;
                }
                else
                {
                    record.TimestampHigh = (unsigned int)reader.GetValueInt(0);
                    record.TimestampLow = (unsigned int)reader.GetValueInt(1);
                }
                continue;
            }
            if (reader.IsValue("ship_archetype"))
            {
                // Ids are written as unsigned numbers, which the atoi of the UCRT would limit to
                // 0x7fffffff.
                record.ShipArchetype =
                    (unsigned int)MsvcrtAtoi(reader.GetValueString());
                if (record.ShipArchetype == 0)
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
                continue;
            }
            if (reader.IsValue("system"))
            {
                record.SystemID = Universe::GetSystemID(reader.GetValueString());
                if (record.SystemID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid system name (%s) in player file (%s)\n",
                      __FILE__, __LINE__, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("base"))
            {
                record.BaseID = Universe::GetBaseID(reader.GetValueString());
                if (record.BaseID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid base name (%s) in player file (%s)\n",
                      __FILE__, __LINE__, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("last_base"))
            {
                record.LastBaseID = Universe::GetBaseID(reader.GetValueString());
                if (record.LastBaseID != 0)
                    continue;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: game (%s) has invalid last_base name (%s) in player file (%s)\n",
                      __FILE__, __LINE__, reader.GetFileName(),
                      reader.GetValueString(), path);
                continue;
            }
            if (reader.IsValue("location"))
            {
                record.LocationID = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("rank"))
            {
                record.Rank = (unsigned int)reader.GetValueInt(0);
                continue;
            }
            if (reader.IsValue("group") || reader.IsValue("initial_rep"))
            {
                FixedString<16> const groupName = MakeGroupName(reader.GetValueString());
                CRepGroupRelationsCB callback;
                callback.SetRecord(&record);
                callback.SetGroupID(::Reputation::GetID(groupName));
                record.Relations.clear();
                ::Reputation::Enumerate(&callback);
                continue;
            }
            if (reader.IsValue("rep_group"))
            {
                FixedString<16> const groupName = reader.IsValueEmpty(0)
                    ? MakeGroupName("")
                    : MakeGroupName(reader.GetValueString(0));
                record.RepGroup = ::Reputation::GetID(groupName);
                continue;
            }
            if (reader.IsValue("house"))
            {
                float const feeling = (float)reader.GetValueFloat(0);
                FixedString<16> const groupName = MakeGroupName(reader.GetValueString(1));
                ::Reputation::Relation entry;
                entry.GroupID = ::Reputation::GetID(groupName);
                entry.Feeling = feeling;
                record.Relations.push_back(entry);
                continue;
            }
            if (reader.IsValue("voice"))
            {
                char const* voice = reader.GetValueString();
                if (voice == nullptr)
                {
                    record.Voice.Clear();
                }
                else
                {
                    record.Voice.Length = CopyBoundedString(record.Voice.Data, sizeof(record.Voice.Data), voice);
                }
                continue;
            }

            {
                char const* const keyName = reader.GetNamePtr();
                char const* const file = reader.GetFileName();
                bool handled = false;
                if (strstr(keyName, "com_") == keyName)
                    handled = LoadCostumeKey(reader, comCostume, keyName + strlen("com_"), file);
                if (!handled)
                    handled = LoadCostumeKey(reader, baseCostume, keyName, file);
                if (handled)
                    continue;
            }

            // Cuts the fraction and keeps the low 32 bits.
            if (reader.IsValue("money"))
            {
                record.Money = (int)(long long)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("num_kills"))
            {
                record.NumKills = (int)(long long)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("num_misn_successes"))
            {
                record.NumMissionSuccesses = (int)(long long)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("num_misn_failures"))
            {
                record.NumMissionFailures = (int)(long long)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("pos"))
            {
                record.Position = reader.GetVector();
            }
            else if (reader.IsValue("rotate"))
            {
                Vector const angles = reader.GetVector();
                Matrix const rotation = EulerMatrix(angles);
                record.Orientation = rotation;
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
                unsigned int const systemID = (unsigned int)reader.GetValueInt(0);
                unsigned char const flags = (unsigned char)reader.GetValueInt(1);
                record.Visits.insert(std::make_pair(systemID, (unsigned char)0))
                    .first->second = flags;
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
        }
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
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        SavedCharacters.find(key);
    if (it != SavedCharacters.end())
        SavedCharacters.erase(it);
    return false;
}

// Retail: 0x06d4b5a0
void PlayerData::ReloadSavedCharacter(char const* fileName)
{
    // In multiplayer fileName has its extension.
    char keyName[MAX_PATH];
    _makepath(keyName, nullptr, nullptr, fileName, IsMPServer() ? nullptr : "fl");

    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir);

    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, keyName, nullptr);

    CharacterID key;
    SafeStrcpy(key.Buffer, sizeof(key.Buffer), keyName);
    PlayerData::SavedCharacter& record = SavedCharacters[key];
    if (LoadSaveRecord(path, record))
    {
        SafeStrcpy(record.FileName, sizeof(record.FileName), keyName);
        return;
    }
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        SavedCharacters.find(key);
    if (it != SavedCharacters.end())
        SavedCharacters.erase(it);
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
        BuildAccountDir(accountDir);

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
            if (!(attempt < MAX_SAVE_NAME_ATTEMPTS))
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

    char accountDirName[MAX_PATH];
    BuildAccountDirName(accountDirName);
    char accountDir[MAX_PATH];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);

    char destination[MAX_PATH];
    _makepath(destination, nullptr, accountDir, "AutoSave", "fl");

    return CopyFileA(g_ServerLastSavePath, destination, FALSE) != 0;
}

// Multiplayer writes the file of the selected character. Single player asks the base and the skip
// flag.
// Retail: 0x06d4c430
bool PlayerData::AutoSave()
{
    if (IsMPServer())
    {
        if (!SelectedCharacter.IsValid() || SystemID == 0)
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
    void WriteCollisionGroups(FILE* out, Archetype::CShipArchetype* ship,
                              std::list<CollisionGroupDesc> const& groups, bool lastBase)
    {
        for (CollisionGroupDesc const& damage : groups)
        {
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
} // namespace

// On a base: also stores the ship and equipment with which a multiplayer character starts again.
// In space: the position from the last report of the client.
void PlayerData::WriteSaveLocation(FILE* out, Vector& savedPos, Matrix& savedOrient)
{
    if (ShipObjectID == 0 && !IsSetID(CurrentBase))
        CurrentBase = LastBaseID;

    Universe::IBase* base = Universe::GetBase(CurrentBase);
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
        savedPos = liveObj->GetPosition();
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
                savedPos = remote->GetLatestUpdate();
            else
                savedPos = liveObj->GetPosition();
        }
    }

    char posBuf[128];
    sprintf(posBuf, "%g,%g,%g", (double)savedPos.x, (double)savedPos.y, (double)savedPos.z);
    fprintf(out, "%s = %s\n", "pos", posBuf);
    savedOrient = liveObj->GetTransform().rotation;
    WriteShipRotation(out, savedOrient);
}

void PlayerData::WriteSaveShip(FILE* out) const
{
    Archetype::CShipArchetype* const ship = ShipArchetype != 0 ? Archetype::GetShip(ShipArchetype) : nullptr;
    if (ship != nullptr)
    {
        char archBuf[32];
        sprintf_s(archBuf, "%u", ship->GetID());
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
    Universe::IBase* const lastBase = Universe::GetBase(LastBaseID);
    if (lastBase == nullptr)
        return;

    SavedCharacter const& baseRecord = SavedCharacters[SelectedCharacter];
    fprintf(out, "%s = %s\n", "last_base", lastBase->Nickname.Value);
    fprintf(out, "\n");
    fprintf(out, "%s = %g\n", "base_hull_status",
            (double)baseRecord.BaseHullStatus);
    Archetype::CShipArchetype* baseShip = Archetype::GetShip(ShipArchetype);
    WriteCollisionGroups(out, baseShip, baseRecord.BaseCollisionGroups, true);
    fprintf(out, "\n");
    WriteLoadout(out, baseRecord.BaseEquipment, true);
}

// Keeps SavedCharacters equal to the file.
void PlayerData::UpdateSavedCharacter(Vector const& savedPos, Matrix const& savedOrient,
                                      unsigned int rank, GlobalReputation::Relation const* relations,
                                      unsigned char relationCount)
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
    record.Rank = rank;
    record.Visits = VisitMap;
    record.WeaponGroups = WeaponGroupName;
    record.BaseID = CurrentBase;
    record.LastBaseID = LastBaseID;
    record.Position = savedPos;
    record.Orientation = savedOrient;
    record.ShipArchetype = ShipArchetype;
    record.LocationID = CurrentLocation;
    record.SystemID = SystemID;
    record.MissionLog = MissionLog;
    record.StartingRing = StartingRing.ID;

    record.ComCostume.CopyFrom(&ComCostume);
    size_t voiceLen = strlen(Voice);
    if (voiceLen >= sizeof(record.Voice.Data))
        voiceLen = sizeof(record.Voice.Data) - 1;
    memcpy(record.Voice.Data, Voice, voiceLen);
    record.Voice.Data[voiceLen] = '\0';
    record.Voice.Length = (unsigned)voiceLen;
    record.BaseCostume.CopyFrom(&BaseCostume);
    record.InterfaceValue = InterfaceState;

    record.Relations.clear();
    for (unsigned int i = 0; i < (unsigned int)relationCount; ++i)
        record.Relations.push_back(relations[i]);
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
    BuildAccountDir(accountDir);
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

    // MissionSave copies this file.
    SafeStrcpy(g_ServerLastSavePath, MAX_PATH, writePath);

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

    // The high half of the FILETIME comes first.
    {
        SYSTEMTIME sysTime;
        FILETIME fileTime;
        GetLocalTime(&sysTime);
        SystemTimeToFileTime(&sysTime, &fileTime);
        char tstampBuf[64];
        sprintf_s(tstampBuf, "%u,%u", fileTime.dwHighDateTime, fileTime.dwLowDateTime);
        fprintf(out, "%s = %s\n", "tstamp", tstampBuf);
    }

    // Needed again for the record below.
    unsigned int const groupCount = GlobalReputation::GroupCount();
    std::vector<GlobalReputation::Relation> relations(groupCount);
    unsigned int affiliation = NO_AFFILIATION;
    unsigned int rank = 0;
    unsigned char relationCount = 0;
    FmtStr name1;
    FmtStr name2;
    {
        wchar_t const* displayName = nullptr;

        GlobalReputation::Vibe::Get(RepVibe, affiliation, rank, relationCount,
                                    relations.data(), name1, name2, displayName);

        // Without a reputation the name is empty.
        {
            char hexBuf[2048];
            WideToHex((displayName != nullptr) ? displayName : L"", hexBuf);
            fprintf(out, "%s = %s\n", "name", hexBuf);
        }

        if (SinglePlayer())
            rank = RankLevel;
        fprintf(out, "%s = %u\n", "rank", rank);

        for (unsigned int i = 0; i < (unsigned int)relationCount; ++i)
        {
            FixedString<16> groupNick;
            groupNick.Clear();
            GlobalReputation::GetNickname(groupNick, relations[i].GroupID);
            char houseBuf[256];
            sprintf_s(houseBuf, "%g, %s", (double)relations[i].Feeling,
                      groupNick.Data);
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

    fprintf(out, "%s = %d\n", "money", Cash);
    fprintf(out, "%s = %d\n", "num_kills", NumKills);
    fprintf(out, "%s = %d\n", "num_misn_successes", NumMissionSuccesses);
    fprintf(out, "%s = %d\n", "num_misn_failures", NumMissionFailures);

    fprintf(out, "\n");

    fprintf(out, "%s = %s\n", "voice", Voice);

    Server_WriteCostume(writer, "com_", ComCostume);
    Server_WriteCostume(writer, "", BaseCostume);

    fprintf(out, "\n");

    {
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
                __FILE__, __LINE__, SystemID);
        }
    }

    // Stay 0 on a base.
    Vector savedPos = { 0.0f, 0.0f, 0.0f };
    Matrix savedOrient(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    WriteSaveLocation(out, savedPos, savedOrient);
    if (CurrentLocation != 0)
        fprintf(out, "%s = %u\n", "location", CurrentLocation);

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

    // Before the state of single player, because this order is that of the file.
    pub::Controller::PlayerSaveMessage saveEvent;
    saveEvent.PlayerID = ClientID;
    saveEvent.File = out;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SAVE, &saveEvent);
    if (SinglePlayer())
        Server_SaveSinglePlayerState(&writer);
    ServerPluginsCharacterSave(ClientID, out);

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
        UpdateSavedCharacter(savedPos, savedOrient, rank, relations.data(), relationCount);

    return true;
}

// Copies the record into the slot and creates the reputation again. The base gives the system.
void PlayerData::ApplySavedCharacter(PlayerData::SavedCharacter const& record,
                                       unsigned int sessionID)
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
    CurrentLocation = 0;
    CharID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    LongEquipmentListPending = !SinglePlayer() && Equipment.Count() > CHARACTER_INFO_MAX_ITEMS;
    ExitedBaseID = 0;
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
void PlayerData::SendVisitedState(unsigned int sessionID)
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
void PlayerData::SendMissionLog(unsigned int sessionID)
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
                                         unsigned int sessionID)
{
    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir);
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, record.FileName, nullptr);

    // Reads the file again for the controllers. When it cannot be read, the reader is empty.
    SaveFileBuffer buffer;
    INIReader reader;
    buffer.File = fopen(path, "rt");
    if (buffer.File != nullptr)
    {
        char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
        fread(magic, 1, sizeof(magic), buffer.File);
        if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
        {
            fclose(buffer.File);
            buffer.File = fopen(path, "rb");
            if (buffer.File != nullptr)
            {
                buffer.ReadTail(SAVE_MAGIC_SIZE);
                buffer.Encode();
            }
        }
        else if (memcmp(magic, "FLSG", sizeof(magic)) != 0)
        {
            buffer.ReadTail(0);
        }
    }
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

    if (buffer.File != nullptr)
    {
        fclose(buffer.File);
        buffer.File = nullptr;
    }
    return true;
}

// Writes the file of a new character: the template NewCharacter.fl or MPNewCharacter.fl next to
// the exe with its %%...%% texts replaced by the choices of the player (NewChar::g_TheDB).
// Helpers local to this file.
namespace
{

// The account folder: a hash in multiplayer, the account name in single player.
// Retail: 0x06d464f0
void BuildAccountDirForName(char* out, wchar_t const* accountName)
{
    char accountDirName[MAX_PATH];
    if (IsMPServer())
        Server_AccountDirName(accountDirName, accountName);
    else
        wcstombs(accountDirName, accountName, MAX_PATH);
    _makepath(out, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
}

} // namespace

// Retail: 0x06d4b790
bool PlayerData::CreateNewCharacter(CreateCharacterInfo const& info)
{
    char accountDir[MAX_PATH];
    BuildAccountDirForName(accountDir, AccountName);

    // A hash of the character's name, also in single player.
    char hashName[MAX_PATH];
    Server_AccountDirName(hashName, info.Name);
    std::string fileName(hashName);
    fileName.append(".");
    fileName.append("fl");

    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, hashName, "fl");

    NewChar::IDatabase const* database = NewChar::g_TheDB;
    NewCharFaction const* faction = database->FindFaction(info.FactionID);
    NewCharPackage const* package = database->FindPackage(info.PackageID);
    NewCharExtra const* homeBase = database->FindExtra(info.BaseID);
    NewCharPilot const* pilot = database->FindPilot(info.PilotID);

    // Only when all four are missing no file is written.
    if (faction == nullptr && package == nullptr && homeBase == nullptr && pilot == nullptr)
        return false;

    bool result = false;
    {
        CSaveGameWriter writer;
        if (writer.Open(path))
        {
            char modulePath[MAX_PATH];
            GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
            char drive[_MAX_DRIVE];
            char dir[MAX_PATH];
            _splitpath(modulePath, drive, dir, nullptr, nullptr);
            char templatePath[MAX_PATH];
            _makepath(templatePath, drive, dir,
                      SinglePlayer() ? "NewCharacter.fl" : "MPNewCharacter.fl", nullptr);

            SaveFileBuffer templateObject;
            INIReader reader;

            bool opened = false;
            templateObject.File = fopen(templatePath, "rt");
            if (templateObject.File != nullptr)
            {
                char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
                fread(magic, 1, sizeof(magic), templateObject.File);
                if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
                {
                    fclose(templateObject.File);
                    templateObject.File = fopen(templatePath, "rb");
                    if (templateObject.File != nullptr)
                    {
                        templateObject.ReadTail(SAVE_MAGIC_SIZE);
                        templateObject.Encode();
                        opened = true;
                    }
                }
                else if (memcmp(magic, "FLSG", sizeof(magic)) != 0)
                {
                    // FLSG cannot be read.
                    templateObject.ReadTail(0);
                    opened = true;
                }
            }

            if (opened)
            {
                reader.OpenMemory(templateObject.Contents.c_str(),
                                   (unsigned int)templateObject.Contents.size());
                // When one is missing the file stays empty and the result is false.
                if (faction != nullptr && package != nullptr && homeBase != nullptr &&
                    pilot != nullptr)
                {
                    FILE* const out = writer.File;
                    // A key without values repeats the text of the key before it.
                    char joined[0x400];
                    joined[0] = '\0';
                    while (reader.ReadHeader())
                    {
                        fprintf(out, "\n[%s]\n", reader.GetHeaderPtr());
                        while (reader.ReadValue())
                        {
                            char const* const key = reader.GetNamePtr();
                            if (_stricmp(key, "%%Package%%") == 0)
                            {
                                fprintf(out, "%s = %s\n", "ship_archetype", package->Ship.c_str());
                                Loadout::Map const* map =
                                    Loadout::Get(Loadout::GetID(package->Loadout.c_str()));
                                if (map == nullptr)
                                {
                                    g_Fdump(FDUMP_WARNING,
                                          "%s(%d) : *** WARNING: new character package loadout (%s) "
                                          "not found; no equipment written\n",
                                          __FILE__, __LINE__, package->Loadout.c_str());
                                    continue;
                                }
                                for (EquipDesc const& item : map->Items)
                                {
                                    Archetype::CEquipmentArchetype const* equipment =
                                        Archetype::GetEquipment(item.ArchID);
                                    if (equipment == nullptr)
                                        continue;
                                    char line[0x100];
                                    if (item.Equipped)
                                    {
                                        sprintf(line, "%u, %s", equipment->Nickname.ID, item.Hardpoint.Value);
                                        fprintf(out, "%s = %s\n", "equip", line);
                                    }
                                    else
                                    {
                                        sprintf(line, "%u, %d", equipment->Nickname.ID, item.Count);
                                        fprintf(out, "%s = %s\n", "cargo", line);
                                    }
                                }
                                continue;
                            }

                            // Joins the values with ", ".
                            int const count = (int)reader.GetNumParameters();
                            for (int index = 0; index < count; ++index)
                            {
                                if (index == 0)
                                    joined[0] = '\0';
                                else
                                    strcat(joined, ", ");
                                char const* value = reader.GetValueString((unsigned int)index);
                                char scratch[0x400];
                                if (value[0] == '%')
                                {
                                    if (_stricmp(value, "%%Name%%") == 0)
                                    {
                                        WideToHex(info.Name, scratch);
                                        value = scratch;
                                    }
                                    else if (_stricmp(value, "%%Faction%%") == 0)
                                    {
                                        value = faction->RepGroup.c_str();
                                    }
                                    else if (_stricmp(value, "%%Money%%") == 0)
                                    {
                                        sprintf(scratch, "%u", (unsigned int)package->Money);
                                        value = scratch;
                                    }
                                    else if (_stricmp(value, "%%Base_Costume%%") == 0)
                                    {
                                        value = pilot->Body.c_str();
                                    }
                                    else if (_stricmp(value, "%%Comm_Costume%%") == 0)
                                    {
                                        value = pilot->Comm.c_str();
                                    }
                                    else if (_stricmp(value, "%%Voice%%") == 0)
                                    {
                                        value = pilot->Voice.c_str();
                                    }
                                    else if (_stricmp(value, "%%Home_System%%") == 0)
                                    {
                                        // The text stays when the base or system is unknown.
                                        Universe::IBase const* base = Universe::GetBase(info.BaseID);
                                        if (base != nullptr)
                                        {
                                            Universe::ISystem const* system =
                                                Universe::GetSystem(base->SystemID);
                                            if (system != nullptr)
                                                value = system->Nickname.Value;
                                        }
                                    }
                                    else if (_stricmp(value, "%%Home_Base%%") == 0)
                                    {
                                        value = homeBase->Value.c_str();
                                    }
                                }
                                strcat(joined, value);
                            }
                            fprintf(out, "%s = %s\n", key, joined);
                        }
                        fprintf(out, "\n");
                    }
                    result = true;
                }
                reader.Close();
            }

            if (!writer.Close())
                result = false;

            if (templateObject.File != nullptr)
            {
                fclose(templateObject.File);
                templateObject.File = nullptr;
            }
        }

        if (result)
        {
            ReloadSavedCharacter(fileName.c_str());
            if (!SinglePlayer())
            {
                g_Fdump(FDUMP_NOTICE, "LOG: Create character on account %S (\"%s\")\n",
                      Server_LogName(AccountName).c_str(), path);
            }
        }
    }
    return result;
}
