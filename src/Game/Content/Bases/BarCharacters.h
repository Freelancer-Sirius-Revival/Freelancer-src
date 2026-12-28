// The bar characters of a base (the people a player meets in its rooms), the offers they carry
// and the bar scenes that RTC scripts put into a room.
// Retail: Content.dll.

#pragma once

#include "NPCs/NpcArchetypes.h"
#include "RandomMissions/RandomMission.h"

#include "Common/Costume.h"
#include "Common/Reputation.h"
#include "Common/FixedString.h"
#include "Common/FLIDMaker.h"
#include "Core/ContentRef.h"

#include <list>
#include <map>
#include <string>
#include <vector>

struct BarCharacter;
struct BaseNpcRumor;
struct BaseNpcKnow;
struct CContentBase;
struct CContentPlayerState;
struct NpcCharacterDesc;
struct CharacterEncounter;
struct CRandomMissionData;

// A bribe offered to one player.
class CBarBribeOffer : public CContentRefObject
{
public:
    int Price = 0;                  // rounded, in credits
    ReputationGroupID Group = NO_AFFILIATION;
    // The hostile groups the offer text names, NO_AFFILIATION for none.
    static constexpr unsigned int HOSTILE_GROUP_COUNT = 3;
    ReputationGroupID IDs[HOSTILE_GROUP_COUNT] = {};
    float Discount = 0.0f;          // reputation missing to the target of a bribe
    // Mad-lib id of the offer text.
    int TextIDs = 0;
};

// A generated random mission and the loader that made it. The loader keeps the mission alive.
struct BarMissionOfferData
{
    RefHandle<CRandomMissionLoader> Loader;
    CRandomMissionData* Mission = nullptr;
    FixedString<24> Type;

    BarMissionOfferData()
    {
        Type.Clear();
    }
};

// A random mission offered by a bar character.
class CBarMissionOffer : public CContentRefObject
{
public:
    explicit CBarMissionOffer(BarMissionOfferData const* data);
    ~CBarMissionOffer() override;

    BarMissionOfferData const& GetData() const { return m_Data; }

private:
    BarMissionOfferData m_Data;
};

enum BarOfferKind
{
    BAR_OFFER_NONE = 0,
    BAR_OFFER_BRIBE = 1,
    BAR_OFFER_MISSION = 2,
    BAR_OFFER_RUMOR = 3,
    BAR_OFFER_KNOW = 4,
};

struct BarOffer
{
    BarOfferKind Kind = BAR_OFFER_NONE;
    RefHandle<CContentRefObject> Object;        // a bribe or a mission
    BaseNpcRumor const* Rumor = nullptr;
    BaseNpcKnow const* Know = nullptr;

    // The player accepts the offer of character. False when the player has too little cash; a
    // mission is started unless the group already has one.
    bool Accept(CContentPlayerState* state, BarCharacter const* character);
};

// The values a bar character is created with.
struct BarCharacterDesc
{
    BarCharacterDesc();
    // The name, faction, looks and voice of npc. Role, Fidget and Nickname stay empty.
    BarCharacterDesc(NpcCharacterDesc const& npc, GameClientID playerID, BaseRoomID roomID,
                     int placement);

    GameClientID PlayerID = NO_CLIENT_ID;   // the only player who sees the character
    ReputationGroupID Affiliation = NO_AFFILIATION;
    int IndividualName = 0;
    Costume Appearance{};
    VoiceProfileID Voice = NO_VOICE_ID;
    BaseRoomID RoomID = NO_ROOM_ID;
    int Placement = -1;
    FixedString<32> Role;
    FixedString<64> Fidget;
    IDString Nickname{};
};

struct BarCharacter
{
    BarCharacter();
    BarCharacter(BarCharacter const& other) = default;
    BarCharacter& operator=(BarCharacter const& other) = delete;

    void Create(BarCharacterDesc const* desc);
    void SetBehavior(unsigned long newBehavior);
    void SetOffer(BarOffer const* newOffer);
    void CountTalk() { ++TalkCount; }
    bool IsSeenBy(GameClientID playerID) const { return PlayerID == NO_CLIENT_ID || PlayerID == playerID; }

    int UseCount;                  // visits and scenes that hold this character
    unsigned long Behavior;         // -1 for none
    unsigned int CharacterID;
    BaseRoomID RoomID;
    ReputationGroupID Affiliation;
    int Placement;
    FixedString<32> Role;
    GameClientID PlayerID;
    CostumeGender Gender;
    VoiceProfileID Voice;
    IDString Nickname;
    // How often the player talked to the character. The bartender greets differently after the
    // first time.
    int TalkCount;
    BarOffer Offer;
};

typedef std::list<BarCharacter> BarCharacterList;

// A placement reserved for one player, counted once per scene.
struct BarPlacementLock
{
    GameClientID PlayerID;
    int Placement;
    int Count;
};

// The bar state of one room.
struct BaseRoomState
{
    std::list<BarPlacementLock> Locks;
    BarCharacterList Characters;
    std::list<BarCharacterList::iterator> CharacterRefs;   // one per visit of a player

    bool HasLock(GameClientID playerID, int placement) const;
    bool HasCharacter(GameClientID playerID, int placement) const;
    void AddLock(GameClientID playerID, int placement);
    // The character of playerID with this role (case-insensitive).
    bool FindCharacter(FixedString<32> const& role, GameClientID playerID,
                       BarCharacterList::iterator* outCharacter);
    int CountCharacters(GameClientID playerID) const;
};

// One role of an RTC script.
struct RTCScriptRole
{
    FixedString<32> Role{};             // empty: never reuses a character
    // From missions\specific_npc.ini; null for an unknown name.
    NpcCharacterDesc const* Character = nullptr;
    int Spot = -1;                  // placement, -1 when not given
    std::string Fidget;
};

// The characters an RTC script put into a room for one player and the placements it reserved.
struct BarScene
{
    CContentBase* Base = nullptr;
    int SceneID = 0;
    GameClientID PlayerID = NO_CLIENT_ID;
    BaseRoomID RoomID = NO_ROOM_ID;
    std::vector<int> Placements;
    std::vector<BarCharacterList::iterator> Characters;

    // Gives the characters and the placements back. The first character keeps its behavior when
    // keepRoles has its role.
    void Release(std::vector<RTCScriptRole> const* keepRoles);
};
