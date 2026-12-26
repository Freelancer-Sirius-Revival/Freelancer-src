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
    unsigned int Group = 0;
    // The hostile groups the offer text names, NO_AFFILIATION for none.
    static constexpr unsigned int HOSTILE_GROUP_COUNT = 3;
    unsigned int IDs[HOSTILE_GROUP_COUNT] = {};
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
    explicit CBarMissionOffer(const BarMissionOfferData* data);
    ~CBarMissionOffer() override;

    const BarMissionOfferData& GetData() const { return m_Data; }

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
    const BaseNpcRumor* Rumor = nullptr;
    const BaseNpcKnow* Know = nullptr;

    // The player accepts the offer of character. False when the player has too little cash; a
    // mission is started unless the group already has one.
    bool Accept(CContentPlayerState* state, const BarCharacter* character);
};

// The values a bar character is created with.
struct BarCharacterDesc
{
    BarCharacterDesc();
    // The name, faction, looks and voice of npc. Role, Fidget and Nickname stay empty.
    BarCharacterDesc(const NpcCharacterDesc& npc, unsigned int playerID, unsigned int roomID,
                     int placement);

    unsigned int PlayerID;              // the only player who sees the character
    unsigned int Affiliation;
    int IndividualName;
    Costume Appearance;
    unsigned int Voice;
    unsigned int RoomID;
    int Placement;
    FixedString<32> Role;
    FixedString<64> Fidget;
    IDString Nickname;
};

struct BarCharacter
{
    BarCharacter();
    BarCharacter(const BarCharacter& other);
    BarCharacter& operator=(const BarCharacter& other) = delete;
    ~BarCharacter();

    void Create(const BarCharacterDesc* desc);
    void SetBehavior(unsigned long newBehavior);
    void SetOffer(const BarOffer* newOffer);
    void CountTalk() { ++TalkCount; }

    int UseCount;                  // visits and scenes that hold this character
    unsigned long Behavior;         // -1 for none
    unsigned int CharacterID;
    unsigned int RoomID;
    unsigned int Affiliation;
    int Placement;
    FixedString<32> Role;
    unsigned int PlayerID;
    CostumeGender Gender;
    unsigned int Voice;
    IDString Nickname;
    // How often the player talked to the character. The bartender greets differently after the
    // first time.
    int TalkCount;
    BarOffer Offer;
};

typedef std::list<BarCharacter> BarCharacterList;

extern int g_BarCharacterCount;

// Scene id -> base.
extern std::map<int, CContentBase*> g_BarSceneBases;

// A placement reserved for one player, counted once per scene.
struct BarPlacementLock
{
    unsigned int PlayerID;
    int Placement;
    int Count;
};

// The bar state of one room.
struct BaseRoomState
{
    std::list<BarPlacementLock> Locks;
    BarCharacterList Characters;
    std::list<BarCharacterList::iterator> CharacterRefs;   // one per visit of a player

    bool HasLock(unsigned int playerID, int placement) const;
    bool HasCharacter(unsigned int playerID, int placement) const;
    void AddLock(unsigned int playerID, int placement);
    // The character of playerID with this role (case-insensitive).
    bool FindCharacter(const FixedString<32>& role, unsigned int playerID,
                       BarCharacterList::iterator* outCharacter);
    int CountCharacters(unsigned int playerID) const;
};

// One role of an RTC script.
struct RTCScriptRole
{
    FixedString<32> Role;               // empty: never reuses a character
    // From g_SpecificNpcs; null for an unknown name.
    const NpcCharacterDesc* Character;
    int Spot;                       // placement, -1 when not given
    std::string Fidget;
};

// The characters an RTC script put into a room for one player and the placements it reserved.
struct BarScene
{
    CContentBase* Base;
    int SceneID;
    unsigned int PlayerID;
    unsigned int RoomID;
    std::vector<int> Placements;
    std::vector<BarCharacterList::iterator> Characters;

    // Gives the characters and the placements back. The first character keeps its behavior when
    // keepRoles has its role.
    void Release(const std::vector<RTCScriptRole>* keepRoles);
};
