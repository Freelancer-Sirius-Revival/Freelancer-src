// PlayerData: the state of one player in Server.dll. The character files are read and written in
// src/Game/Server/CharacterFile.cpp.
//
// Retail: Server.dll, class PlayerData.

#pragma once

#include "IServerTypes.h"
#include "Common/Costume.h"
#include "Common/EquipDesc.h"
#include "Common/Reputation.h"
#include "Common/Archetype.h"

#include <cstddef>
#include <cstdio>
#include <list>
#include <map>
#include <string>
#include <vector>

class CPlayerTradeOffer;   // PlayerTradeOffer.h (PlayerData::TradeOffer)
class Vector;              // INIReader.h (PlayerData::CheckPositionBound)
class CharacterSet;       // CharacterSet.h (PlayerData::BuildCharacterSet)
class CPlayerGroup;        // Pub.h (PlayerData::Group)
struct CSaveGameWriter;    // SaveGame.h (PlayerData::WritePlayerSection)
class CAccount;            // PlayerDB.h (PlayerData::Account)

// Why a player is reported as a cheater. The values are indices of the texts in
// PlayerData::ReportCheat.
enum CheatReason
{
    CHEAT_REASON_NONE = 0,
    CHEAT_REASON_SHIP_RELATED = 1,              // the equipment is worth more than the player has earned
    CHEAT_REASON_NOT_SOLD_ON_BASE = 2,
    CHEAT_REASON_EXCEEDS_SHIP_SPECS = 3,
    CHEAT_REASON_SHIP_CAPACITY_EXCEEDED = 4,    // more cargo than the hold can take
};

// One player slot. PlayerDB owns the array of them.
struct PlayerData
{
    // A visit that is recorded later, because a wreck can drop several items.
    struct PendingSolarVisit
    {
        WorldObjectID SolarID;
        unsigned char VisitFlags;
    };

    // The contents of a character file. The names behind the members are the keys of the file.
    struct SavedCharacter
    {
        char FileName[0x200];
        std::wstring Name;                           // `name`, in hexadecimal
        std::wstring Description;                    // `description`, in hexadecimal
        unsigned int DescripStrID;                   // `descrip_strid`
        unsigned int TimestampLow;                   // `tstamp`, second value
        unsigned int TimestampHigh;                  // `tstamp`, first value
        GameArchetypeID ShipArchetype;               // `ship_archetype`
        int Cash;                                    // `money`
        int NumKills;
        int NumMissionSuccesses;
        int NumMissionFailures;
        float RelativeHealth;
        EquipDescList Equipment;                     // `equip` + `cargo`
        std::list<CollisionGroupDesc> CollisionGroups;
        float BaseHullStatus;
        EquipDescList BaseEquipment;                 // `base_equip` + `base_cargo`
        std::list<CollisionGroupDesc> BaseCollisionGroups;
        UniverseBaseID CurrentBase;
        UniverseBaseID LastBaseID;
        BaseRoomID CurrentLocation;
        StarSystemID SystemID;
        Vector InitialPos;
        Matrix InitialOrnt;
        unsigned int StartingRing;                   // nickname id of the ring where a new character starts
        unsigned int RankLevel;
        std::vector< ::Reputation::Relation> Relations; // `house` / `group` / `initial_rep`
        ReputationGroupID RepGroup;                  // NO_AFFILIATION for none
        Costume ComCostume;                          // the `com_*` keys
        FixedString<32> Voice;
        Costume BaseCostume;                         // the bare costume keys
        SubObjectID::EquipIDMaker EquipIDGenerator;
        std::string WeaponGroupLines;                // `wg`, the lines unchanged
        std::list<FmtStr> MissionLog;                // `log`
        unsigned int InterfaceState;
        std::map<unsigned int, unsigned char> VisitMap; // `visit`

        SavedCharacter()
            : Name(), Description(), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
              ShipArchetype(NO_ARCHETYPE_ID), Cash(0), NumKills(0), NumMissionSuccesses(0),
              NumMissionFailures(0), RelativeHealth(1.0f), Equipment(), CollisionGroups(),
              BaseHullStatus(1.0f), BaseEquipment(), BaseCollisionGroups(), CurrentBase(NO_BASE_ID),
              LastBaseID(NO_BASE_ID), CurrentLocation(NO_ROOM_ID), SystemID(NO_SYSTEM_ID), StartingRing(0), RankLevel(0),
              Relations(), RepGroup(NO_AFFILIATION), EquipIDGenerator(), WeaponGroupLines(),
              MissionLog(), InterfaceState(0), VisitMap()
        {
            FileName[0] = '\0';
            InitialPos = {0.0f, 0.0f, 0.0f};
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    InitialOrnt.e[row][col] = 0.0f;
            ComCostume = Costume();
            BaseCostume = Costume();
            Voice.Length = 0;
            Voice.Data[0] = '\0';
        }
    };

