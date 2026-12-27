// ScriptBehavior, the script behavior of a character in a base, and its input
// CharacterBehaviorDescription.
//
// Retail: Common.dll, class ScriptBehavior.

#pragma once

#include "Exports.h"
#include "IObjInspectImpl.h"

#include <cstddef>

constexpr int BEHAVIOR_ID_SLOTS = 32;
constexpr int BEHAVIOR_SCRIPT_SLOTS = 32;

// The client shows the cursor "talk_<name>" of the same name.
enum CharacterDialogType : int
{
    DIALOG_BLOWOFF = 0,
    DIALOG_BRIBE = 1,
    DIALOG_RUMOR = 2,
    DIALOG_MISSION = 3,
    DIALOG_INFO = 4,
    DIALOG_STORY = 5,
};

// What the client does with a script of a behavior.
enum ScriptEntryKind : int
{
    SCRIPT_ENTRY_PLAIN = 0,       // played, then the next entry
    SCRIPT_ENTRY_OFFER = 1,       // the decision: opens the offer dialog
    SCRIPT_ENTRY_ACCEPT = 2,      // the Accept branch
    SCRIPT_ENTRY_DECLINE = 3,     // the Decline branch
    SCRIPT_ENTRY_INFO = 4,        // opens the info box; continues as the Accept branch
    SCRIPT_ENTRY_TRAFFIC = 5,     // client only: a room's traffic scene, repeated
    SCRIPT_ENTRY_OFFER_TAKEN = 6, // a multiplayer group offer another player accepted
};

// The input of ScriptBehavior::Init.
struct CharacterBehaviorDescription
{
    // IDArray and StringArray stay unset.
    CharacterBehaviorDescription()
        : LocationID(NO_ROOM_ID), ApplySpatial(1), Autoplay(0), GenericScript(1), RelocateLocationID(NO_ROOM_ID), StartRoomLocationID(NO_ROOM_ID), BindSingleCharacter(1),
          IDArrayCount(0), ScriptCount(0), DialogType(DIALOG_BLOWOFF), OfferID(0), OfferKind(0),
          RtcID(0), Filter(NO_CLIENT_ID)
    {
        for (int index = 0; index < BEHAVIOR_SCRIPT_SLOTS; ++index)
        {
            ScriptFiles[index] = nullptr;
            ScriptKinds[index] = SCRIPT_ENTRY_PLAIN;
        }
    }
    ~CharacterBehaviorDescription()
    {
        NameFmtStr.Destroy();
        DescFmtStr.Destroy();
    }

    BaseRoomID LocationID;
    unsigned char ApplySpatial;
    unsigned char Autoplay;
    unsigned char GenericScript;
    BaseRoomID RelocateLocationID;
    BaseRoomID StartRoomLocationID;
    unsigned char BindSingleCharacter;
    unsigned IDArray[BEHAVIOR_ID_SLOTS];
    char const* StringArray[BEHAVIOR_ID_SLOTS];
    int IDArrayCount;
    char const* ScriptFiles[BEHAVIOR_SCRIPT_SLOTS];
    unsigned ScriptKinds[BEHAVIOR_SCRIPT_SLOTS];
    int ScriptCount;
    unsigned DialogType;
    unsigned OfferID;             // the client sends it back in IServer::MissionResponse
    unsigned OfferKind;           // pub::Controller::MissionOfferKind
    FmtStr NameFmtStr;
    FmtStr DescFmtStr;
    unsigned RtcID;
    // The session that gets the behavior, 0 for every session.
    GameClientID Filter;

    // Adds a script unless text is null or empty. The caller adds at most BEHAVIOR_SCRIPT_SLOTS.
    void AppendText(char const* text, unsigned int value);
};

// One behavior, sent from the server to the client with Marshal and Unmarshal.
class COMMON_API ScriptBehavior
{
public:
    ScriptBehavior();
    ScriptBehavior(ScriptBehavior const& other);
    ~ScriptBehavior();
    ScriptBehavior& operator=(ScriptBehavior const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    unsigned long GetKey() const;  // retail: get_key
    void Init(CharacterBehaviorDescription const& desc);  // retail: init
    void Marshal(MarshalBuffer* buf) const;  // retail: marshal
    void Unmarshal(MarshalBuffer* buf);  // retail: unmarshal

    int BehaviorID;               // the handle of the server's record
    BaseRoomID LocationID;
    unsigned char ApplySpatial;
    unsigned char Autoplay;
    unsigned char GenericScript;
    BaseRoomID RelocateLocationID;
    BaseRoomID StartRoomLocationID;
    unsigned char BindSingleCharacter;
    // The first IDArrayCount entries are used. The strings are owned.
    unsigned IDArray[BEHAVIOR_ID_SLOTS];
    char* StringArray[BEHAVIOR_ID_SLOTS];
    int IDArrayCount;
    // The first ScriptCount entries are used. ScriptKinds are ScriptEntryKind values. The strings
    // are owned.
    char* ScriptFiles[BEHAVIOR_SCRIPT_SLOTS];
    unsigned ScriptKinds[BEHAVIOR_SCRIPT_SLOTS];
    int ScriptCount;
    unsigned DialogType;
    unsigned OfferID;
    unsigned OfferKind;
    FmtStr NameFmtStr;
    FmtStr DescFmtStr;
    unsigned RTCID;
};
