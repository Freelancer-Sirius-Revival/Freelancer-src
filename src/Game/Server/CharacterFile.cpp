// The character-file family: the parser that reads a saved character into the slot's record
// container, the login-scan and post-save wrappers around it, the save wrappers, the serializer
// they end in (SerializeToFile and its helpers), and the record-to-live-slot copy that
// CharacterSelect runs.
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
#include "Decomp/MsvcrtCompat.h"          // MsvcrtAtoi (the wrapping MSVCRT.DLL atoi)
#include "ServerInternal.h"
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

// The character-file entry points of Server.dll: PlayerData members, declared in
// PlayerData.h. Server-internal, not exported.
//
// The writer they all end in is PlayerData::SerializeToFile, below, after
// PlayerData::SkipNextAutosave.

// Nothing parses onto the live slot: the parser fills the record in the SavedCharacters
// map (PlayerData::SavedCharacter), keyed by file name, and CharacterSelect copies that
// record onto the slot later.
//
// The head and multiplayer-only front of character selection are
// PlayerData::SelectCharacter (PlayerData.cpp); its tail is
// PlayerData::LoadSelectedCharacter below, and ApplySavedCharacter its record-to-slot copy.
// Helpers local to this file.
namespace
{

// The fields of one value of a `log` line: data, type tag, flags.
unsigned int const MISSION_LOG_VALUE_FIELDS = 3;

constexpr float FULL_FEELING_REPLACEMENT = 0.95f;
constexpr int DEFAULT_MONEY = 1968;
constexpr unsigned int DEFAULT_INTERFACE = 3;
constexpr int MAX_SAVE_NAME_ATTEMPTS = 200;
constexpr int AUTOSAVE_DESCRIPTION_CHARS = 512;

// ---------------------------------------------------------------------------
// Returns the number of characters copied, excluding the terminator.
// ---------------------------------------------------------------------------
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

// CSaveFileBuffer (a SaveGame with a closing destructor) and SaveGame's methods
// (ReadTail, Encode) are in SaveGame.h/.cpp.

} // namespace

// Types and helpers local to this file.
namespace
{

// The {Costume*, CostumeDescriptions const*} pair the parser keeps for each of its two
// costumes (ComCostume, BaseCostume).
struct CostumeTarget
{
    Costume* Target;
    CostumeDescriptions const* Descriptions;

    unsigned int FindPartID(int typeID, char const* name, char const* file) const;

    unsigned int FindAccessoryID(char const* name, char const* file) const;
};

// ---------------------------------------------------------------------------
// A miss or a part whose ID is 0 both warn and return 0.
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// Warns and returns zero for a missing accessory or one with ID zero.
// ---------------------------------------------------------------------------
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

// ---------------------------------------------------------------------------
// One `log` line back into a FmtStr -- the inverse of the writer
// Server_FormatMissionLogEntry ("%u, %u" then ", %u, %u, %u" per Val, recursing for
// TAG_FMT_STR). A value needs three fields; a count past the fields the line holds ends the
// entry there. A TAG_NAV_MARKER value's payload is a pointer the writer printed, so it gets
// an empty NavMarker of its own.
// ---------------------------------------------------------------------------
// Retail: 0x06d4ca60
FmtStr ReadMissionLogEntry(INIReader& reader, unsigned int& index)
{
    unsigned int const madLibID = (unsigned int)reader.GetValueInt(index++);
    int const count = reader.GetValueInt(index++);

    FmtStr local;
    local.BeginMadLib(madLibID);
    local.EndMadLib();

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
            // The Val below owns it (FmtStr::Val::~Val deletes a TAG_FMT_STR subtree).
            dataPointer = new FmtStr(ReadMissionLogEntry(reader, index));
        }
        else if ((short)tag == FmtStr::TAG_NAV_MARKER)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: a log line holds a nav marker for text 0x%08x, "
                  "which a character file cannot restore; the marker is left empty\n",
                  __FILE__, __LINE__, reader.GetFileName(), madLibID);
            // The Val below owns it (FmtStr::Val::~Val deletes a TAG_NAV_MARKER block).
            dataPointer = new FmtStr::NavMarker();
        }
        FmtStr::Val* node = new FmtStr::Val((unsigned short)tag, dataPointer, flags);
        local.Append(node);
    }
    return FmtStr(local);
}