    PlayerData();
    // Runs Teardown.
    ~PlayerData();

    // Adds an item and returns its id. Without a selected character in multiplayer it returns
    // SUBOBJ_ID_NONE. Without mission, a good that can be stacked is added to an existing stack.
    // notify sends FLPACKET_SERVER_SETADDITEM.
    unsigned short AddEquipment(GameArchetypeID archID, CacheString const& hardpoint, int count,
                                 float health, bool equipped, bool mission,
                                 bool notify);

    // notify sends FLPACKET_SERVER_SETREMOVEITEM.
    void RemoveEquipment(unsigned short id, int count, bool notify);

    // Removes count units of the first matching cargo.
    void RemoveCargo(GameArchetypeID archID, int count, float health, bool notify);

    // Changes the item id.
    void ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count, float health,
                          bool equipped);

    // Remembers the ship and the equipment, also without a selected character.
    void SnapshotEquipment();

    // Cash stays between 0 and max_cash of [Economy]. The functions that set it need a selected
    // character in multiplayer, send FLPACKET_SERVER_SETCASH and tell the controllers.
    // countEarned also counts the amount in TotalEarned. ResetTotalEarned starts from the value
    // of the equipment.
    void ResetTotalEarned();
    int GetCash() const;
    void SetCash(int cash);
    void AdjustCash(int amount, bool countEarned);

    // Multiplayer: a ship outside the limits is destroyed, and the result is false.
    bool CheckPositionBound(Vector const* position);

    // Gives the player the ship and equipment of the last base again. A save needs it when the
    // ship is destroyed in multiplayer.
    void ReloadShipData();

    // Does nothing for an unknown group.
    void SetCollisionGroupHealth(unsigned short groupID, float health);

    // notify sends FLPACKET_SERVER_SETHULLSTATUS.
    void SetRelativeHealth(float relativeHealth, bool notify);

    // Cancels the running trade, if there is one.
    void TerminateTrade();

    // Cancels the trade request that this player has sent and tells the partner. dropPartnerEntry
    // also removes it from the partner's list.
    void CancelTradeRequest(bool dropPartnerEntry);

    // Sends a trade request; an earlier one is cancelled. Nothing is sent to an empty slot.
    void SetTradeRequest(GameClientID targetID);

    // Replaces the groups and sends FLPACKET_SERVER_SETCOLLISIONGROUPS.
    void SetCollisionGroups(std::list<CollisionGroupDesc> const& groups);

    // A new ship starts with undamaged collision groups. An unknown archetype is refused.
    void SetShipArch(GameArchetypeID shipArch);

    // Replaces the equipment. Items without an id get a new one.
    void LoadEquipment(EquipDescList const& newList);

    // Sends the whole equipment once after the selection of a character with more items than the
    // character info packet can hold. The client must have applied that packet already, which it
    // has when it enters a base or requests its ship.
    void SendLongEquipmentList();

    // true when the player has cheated; the character is then not saved.
    bool CheckForCheats();

    // The tests of CheckForCheats. EquipmentExceedsShipSpecs: a shield or gun is of a higher
    // class than the ship can mount.
    bool EquipmentExceedsShipSpecs() const;
    bool EquipmentNotSoldOnBase() const;
    // Cash and the prices of the equipment and 80 % of the hull at the current base, also above
    // max_cash of [Economy]. 0 away from a base.
    long long TotalEquipmentValue() const;
    bool HoldOverCapacity() const;

    // Visits from loot drops wait in PendingVisits until the player leaves the system or is
    // saved.
    bool ShouldQueueVisit(WorldObjectID solarID, unsigned char flags) const;
    void QueueVisit(WorldObjectID solarID, unsigned char flags);
    void FlushPendingVisits();

    // Writes the character file. fileName is a name without a path; single player adds ".fl".
    // false when the player has cheated or the file cannot be opened.
    bool SerializeToFile(char const* fileName, wchar_t const* description,
                           unsigned int descripStrID);

    // Reads a character file. true when it has a [Player] section.
    bool ReadCharacterFile(char const* path, SavedCharacter& record);

    // Reads dir\fileName into SavedCharacters and replaces the entry of an earlier reading. An entry
    // that cannot be read is removed.
    bool ReadCharacterOfAccount(char const* dir, char const* fileName);

    // Reads a file again that has just been written.
    void RereadCharacter(char const* fileName);

    // An empty name takes a free "Save%04x".
    bool SaveGame(char const* name, wchar_t const* description, unsigned int descripStrID);

    // Writes a numbered save and copies it to AutoSave.fl. true when both have worked.
    bool MissionSave(unsigned int descripStrID);

    // Multiplayer writes the file of the selected character. Single player writes AutoSave.fl
    // unless the base forbids it or SkipNextAutosave was called.
    bool AutoSave();

    void SkipNextAutosave();

    // Copies a saved character into this slot and creates its reputation again.
    void ApplySavedCharacter(SavedCharacter const& record, GameClientID sessionID);

    // Sends the visit map (VisitedStateHeader).
    void SendVisitedState(GameClientID sessionID);

    void SendMissionLog(GameClientID sessionID);

    // The second part of SelectCharacter: takes the values of record, sends the client what it needs
    // and lets the controllers read the other sections of the file.
    void StartSelectedCharacter(SavedCharacter const& record, GameClientID sessionID);

    // Writes a new character file from NewCharacter.fl or MPNewCharacter.fl, encodes it and loads
    // it.
    bool CreateNewCharacter(CreateCharacterInfo const& info);

    // Multiplayer only: takes the player out of the world, the group and the player lists.
    void DeselectCharacter(GameClientID sessionID);

    // false for an unknown character. In multiplayer the current character leaves the world
    // first, and the player lists and reputations are exchanged with all players.
    bool SelectCharacter(CharacterID const& id, GameClientID sessionID);

    // Makes the list of characters: Restart.fl, AutoSave.fl, then the newest first. In
    // multiplayer a selected character is saved and leaves the world. Moves SaveFailureCount into
    // out.
    void BuildCharacterSet(CharacterSet& out);

    // Deletes the file and the entry of a character. A selected one is deselected first;
    // Restart.fl is refused.
    bool DestroyCharacter(CharacterID const& charID, GameClientID sessionID);

    // Multiplayer: disconnects the client.
    void SendClientNullPacket();

    // ">>>BAD   NAME<<<" without a name.
    const wchar_t* GetCharacterName() const;

    // Always true in single player.
    bool HasSelectedCharacter() const;

    // Single player, or a character is selected.
    bool EquipGateOpen() const;

    LoginStatus LoginAccount(const char* accountDir, const LoginInfo& info,
                                GameClientID sessionID);

    unsigned short NextEquipID();

    void ReportCheat(CheatReason reason);

    void Teardown();

    // Adds the new flags to those that are known.
    void MergeVisitFlags(unsigned int id, unsigned char visitFlags);

    // Handles a mission log message of the client: 0 clears the log, 1 adds entries at its front.
    void ApplyMissionLogUpdate(unsigned char* data, int dataLen);

    Vector const& GetInitialPos() const { return InitialPos; }
    Matrix const& GetInitialOrnt() const { return InitialOrnt; }

    GameArchetypeID GetShipArchetype() const { return ShipArchetype; }
    float GetRelativeHealth() const { return RelativeHealth; }
    EquipDescList const& GetEquipment() const { return Equipment; }
    std::list<CollisionGroupDesc> const& GetCollisionGroups() const { return CollisionGroups; }

    unsigned int GetRankLevel() const { return RankLevel; }

    void SetGroupMission(ContentControllerID missionID, GameClientID setBy);

    void SetWeaponGroupLines(char const* text) { WeaponGroupLines = text; }
    void SetInterfaceState(unsigned int value) { InterfaceState = value; }

