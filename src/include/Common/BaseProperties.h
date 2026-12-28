// The records of a base's rooms that the server sends to the client: mission vendor offers, news
// broadcasts, characters and ambient scripts, with their descriptions. Also CBaseHint, CCostumeHint
// and CBase.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Reputation.h"
#include "MarshalBuffer.h"

#include <cstddef>
#include <string>
#include <vector>

struct CObject;

// The handle of a BaseDB record (behavior, ambient script, broadcast, offer) that names nothing.
static const unsigned int NO_BASE_DB_HANDLE = 0xffffffff;

// The mission class of an offer. GetIconTexture has an icon for each; any other value has none.
enum MissionClass
{
    MISSION_CLASS_DESTROY = 1,
    MISSION_CLASS_DESTROY_INSTALLATION = 2,
    MISSION_CLASS_ASSASSINATE = 3,
    MISSION_CLASS_DESTROY_CONTRABAND = 4,
    MISSION_CLASS_BOUNTY_OFFER = 5,
    MISSION_CLASS_RETRIEVE_MISSING_ITEM = 6,
};
struct MissionVendorOfferDescription
{
    ~MissionVendorOfferDescription()
    {
        Title.Destroy();
        Description.Destroy();
        Briefing.Destroy();
    }

    UniverseBaseID BaseID = NO_BASE_ID;
    // The client sends both back in IServer::MissionResponse. Kind 2 is a vendor offer.
    unsigned OfferID = 0;
    unsigned OfferKind = 0;
    unsigned MissionClass = 0;
    FmtStr Title;
    FmtStr Description;
    FmtStr Briefing;
    unsigned Reward = 0;
    // The session that gets the offer, 0 for every session.
    GameClientID Filter = NO_CLIENT_ID;

    // Sets every field to zero and empties the texts.
    void Init();
};

// The "icon" keywords of news.ini. The client indexes its icon tables with the value.
enum NewsIcon : unsigned
{
    NEWS_ICON_DEFAULT = 0,      // also for an unknown keyword
    NEWS_ICON_CRITICAL = 1,
    NEWS_ICON_WORLD = 2,
    NEWS_ICON_MISSION = 3,
    NEWS_ICON_SYSTEM = 4,
    NEWS_ICON_FACTION = 5,
    NEWS_ICON_UNIVERSE = 6,
};

struct NewsBroadcastDescription
{
    UniverseBaseID BaseID = NO_BASE_ID;
    // From the [NewsItem] keys of news.ini.
    bool Breaking = false;              // "breaking"
    bool Autoselect = false;            // "autoselect"
    unsigned Icon = NEWS_ICON_DEFAULT;  // "icon", NewsIcon
    FmtStr CategoryName;                // "category"
    FmtStr Headline;                    // "headline"
    FmtStr Text;                        // "text"
    char const* LogoTexture = nullptr;  // "logo"
    char const* AudioName = nullptr;    // "audio"
    // The session that gets the broadcast, 0 for every session.
    GameClientID Filter = NO_CLIENT_ID;

    // Sets every field to zero and empties the texts.
    void Init();
};

struct CharacterDescription
{
    // The id of a room, not of a system.
    BaseRoomID RoomID;
    Costume Cost;
    unsigned NameIDs;
    ReputationGroupID FactionID;
    char const* Script;
    unsigned BehaviorID;
    char const* Location;
    VoiceProfileID VoiceID;
    // The session that sees the character, 0 for every session.
    GameClientID Filter;
};