// ---------------------------------------------------------------------------
// The Reputation::CRepGroupCB the parser builds for `group` / `initial_rep`: it holds
// the record and the player's own group id. Execute stores a feeling of 1.0 or more (or
// unordered) as 0.95f.
// ---------------------------------------------------------------------------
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

// FixedString<16> from an INI string, the way every rep-group key builds it.
FixedString<16> MakeGroupName(char const* text)
{
    FixedString<16> name;
    name.Clear();
    if (text != nullptr)
        name.Length = CopyBoundedString(name.Data, sizeof(name.Data), text);
    return name;
}

// The costume keys, one call per costume (com_ costume on the suffix, base costume on
// the whole name). The keys are compared with the terminator counted: an exact,
// case-sensitive match, unlike the INI IsValue keys. False when nothing matched.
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
        // A costume holds COSTUME_ACCESSORY_CAPACITY accessories; further lines are left out.
        if (holder.Target->AccessoryCount >= COSTUME_ACCESSORY_CAPACITY)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Player] has more than %u %s lines in one costume; "
                  "accessory %s is left out\n",
                  __FILE__, __LINE__, file, COSTUME_ACCESSORY_CAPACITY,
                  reader.GetNamePtr(), reader.GetValueString());
            return true;
        }
        holder.Target->AddAccessory(id); // an id of 0 (the miss above) is appended too
        return true;
    }
    if (strcmp(suffix, "costume") == 0)
    {
        holder.Descriptions->GetCostume(reader.GetValueString(), *holder.Target);
        return true;
    }
    return false;
}

// `equip` / `base_equip` / `cargo` / `base_cargo`: the read result is ignored, and the
// id comes from the record's EquipIDGenerator.
void LoadEquipKey(INIReader& reader, PlayerData::SavedCharacter& record,
                  EquipDescList& list, bool cargo)
{
    list.Add(EquipDesc());
    EquipDesc& item = list.Back();
    if (cargo)
        Loadout::ReadCargoLine(reader, item);
    else
        Loadout::ReadEquipLine(reader, item);
    item.SetID(record.EquipIDGenerator.CreateEquipID());
}

// `collision_group` / `base_collision_group`.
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
    // The ship exists: LoadSaveRecord stops at a ship_archetype that names none.
    Archetype::CShipArchetype const* ship = Archetype::GetShip(record.ShipArchetype);
    Archetype::CollisionGroup const* group = ship->GetGroupByName(name);
    if (group == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: collision_group(%s) not found on ship(%s). Skipping.",
              __FILE__, __LINE__, name.Value, ship->Nickname.GetLogString());
        return;
    }
    // Only an existing node is updated; no match adds nothing.
    for (std::list<CollisionGroupDesc>::iterator it = groups.begin(); it != groups.end(); ++it)
    {
        if (it->ID == group->ID)
        {
            it->Health = (float)reader.GetValueFloat(1);
            return;
        }
    }
}

} // namespace

// The account directory name: Server_AccountDirName's "%02x-%08x" hash in MP, the
// narrowed wide account name in SP (wcstombs(out, AccountName, 0x104)).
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