private:
    // Values of the file that SerializeToFile also stores in SavedCharacters. Position and
    // Orientation stay 0 on a base.
    struct WrittenState
    {
        Vector Position = {0.0f, 0.0f, 0.0f};
        Matrix Orientation = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        unsigned int Rank = 0;
        std::vector< ::Reputation::Relation> Relations;
    };

    WrittenState WritePlayerSection(CSaveGameWriter& writer, wchar_t const* description,
                                    unsigned int descripStrID);
    void WriteSaveReputation(FILE* out, WrittenState& written) const;
    void WriteSaveLocation(FILE* out, WrittenState& written);
    void WriteSaveShip(FILE* out) const;
    void WriteRespawnShip(FILE* out);
    void UpdateSavedCharacter(WrittenState const& written);

public:
    // The slot is used while ClientID is not 0.
    BaseRoomID CurrentLocation;       // the room; 0 in space
    UniverseBaseID CurrentBase;       // the base; 0 in space

    int Cash;                          // 0 to max_cash of [Economy]
    StarSystemID SystemID;
    GameArchetypeID ShipArchetype;

    // The base that BaseEnter has set, 0 for none. In multiplayer the requests of the client for
    // ship, equipment and cash are accepted only while it is not 0.
    UniverseBaseID EnteredBaseID;

    // Where the ship starts in space.
    Vector InitialPos;
    Matrix InitialOrnt;

    // The mounted equipment and the cargo.
    EquipDescList Equipment;

    // The collision groups of the ship.
    std::list<CollisionGroupDesc> CollisionGroups;

    // The ship and equipment at the last landing.
    GameArchetypeID EquipSnapshotArch;
    EquipDescList EquipSnapshot;

    // The costume on bases.
    Costume BaseCostume;

    // The costume in the comm window; `com_` keys of the save file.
    Costume ComCostume;

    // `voice` of the save file.
    char Voice[0x20];

    unsigned int RankLevel;
    int MoneyNeededToNextRank;
    float DifficultyScale;            // 0 to 2

    int NumKills;
    int NumMissionSuccesses;
    int NumMissionFailures;

    int RepVibe;                      // the reputation vibe

    float RelativeHealth;             // 0 to 1

    // null for none.
    CPlayerGroup* Group;

    // The mission of the group. Every member has a copy.
    ContentControllerID GroupMissionID;
    GameClientID GroupMissionSetBy; // the player who set it

    // The value of the equipment at the last landing and the cash earned since then. The cheat
    // test compares it with the value of the equipment.
    long long TotalEarned;

    GameClientID ClientID;            // 0 for a free slot

    // A cheat is reported only once for each session.
    bool CheatReported;

    // The next autosave is left out.
    bool AutosaveSkipPending;

    // The saves that failed since the last list of characters.
    unsigned int SaveFailureCount;

    // Nickname id of the ring where a new character starts.
    IDString StartingRing;

    CharacterID SelectedCharacter;   // "" for none

    std::string WeaponGroupLines;    // the `wg` lines

    unsigned int InterfaceState;      // the value that the client stores with SetInterfaceState

    // The save file has one line for each entry: MadLibId, ValCount and for each value Data,
    // TypeTag and Flags. The value of type 0x21 is an entry itself.
    std::list<FmtStr> MissionLog;

    // Systems, objects, zones and factions. Visits of solars from loot drops wait in
    // PendingVisits.
    std::map<unsigned int, unsigned char> VisitMap;
    std::vector<PendingSolarVisit> PendingVisits;

    // Gives out the ids of the equipment.
    SubObjectID::EquipIDMaker EquipIDGenerator;

    // The running trade, null for none. IServerImpl::InitiateTrade creates it and TerminateTrade
    // deletes it.
    CPlayerTradeOffer* TradeOffer;
    GameClientID TradeRequestPartner; // the player to whom a trade request was sent, 0 for none
    // The players who have sent a trade request to this one.
    std::vector<GameClientID> InboundTradeRequests;
    WorldObjectID ShipObjectID;      // the ship in space, 0 for none

    UniverseBaseID LastBaseID;       // `last_base` of the save file, the base where the player landed last

    CAccount* Account;               // belongs to g_Players; null after the logout

    wchar_t AccountName[40];

    // The characters of the account folder by their file name, without regard to case.
    std::map<CharacterID, SavedCharacter> SavedCharacters;

    WorldObjectID CreatedShipID;     // the ship id reserved by RequestCreateShip, 0 for none; PlayerLaunch
                                     // accepts no other
    bool LongEquipmentListPending;   // see SendLongEquipmentList
    unsigned int CharID;         // 0; the meaning is unknown

    UniverseBaseID ExitedBaseID;     // the base that the player left last; landing on another one counts as
                                     // a change of the system
};

// Another name for PlayerData. The exported names need PlayerData as the name of the type.
typedef PlayerData PlayerSlot;

#ifdef COMMON_EXPORTS
#define PLAYERDB_API __declspec(dllexport)
#else
#define PLAYERDB_API __declspec(dllimport)
#endif

// Short forms for g_Players.
PlayerSlot* __cdecl PlayerDB_GetPlayer(GameClientID sessionID);

unsigned int __cdecl PlayerDB_GetMaxPlayers();