class COMMON_API MissionVendorProperties
{
public:
    MissionVendorProperties();
    MissionVendorProperties(MissionVendorProperties const& other) = default;
    ~MissionVendorProperties();
    MissionVendorProperties& operator=(MissionVendorProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(MissionVendorOfferDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;
    char const* GetIconTexture() const;  // retail: get_icon_texture

    int Key;                    // the handle, set by the server
    UniverseBaseID BaseID;
    unsigned OfferID;
    unsigned OfferKind;
    unsigned MissionClass;      // MissionClass
    FmtStr Title;
    FmtStr Description;
    FmtStr Briefing;
    // In credits. The client shows a different text for 0.
    unsigned Reward;
};

// A client's answer to a mission vendor offer, with an optional reason.
// pub::GF::MissionVendorAcceptance sends the same data without this class.
class COMMON_API MissionVendorAcceptanceInfo  // retail: MissionVendorAcceptance
{
public:
    MissionVendorAcceptanceInfo();
    MissionVendorAcceptanceInfo(MissionVendorAcceptanceInfo const& other) = default;
    ~MissionVendorAcceptanceInfo();
    MissionVendorAcceptanceInfo& operator=(MissionVendorAcceptanceInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    unsigned long GetKey() const;  // retail: get_key

    int Key;              // the handle of the offer
    UniverseBaseID TargetID;
    bool Accepted;
    FmtStr Reason;
};

class COMMON_API NewsBroadcastProperties
{
public:
    NewsBroadcastProperties();
    // Each copy owns its LogoTexture.
    NewsBroadcastProperties(NewsBroadcastProperties const& other);
    ~NewsBroadcastProperties();
    NewsBroadcastProperties& operator=(NewsBroadcastProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(NewsBroadcastDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;
    char const* GetLogoTexture() const;  // retail: get_logo_texture

    int Key;                    // the handle, set by the server
    UniverseBaseID BaseID;
    bool Breaking;
    bool Autoselect;
    unsigned Icon;              // NewsIcon
    FmtStr CategoryName;
    FmtStr Headline;            // the list entry and the title of the story
    FmtStr Text;
    char* LogoTexture;          // owned; "genericnews" stands in for null
    unsigned AudioID;           // CreateID of NewsBroadcastDescription::AudioName
};

class COMMON_API CharacterProperties
{
public:
    CharacterProperties();
    ~CharacterProperties();
    CharacterProperties& operator=(CharacterProperties const& other);

    void Destroy();  // retail: destroy
    void Init(CharacterDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;

    // The server sets the handle, the session of the player, the room and the handle of the script
    // behavior (BehaviorID).
    unsigned Key;
    GameClientID SessionID;
    BaseRoomID RoomID;
    // The ids of the shown name, the faction that a click marks as met, and Script, the idle Thorn
    // script.
    unsigned NameIDs;
    ReputationGroupID FactionID;
    wchar_t* NameWide;          // owned
    // NameAnsi is the name of the placement. The client finds the placement by the name, the
    // character type and the posture. CharType is SETPOINT_CHAR_PC for a player.
    char* NameAnsi;             // owned
    unsigned CharType;
    unsigned Posture;
    Costume Cost;
    char* Script;               // owned
    unsigned BehaviorID;
    VoiceProfileID VoiceID;
};

// The input of pub::GF::AmbientScriptCreate.
struct AmbientScriptDescription
{
    BaseRoomID RoomID;
    unsigned ScriptID;
    unsigned Flags;       // the low byte is SoundsUseFade
    char const* Name;
    // The session that gets the script, 0 for every session.
    GameClientID Filter;
};

// An ambient script of a room.
class COMMON_API AmbientScriptProperties
{
public:
    AmbientScriptProperties();
    ~AmbientScriptProperties();
    AmbientScriptProperties& operator=(AmbientScriptProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Init(AmbientScriptDescription const& desc);  // retail: init
    void Marshal(class MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(class MarshalBuffer* buf);  // retail: unmarshal
    // retail: get_key
    unsigned long GetKey() const;

    int Key;                // the handle, set by the server after Init
    BaseRoomID RoomID;
    unsigned ScriptID;
    bool SoundsUseFade;
    char* Name;             // owned
};

// The kind of a room's "scene" line.
enum AmbientScriptType
{
    AMBIENT_SCRIPT_AMBIENT = 1,
    AMBIENT_SCRIPT_TRAFFIC = 2,    // obsolete, ReadAmbientScript warns
    AMBIENT_SCRIPT_ONCE = 3,
};
// One "scene" line of a room. RoomData owns the records.
struct COMMON_API AmbientScriptInfo
{
    int Type = 0;           // AmbientScriptType
    std::string Path;       // the .thn script
    unsigned Priority = 0;  // CreateID of the priority, 0 without one
};

// A hint of what to load, with its kind and functions that write and read it as bytes.
struct COMMON_API CBaseHint  // retail: BaseHint
{
    CBaseHint();
    virtual ~CBaseHint();

    virtual unsigned Serialize(unsigned char** outBuf) = 0;
    virtual void UnSerialize(unsigned char const* buf, unsigned size) = 0;
    virtual void CleanUp(unsigned char* buf) = 0;

    unsigned GetKind() const { return m_Kind; }

protected:
    // LOAD_HINT_KIND_COSTUME for CCostumeHint.
    unsigned m_Kind;
};

struct COMMON_API CCostumeHint : public CBaseHint  // retail: CostumeHint
{
    CCostumeHint();
    CCostumeHint(CCostumeHint const& other) = default;
    virtual ~CCostumeHint();
    CCostumeHint& operator=(CCostumeHint const& other);

    // CleanUp releases the buffer.
    unsigned Serialize(unsigned char** outBuf) override;
    void UnSerialize(unsigned char const* buf, unsigned size) override;
    void CleanUp(unsigned char* buf) override;

    Costume const& GetCost() const { return m_Cost; }
    void AssignCost(Costume const& source);

private:
    Costume m_Cost;
};

// The CObject of an IObjInspectImpl.
struct COMMON_API CBase
{
    CBase();
    virtual ~CBase();

    void Cobject(CObject* obj);  // retail: cobject
    CObject* Cobject() const;  // retail: cobject
    long GetIndex() const;  // retail: get_index
    // For classes whose virtual Cobject() hides the one above.
    CObject* GetCObject() const { return m_Object; }

protected:
    CObject* m_Object;
};