// <accts>\<account dir>.
void PlayerData::BuildAccountDir(char* out) const
{
    char accountDirName[MAX_PATH];
    BuildAccountDirName(accountDirName);
    _makepath(out, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
}

// ===========================================================================
// Reads [Player] into the saved record. Character selection applies it to the live slot.
// ===========================================================================
// Retail: 0x06d47120
bool PlayerData::LoadSaveRecord(char const* path, PlayerData::SavedCharacter& record)
{
    (void)*this;

    bool sawPlayer = false;
    CSaveFileBuffer buffer;
    INIReader reader;

    buffer.File = fopen(path, "rt");
    if (buffer.File == nullptr)
        return false;
    char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
    fread(magic, 1, sizeof(magic), buffer.File);
    if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
    {
        // Encrypted: reopen binary, read from offset 4, decode in place.
        fclose(buffer.File);
        buffer.File = fopen(path, "rb");
        if (buffer.File == nullptr)
            return false;
        buffer.ReadTail(SAVE_MAGIC_SIZE);
        buffer.Encode();
    }
    else if (memcmp(magic, "FLSG", sizeof(magic)) == 0)
    {
        // Refused; ~CSaveFileBuffer closes the file.
        return false;
    }
    else
    {
        // Plain text.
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

        // ---- per-[Player] reset ----------------------------------------------
        record.Position = {0.0f, 0.0f, 0.0f};
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                record.Orientation.e[row][col] = (row == col) ? 1.0f : 0.0f;
        sawPlayer = true;
        record.SystemID = 0;
        record.BaseID = 0;
        record.LocationID = 0;             // LastBaseID is NOT reset
        record.Description = L"";
        record.DescripStrID = 0;
        record.Money = DEFAULT_MONEY;
        record.InterfaceValue = DEFAULT_INTERFACE;
        comCostume.Descriptions = GetCostumeDescriptions();
        baseCostume.Descriptions = GetCostumeDescriptions();
        record.WeaponGroups.clear();
        record.Visits.clear();

        while (reader.ReadValue())
        {
            // Block comments; the depth test is signed.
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
                // MSVCRT.DLL atoi wraps mod 2^32, so a hash id above INT_MAX
                // round-trips; the UCRT atoi would clamp it to 0x7fffffff.
                record.ShipArchetype =
                    (unsigned int)MsvcrtAtoi(reader.GetValueString());
                if (record.ShipArchetype == 0)
                {
                    IDString nickname;
                    nickname.ID = CreateID(reader.GetValueString());
                    record.ShipArchetype = Archetype::GetShipID(nickname);
                }
                // A character whose ship does not exist cannot be played; it is not loaded.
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
                // Rebuild the relations from every group's feeling towards this one.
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
                // An empty value resolves "".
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

            // The costume keys, on the raw key name.
            {
                char const* const keyName = reader.GetNamePtr();
                char const* const file = reader.GetFileName();
                bool handled = false;
                if (strstr(keyName, "com_") == keyName)
                    handled = LoadCostumeKey(reader, comCostume, keyName + strlen("com_"), file);
                if (!handled)
                {
                    // Name and file are fetched again.
                    char const* const bareName = reader.GetNamePtr();
                    handled = LoadCostumeKey(reader, baseCostume, bareName,
                                              reader.GetFileName());
                }
                if (handled)
                    continue;
            }

            // MSVCRT ftol on the unrounded double: 64-bit truncation, low dword stored.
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
                record.Position = {(float)reader.GetValueFloat(0), (float)reader.GetValueFloat(1),
                                   (float)reader.GetValueFloat(2)};
            }
            else if (reader.IsValue("rotate"))
            {
                Vector angles;
                angles = {(float)reader.GetValueFloat(0), (float)reader.GetValueFloat(1),
                          (float)reader.GetValueFloat(2)};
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
                // The whole raw line.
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
            else
            {
                // `logid` is tested and the result dropped.
                reader.IsValue("logid");
            }
        }
    }

    // "Deck2" folds back to "Deck".
    if (MakeLocationID(record.BaseID, "Deck2") == record.LocationID)
        record.LocationID = MakeLocationID(record.BaseID, "Deck");

    // ~CSaveFileBuffer closes the file.
    return sawPlayer;
}

// ===========================================================================
// PlayerData::LoadSavedCharacter -- login scan: one file into its record.
// ===========================================================================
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

// ===========================================================================
// PlayerData::ReloadSavedCharacter -- the post-save reload.
// ===========================================================================
// Retail: 0x06d4b5a0
void PlayerData::ReloadSavedCharacter(char const* fileName)
{
    // No ".fl" extension in MP.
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

// ===========================================================================
// PlayerData::SaveGame -- a named save, or the search for a free "SaveXXXX" name.
// ===========================================================================
// Retail: 0x06d4c800
bool PlayerData::SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID)
{
    std::string fileName;
    if (name[0] != '\0')
    {
        // The name is copied up to the buffer's size and terminated, then cut at the first '.'.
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

        // Up to 200 probes of <dir>\Save%04x.fl from rand() (extension kept even in
        // MP). A name is free when GetFileAttributesA fails with ERROR_FILE_NOT_FOUND.
        int seed = rand();
        for (int attempt = 1; ; ++attempt)
        {
            char candidate[0x20];
            sprintf(candidate, "Save%04x", (int)(short)seed); // sign-extended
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
                break;                                                   // name stays ""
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

// ===========================================================================
// PlayerData::MissionSave -- a save, then a copy to AutoSave.fl.
// ===========================================================================
// Retail: 0x06d4c600
bool PlayerData::MissionSave(unsigned int descripStrID)
{
    if (!SaveGame("", nullptr, descripStrID))
        return false;

    char accountDirName[MAX_PATH];
    BuildAccountDirName(accountDirName);
    char accountDir[MAX_PATH];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);

    // Extension kept even in MP.
    char destination[MAX_PATH];
    _makepath(destination, nullptr, accountDir, "AutoSave", "fl");

    // The just-written save is copied to AutoSave.fl.
    return CopyFileA(g_ServerLastSavePath, destination, FALSE) != 0;
}

// ===========================================================================
// Multiplayer updates the selected file. Only single player observes the skip flag.
// ===========================================================================
// Retail: 0x06d4c430
bool PlayerData::AutoSave()
{
    if (IsMPServer())
    {
        if (IsMPServer() && !SelectedCharacter.IsValid())
            return false;
        if (SystemID == 0)
            return false;
    }

    if (IsMPServer())
    {
        // No end() test: CharacterSelect stores SelectedCharacter only after its own find
        // succeeded, so a record always exists.
        std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
            SavedCharacters.find(SelectedCharacter);

        // "<date> <time>".
        char time[0x10];
        char date[0x10];
        wchar_t description[AUTOSAVE_DESCRIPTION_CHARS];
        _tzset();
        _strtime(time);
        _strdate(date);
        swprintf(description, AUTOSAVE_DESCRIPTION_CHARS, L"%S %S", date, time);
        return SerializeToFile(it->second.FileName, description, 0);
    }

    // Single player.
    bool allowed = true;
    if ((CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        Universe::IBase const* base = Universe::GetBase(CurrentBase);
        if (base->AutosaveForbidden)
            allowed = false;
    }
    if (!AutosaveSkipPending && allowed)
    {
        char name[0x200];
        SafeStrcpy(name, sizeof(name), "AutoSave");
        return SaveGame(name, nullptr, IDS_AUTO_SAVE);
    }
    AutosaveSkipPending = false;
    return false;
}

// ===========================================================================
// PlayerData::SkipNextAutosave -- the one-shot skip latch.
// ===========================================================================
// Retail: 0x06d4c5f0
void PlayerData::SkipNextAutosave()
{
    AutosaveSkipPending = true;
}

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// The save-file writer: Server_WriteCostume, Server_FormatMissionLogEntry and
// PlayerData::SerializeToFile.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Writes one "<prefix><part>" key per body part via GetPartName; a zero part id, a
    // missed part or a null name skips the line. Note the body/head slot swap below. The
    // prefix is "" for the worn costume and "com_" for the comm costume; Server.dll has no
    // literal "com_body". The writer is a CSaveGameWriter. One "<prefix>accessory" key per
    // known accessory follows so saved characters keep their accessories (older builds and
    // the original read these lines too).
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

    // The recursive formatter for one FmtStr `log =` line: "id, count" then
    // ", data, tag, flags" per Val.
    // A nested FmtStr (TAG_FMT_STR, 33) follows a bare ',' with no space, as in saved character
    // files (`..., 33, 0,327682, 2, ...`).
    // The destination is SerializeToFile's 0x1000-byte stack buffer. Neither its size, nor a null
    // subtree on a TAG_FMT_STR node, nor the chain against the count taken first is checked.
    // Retail: 0x06d4cc20
    void Server_FormatMissionLogEntry(char* out, FmtStr const& entry)
    {
        int count = 0;
        for (FmtStr::Val const* node = entry.GetHead(); node != nullptr; node = node->Next)
            ++count;

        sprintf(out, "%u, %u", entry.GetMadLibID(), count);

        // Runs count times, following Val::Next unchecked.
        FmtStr::Val const* node = entry.GetHead();
        for (int remaining = count; remaining > 0; --remaining)
        {
            sprintf(out + strlen(out), ", %u, %u, %u",
                    node->Value,   // the raw payload dword, whatever the tag
                    (unsigned int)node->TypeTag,
                    (unsigned int)node->Flags);

            // TAG_FMT_STR = nested FmtStr (FmtStr.h): bare ',' then recurse after it.
            if (node->TypeTag == FmtStr::TAG_FMT_STR)
            {
                char* const tail = out + strlen(out);
                *tail = ',';
                Server_FormatMissionLogEntry(tail + 1, *node->Subtree);
            }
            node = node->Next;
        }
    }

    // Current and last-base loadouts use the same fields with different key names.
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
                // Leave the health field empty for undamaged cargo.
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

    // Respawn data contains every group. The live ship only needs damaged ones.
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

    // The loader expects Euler angles in degrees. Keep the different rounding points
    // of the three axes so that saving a ship in space produces the same text.
    void WriteShipRotation(FILE* out, Matrix const& m)
    {
        double const degPerRad = 57.2957763671875f;
        double const singularityThreshold = 1.9073486328125e-06; // 2^-19
        double const hypotExact = sqrt((double)m.e[0][0] * m.e[0][0] +
                                       (double)m.e[1][0] * m.e[1][0]);
        float const hypot = (float)hypotExact;
        double angleX = 0.0;
        double angleY = 0.0;
        float angleZ = 0.0f;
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

// When docked, record the loadout used to respawn a multiplayer character.
// In space, save the latest client sample when the remote controller has one.
void PlayerData::WriteSaveLocation(FILE* out, Vector& savedPos, Matrix& savedOrient)
{
    if (ShipObjectID == 0 && (CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0)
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
        // A reused ID can refer to a non-ship. With no remote controller the position stays
        // at zero, even when the object exists.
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

// Refresh the selected character with the same position, rank and relations written to disk.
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

// Multiplayer writes temp.fl first. Single player writes directly to the requested file.
// Retail: 0x06d4ccd0
bool PlayerData::SerializeToFile(char const* fileName, wchar_t const* description,
                                   unsigned int descripStrID)
{
    if (CheckForCheats())
        return false;

    if (!SinglePlayer() && RelativeHealth <= 0.0f)
        ReloadShipData();

    // Commit new discoveries before writing the visit map.
    FlushPendingVisits();
    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir);
    char savePath[MAX_PATH];
    _makepath(savePath, nullptr, accountDir, fileName, IsMPServer() ? nullptr : "fl");

    char tempPath[MAX_PATH];
    sprintf_s(tempPath, "%s\\temp.fl", Server_GetAccountsRoot());

    char const* const writePath = SinglePlayer() ? savePath : tempPath;

    // Close reads back through the same handle. Text mode converts CRLF to LF on that
    // read, so encrypted saves use LF while plain text saves retain CRLF.
    CSaveGameWriter writer;
    if (!writer.Open(writePath))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open %s for writing",
              __FILE__, __LINE__, writePath);
        return false;
    }

    // PlayerData::MissionSave copies the file named here to AutoSave.fl afterwards.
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

    // `tstamp`: the high FILETIME half is printed first, no space after the comma.
    {
        SYSTEMTIME sysTime;
        FILETIME fileTime;
        GetLocalTime(&sysTime);
        SystemTimeToFileTime(&sysTime, &fileTime);
        char tstampBuf[64];
        sprintf_s(tstampBuf, "%u,%u", fileTime.dwHighDateTime, fileTime.dwLowDateTime);
        fprintf(out, "%s = %s\n", "tstamp", tstampBuf);
    }

    // Keep the rank and relations until the multiplayer record has been refreshed.
    unsigned int const groupCount = GlobalReputation::GroupCount();
    GlobalReputation::Relation* const relations = static_cast<GlobalReputation::Relation*>(
        operator new(groupCount * sizeof(GlobalReputation::Relation)));
    unsigned int affiliation = NO_AFFILIATION;
    unsigned int rank = 0;
    unsigned char relationCount = 0;
    FmtStr name1;
    FmtStr name2;
    {
        wchar_t const* displayName = nullptr;

        GlobalReputation::Vibe::Get(RepVibe, affiliation, rank, relationCount,
                                    relations, name1, name2, displayName);

        // A missing reputation record gives an empty name and no group entries.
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
        Universe::ISystem const* sys = Universe::GetSystem(SystemID);
        fprintf(out, "%s = %s\n", "system", sys->Nickname.Value);
    }

    // Docked saves have no transform. Use zeros for both fields in the cached record.
    Vector savedPos = { 0.0f, 0.0f, 0.0f };
    Matrix savedOrient(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    WriteSaveLocation(out, savedPos, savedOrient);
    if (CurrentLocation != 0)
        fprintf(out, "%s = %u\n", "location", CurrentLocation);

    WriteSaveShip(out);
    if (!SinglePlayer())
        WriteRespawnShip(out);

    // WeaponGroupName already contains complete INI lines.
    fprintf(out, "%s", WeaponGroupName.c_str());

    fprintf(out, "\n");

    // `visit`: one line per entry of the committed VisitMap.
    for (std::map<unsigned int, unsigned char>::const_iterator vi = VisitMap.begin();
         vi != VisitMap.end(); ++vi)
    {
        char visitBuf[64];
        sprintf_s(visitBuf, "%u, %u", vi->first, (unsigned int)vi->second);
        fprintf(out, "%s = %s\n", "visit", visitBuf);
    }

    fprintf(out, "\n");

    // `log`: one line per MissionLog FmtStr.
    for (std::list<FmtStr>::const_iterator li = MissionLog.begin();
         li != MissionLog.end(); ++li)
    {
        char logText[LOG_LINE_SIZE];
        Server_FormatMissionLogEntry(logText, *li);
        fprintf(out, "%s = %s\n", "log", logText);
    }

    fprintf(out, "\n");

    fprintf(out, "%s = %u\n", "interface", InterfaceState);

    fprintf(out, "\n");

    // Mission controllers append their sections before the single-player story state.
    pub::Controller::PlayerSaveMessage saveEvent;
    saveEvent.PlayerID = ClientID;
    saveEvent.File = out;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SAVE, &saveEvent);
    if (SinglePlayer())
        Server_SaveSinglePlayerState(&writer);

    if (!writer.Close())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Error writing %s\n",
              __FILE__, __LINE__, writePath);
        _unlink(writePath);
        operator delete(relations);
        return false;
    }

    // The previous character is replaced in one operation before the in-memory character is
    // updated. The original deletes it first and ignores a failed rename.
    if (!SinglePlayer() && !MoveFileExA(tempPath, savePath, MOVEFILE_REPLACE_EXISTING))
    {
        g_Fdump(FDUMP_WARNING, "*** WARNING: Failed to replace %s (Windows error %lu)\n",
                savePath, GetLastError());
        _unlink(tempPath);
        operator delete(relations);
        return false;
    }

    if (!SinglePlayer())
        UpdateSavedCharacter(savedPos, savedOrient, rank, relations, relationCount);

    operator delete(relations);
    return true;
}

// ===========================================================================
// Restores the live slot and rebuilds its reputation. A saved base determines the system.
// ===========================================================================
void PlayerData::ApplySavedCharacter(PlayerData::SavedCharacter const& record,
                                       unsigned int sessionID)
{
    CurrentBase = record.BaseID;
    LastBaseID = record.LastBaseID;
    CurrentLocation = record.LocationID;
    if ((record.BaseID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        LastBaseID = record.BaseID;
        SystemID = Universe::GetBase(record.BaseID)->SystemID;
    }
    else
    {
        SystemID = record.SystemID;
    }

    // The rep vibe is rebuilt.
    if (RepVibe != NO_VIBE_ID)
    {
        ::Reputation::Vibe::Free(RepVibe);
        RepVibe = NO_VIBE_ID;
    }
    Server_VibeID_Alloc(reinterpret_cast<unsigned int*>(&RepVibe));
    ::Reputation::Vibe::Alloc(RepVibe);
    ::Reputation::Vibe::SetClientID(RepVibe, sessionID);
    FmtStr const emptyName;
    ::Reputation::Vibe::Set(RepVibe, record.RepGroup, record.Rank,
                            (unsigned char)record.Relations.size(),
                            record.Relations.empty() ? nullptr : &record.Relations[0],
                            emptyName, emptyName, record.Name.c_str());

    // The com_ costume: four parts, the count (cut to the slots), then only `count`
    // accessory ids.
    ComCostume.CopyFrom(&record.ComCostume);

    VoiceLength = CopyBoundedString(Voice, sizeof(Voice), record.Voice.Data);

    // The base costume, same shape.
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
    CurrentLocation = 0;                                          // after the copy above
    CharID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    ExitedBaseID = 0;
    AutosaveSkipPending = false;
    StartingRing.ID = record.StartingRing;
    RankLevel = record.Rank;

    WeaponGroupName = record.WeaponGroups;
    VisitMap = record.Visits;
    MissionLog = record.MissionLog;
    InterfaceState = record.InterfaceValue;
}

// ===========================================================================
// PlayerData::SendVisitedState.
// Block: VisitedStateHeader, then one VisitedStateEntry per visit. Sent through
// IClient::SendCommonSetVisitedState; rpclocal's sender keeps and frees the block.
// ===========================================================================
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

// The serialized size of one log entry.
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

// IServerImpl::SetMissionLog's worker. Op 0 clears the log;
// op 1 reads a signed count of entries and inserts each before begin() (push_front); any other
// op does nothing. The block must already be checked.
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

// ===========================================================================
// PlayerData::SendMissionLog.
// MissionLogDataHeader {1, entry count}, then the entries. IClient::SendCommonSetMissionLog
// gets the running offset, not `size`; rpclocal keeps and frees the block.
// ===========================================================================
// Retail: 0x06d50740
void PlayerData::SendMissionLog(unsigned int sessionID)
{
    int size = (int)sizeof(MissionLogDataHeader);
    for (std::list<FmtStr>::const_iterator it = MissionLog.begin();
         it != MissionLog.end(); ++it)
        size += it->MissionLogEntrySize();

    unsigned char* const block = static_cast<unsigned char*>(::operator new((size_t)size));
    MissionLogDataHeader* const header = reinterpret_cast<MissionLogDataHeader*>(block);
    header->Type = MISSION_LOG_DATA_ONE_FMTSTR;
    header->Count = (int)MissionLog.size();
    unsigned char* cursor = block + sizeof(MissionLogDataHeader);
    int offset = (int)sizeof(MissionLogDataHeader);
    for (std::list<FmtStr>::const_iterator it = MissionLog.begin();
         it != MissionLog.end(); ++it)
        AppendMissionLogData(&*it, cursor, offset, size);
    g_ClientInterface->SendCommonSetMissionLog(sessionID, block, (unsigned int)offset);
}

// ===========================================================================
// PlayerData::LoadSelectedCharacter -- the second half of character selection, where
// the SP and MP paths join. The record is the one found in SavedCharacters.
// ===========================================================================
bool PlayerData::LoadSelectedCharacter(PlayerData::SavedCharacter const& record,
                                         unsigned int sessionID)
{
    // <accts>\<account dir>\<record file name>.
    char accountDir[MAX_PATH];
    BuildAccountDir(accountDir);
    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, record.FileName, nullptr);

    // The file is read again with the same FLS1 / FLSG / plain three-way as
    // LoadSaveRecord. OpenMemory runs on every path, over an empty buffer when fopen
    // failed or the file is FLSG.
    CSaveFileBuffer buffer;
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

    // Single player only: [Time], feelings and the LOAD_GAME broadcast.
    if (SinglePlayer())
        Server_LoadSinglePlayerState(reader);

    ApplySavedCharacter(record, sessionID);

    SendVisitedState(sessionID);

    // rpclocal's sender leaves the not-owned flag clear, so the string's own buffer goes
    // out as is.
    char const* const weaponGroups = WeaponGroupName.c_str();
    g_ClientInterface->SendCommonSetWeaponGroup(sessionID,
                                                 reinterpret_cast<const unsigned char*>(weaponGroups),
                                                 (unsigned int)strlen(weaponGroups));

    SendMissionLog(sessionID);

    // A 4-byte block holding InterfaceState; the packet takes it over.
    unsigned int* const interfaceBlock = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
    *interfaceBlock = InterfaceState;
    g_ClientInterface->SendCommonSetInterfaceState(sessionID,
                                                    reinterpret_cast<unsigned char*>(interfaceBlock), sizeof(*interfaceBlock));

    // The PLAYER_LOAD broadcast hands the controllers the open reader.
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

// ===========================================================================
// PlayerData::CreateNewCharacter -- new-character template expansion.
// Writes <account dir>\<name hash>.fl from (MP)NewCharacter.fl with the %%...%% placeholders
// substituted from NewChar::g_TheDB.
// ===========================================================================
// Helpers local to this file.
namespace
{

// <accounts root>\<account dir> for an account name (the Server_AccountDirName hash in
// MP, wcstombs in SP).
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

// Expands the character template and reloads the new file into SavedCharacters.
// Retail: 0x06d4b790
bool PlayerData::CreateNewCharacter(CreateCharacterInfo const& info)
{
    char accountDir[MAX_PATH];
    BuildAccountDirForName(accountDir, AccountName);

    // The file name is the Server_AccountDirName hash of the new character's name, in SP
    // too.
    char hashName[MAX_PATH];
    Server_AccountDirName(hashName, info.Name);
    std::string fileName(hashName);
    fileName.append(".");
    fileName.append("fl");

    char path[MAX_PATH];
    _makepath(path, nullptr, accountDir, hashName, "fl");
    _strlwr(hashName);

    // NewChar::g_TheDB's finders (Common.dll's Load fills [Faction], [Package], [Pilot]
    // and every faction `base`).
    NewChar::IDatabase const* database = NewChar::g_TheDB;
    NewCharFaction const* faction = database->FindFaction(info.FactionID);
    NewCharPackage const* package = database->FindPackage(info.PackageID);
    NewCharExtra const* homeBase = database->FindExtra(info.BaseID);
    NewCharPilot const* pilot = database->FindPilot(info.PilotID);

    // Only all four missing returns early with no file.
    if (faction == nullptr && package == nullptr && homeBase == nullptr && pilot == nullptr)
        return false;

    bool result = false;
    {
        CSaveGameWriter writer;
        if (writer.Open(path))
        {
            // The template beside the exe.
            char modulePath[MAX_PATH];
            GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
            char drive[_MAX_DRIVE];
            char dir[MAX_PATH];
            _splitpath(modulePath, drive, dir, nullptr, nullptr);
            char templatePath[MAX_PATH];
            _makepath(templatePath, drive, dir,
                      SinglePlayer() ? "NewCharacter.fl" : "MPNewCharacter.fl", nullptr);

            CSaveFileBuffer templateObject;
            INIReader reader;

            // The same FLS1 / FLSG / plain three-way LoadSaveRecord uses.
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
                    // Plain text. "FLSG" skips to the finalize, the file left open
                    // until teardown.
                    templateObject.ReadTail(0);
                    opened = true;
                }
            }

            if (opened)
            {
                reader.OpenMemory(templateObject.Contents.c_str(),
                                   (unsigned int)templateObject.Contents.size());
                // Any one missing: result stays false, but the (empty) output is
                // still finalized below.
                if (faction != nullptr && package != nullptr && homeBase != nullptr &&
                    pilot != nullptr)
                {
                    FILE* const out = writer.File;
                    // This is never cleared between keys: a key with no values prints
                    // whatever the previous key joined. It starts as "".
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
                                // Ship, then the loadout.
                                fprintf(out, "%s = %s\n", "ship_archetype", package->Ship.c_str());
                                Loadout::Map const* map =
                                    Loadout::Get(Loadout::GetID(package->Loadout.c_str()));
                                // An unknown loadout leaves the new character without equipment.
                                if (map == nullptr)
                                {
                                    g_Fdump(FDUMP_WARNING,
                                          "%s(%d) : *** WARNING: new character package loadout (%s) "
                                          "not found; no equipment written\n",
                                          __FILE__, __LINE__, package->Loadout.c_str());
                                    continue;
                                }
                                for (std::vector<EquipDesc>::const_iterator it = map->Items.begin();
                                     it != map->Items.end(); ++it)
                                {
                                    // An unknown archetype is skipped.
                                    Archetype::CEquipmentArchetype const* equipment =
                                        Archetype::GetEquipment(it->ArchID);
                                    if (equipment == nullptr)
                                        continue;
                                    char line[0x100];
                                    if (it->Equipped)
                                    {
                                        sprintf(line, "%u, %s", equipment->Nickname.ID, it->Hardpoint.Value);
                                        fprintf(out, "%s = %s\n", "equip", line);
                                    }
                                    else
                                    {
                                        sprintf(line, "%u, %d", equipment->Nickname.ID, it->Count);
                                        fprintf(out, "%s = %s\n", "cargo", line);
                                    }
                                }
                                continue;
                            }

                            // Every value, substituted, joined with ", ".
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
                                        // A missing base or system keeps the literal
                                        // placeholder.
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
        // The writer's destructor finds its FILE* already null.
    }
    return result;
}
