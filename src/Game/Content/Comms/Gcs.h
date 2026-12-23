// GCS, the radio chatter of NPCs in space. SpaceSupport sends its messages to the handler set;
// a handler asks IsGcsCommAllowed and queues an event; the conversation manager turns the event
// into a conversation and plays its lines one after the other. The line and conversation
// classes are in GcsInternal.h.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Common/PubAI.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"
#include "Server/Pub.h"

#include <list>
#include <map>
#include <vector>

struct CSystemInfo;
struct CContentPlayerState;
class CContentSpaceObj;
class CContentShipBase;
class CRmConversationBase;

// The text is cut to 63 characters; it must fit into 63 before that, there is no bound.
void FormatTString64(FixedString<0x40>* out, char const* format, ...);

// The results of PickVoiceLine and the two prefix functions.
enum GcsNameResult
{
    GCS_NAME_OK = 0,
    GCS_NAME_NO_VOICE = -2,
    GCS_NAME_NO_PERMUTATIONS = -3,
    GCS_NAME_NO_RECORD = -4
};

// Picks a recording "<name>_NN<suffix>" of the voice; low numbers are more likely. *out is
// empty when the voice or its recordings are missing.
int __cdecl PickVoiceLine(char const* name, char const* suffix, unsigned int voiceID,
                          FixedString<0x40>* out);

// The recording PickVoiceLine picks, or an empty name.
FixedString<0x40> __cdecl MakeVoiceLineName(char const* name, char const* suffix,
                                        unsigned int voiceID);

// The voice prefix of a base (msg_id_prefix). *out stays as it is for an unknown base.
int __cdecl GetBaseMsgIDPrefix(unsigned int baseID, FixedString<0x40>* out);
// The same for a faction.
int __cdecl GetFactionMsgIDPrefix(unsigned int factionID, FixedString<0x40>* out);

enum GcsObjectReference
{
    GCS_OBJECT_REFERENCE_BUSINESS = 0,         // trader or patrol
    GCS_OBJECT_REFERENCE_FORMATION_DESIG = 1,
    GCS_OBJECT_REFERENCE_NUMBER = 2,
    GCS_OBJECT_REFERENCE_ROLLED_NUMBER = 3
};

// The voice line that names a ship: its business ("trader", "patrol"), its formation
// designation, its number, or a second number spoken after a dash. Empty when the ship has
// none.
FixedString<0x40> __cdecl MakeObjectReferenceName(GcsObjectReference kind, CContentSpaceObj* object,
                                              char const* suffix);
// The voice name of the base a solar docks to, or of the system behind a jump gate or hole.
// Empty for any other object.
FixedString<0x40> __cdecl MakeObjectLocationName(unsigned int spaceObjID);
bool __cdecl HasFormationWingmen(CContentSpaceObj* ship);
// One voice line per decimal digit, the first digit first. The suffix belongs to the last
// digit. A negative number gives nothing.
void __cdecl MakeNumberNames(int number, char const* suffix, std::vector<FixedString<0x40>>* out);
// The voice line of a flee reason.
FixedString<0x40> __cdecl MakeFleeReasonName(pub::AI::CContentCallback::FleeReason reason,
                                             unsigned int voiceID);
// True for the formation leaders that give orders in combat, one in five by the id. The wingmen of
// such a leader say nothing on their own.
bool __cdecl GivesFormationOrders(CContentSpaceObj* leader);
// "To dock", "to moor" or "to land", by the terminal type. Empty for any other type.
FixedString<0x40> __cdecl MakeDockApproachName(TerminalType dockType, char const* suffix);

// The voice roles a line can need; "supports_roles" of voice_properties.ini.
enum VoiceRole : unsigned int
{
    VOICE_ROLE_COMBAT_LEV_2 = 0x4,
    VOICE_ROLE_SCAN = 0x8,
    VOICE_ROLE_HAIL_HAILEE = 0x10,
    VOICE_ROLE_HAIL_DOCK = 0x20,
    VOICE_ROLE_DOCKREQUEST_DOCK = 0x40,
    VOICE_ROLE_DOCKREQUEST_DOCKER = 0x80,
    VOICE_ROLE_BEHAVIOR = 0x100,
    VOICE_ROLE_MISC_CHATTER = 0x200,
    VOICE_ROLE_FIDGET = 0x400,
    VOICE_ROLE_COMBAT_DOCK = 0x800,
    VOICE_ROLE_RANDOM_MISSION_SHIP = 0x1000,
    VOICE_ROLE_MISSION_COMMISSION = 0x2000,
    VOICE_ROLE_COMBAT_LEV_1 = 0x4000,
    VOICE_ROLE_COMBAT_LEV_3 = 0xc004,       // also sets lev_1 and lev_2
};

// The strings 19001 to 19011 of resources.dll give the order in which the texts of a comm are
// played, so that a translation can change it. Each names the plain order of a line with 1 to
// 11 texts.
enum GcsPermutationIDs : unsigned int
{
    IDS_COMM_ORDER_1 = 0x4a39,
    IDS_COMM_ORDER_2 = 0x4a3a,
    IDS_COMM_ORDER_3 = 0x4a3b,
    IDS_COMM_ORDER_4 = 0x4a3c,
    IDS_COMM_ORDER_5 = 0x4a3d,
    IDS_COMM_ORDER_6 = 0x4a3e,
    IDS_COMM_ORDER_7 = 0x4a3f,
    IDS_COMM_ORDER_8 = 0x4a40,
    IDS_COMM_ORDER_9 = 0x4a41,
    IDS_COMM_ORDER_10 = 0x4a42,
    IDS_COMM_ORDER_11 = 0x4a43,
};

// One line of a conversation: speaker, listener and the recordings it plays.
class CGcsLine
{
public:
    virtual ~CGcsLine();
    // False without a system, without a speaker in the system or without a text.
    virtual bool CanPlay();
    // In multiplayer the conversation manager reports the end of the line, in single player the
    // client.
    virtual void Play();
    // True when the message reports the end of this line.
    virtual bool IsDone(pub::Controller::CommCompleteMessage const* done);
    // The seconds of all texts; 5 when one of them is unknown.
    virtual float GetDuration();

    void FetchSpeakerVoiceID() { pub::SpaceObj::GetVoiceID(Speaker, VoiceID); }

    unsigned int Speaker;
    unsigned int Listener;
    unsigned int VoiceID;               // 0 for the speaker's own
    int CostumeID;                      // 0 for none
    std::vector<unsigned int> TextIDs;
    CSystemInfo* System;                // null makes the line unplayable
    // String id of the order in which the client plays the texts (GcsPermutationIDs). A line
    // without it cannot play.
    unsigned int PermutationIDs;
    // String id of the caption; 0 for none.
    unsigned int CaptionIDs;

protected:
    CGcsLine(CSystemInfo* system, unsigned int speaker, unsigned int listener);

    // Reads the speaker's voice. A voice without all the roles makes the line unplayable.
    bool HasVoiceRoles(unsigned int roles);
    // Also draws the chance to speak.
    bool CanSpeak(unsigned int roles);
    // For a line that has another condition before the draw.
    static void DrawSpeakChance();
    void BeginText(unsigned int count)
    {
        PermutationIDs = IDS_COMM_ORDER_1 - 1 + count;
        TextIDs.reserve(count);
    }
    // PushText takes the full name of a recording, PushVoiceLine picks one. The suffix "-" ends
    // the phrase, "+" leaves it open.
    void PushText(char const* name);
    void PushText(FixedString<0x40> const& name);
    void PushVoiceLine(char const* name, char const* suffix);
    // Adds "_p" (plural) to the name for a ship with wingmen, else "_s".
    void PushFormationVoiceLine(CContentSpaceObj* ship, char const* name, char const* suffix);
    // The ship as "Liberty Alpha 1-1".
    void PushShipName(CContentSpaceObj* ship);
    // The ship as "Liberty Alpha 1".
    void PushShortShipName(CContentSpaceObj* ship, char const* suffix);
    // The ship as "Alpha 1-1".
    void PushCallSign(CContentSpaceObj* ship);
    // The ship's model and its business.
    void PushShipType(CContentShipBase* ship);
    void PushNumber(int number, char const* suffix);
    // A line with one text.
    void BuildSingleVoiceLine(unsigned int roles, char const* name);
};

// A line that can be copied. The random mission lines derive from it.
class CGcsCloneableLine : public CGcsLine
{
public:
    virtual CGcsCloneableLine* Clone() = 0;

protected:
    using CGcsLine::CGcsLine;
};

// A line that every listed player with a ship hears, each in its own system.
class CGcsPlayerListLine : public CGcsCloneableLine
{
public:
    explicit CGcsPlayerListLine(CSystemInfo* system);

    // False when no listed player has a ship or when the speaker is dead.
    bool CanPlay() override;
    // In multiplayer the end of the line is reported only when the last player of the list has
    // a ship.
    void Play() override;
    // The line ends for all when it ends for one player.
    bool IsDone(pub::Controller::CommCompleteMessage const* done) override;
    CGcsCloneableLine* Clone() override;

    void ClearPlayerIDs() { m_PlayerIDs.clear(); }
    void ReservePlayerIDs(size_t count) { m_PlayerIDs.reserve(count); }
    void AddPlayerID(unsigned int playerID) { m_PlayerIDs.push_back(playerID); }

private:
    std::vector<unsigned int> m_PlayerIDs;
};

// A conversation owns its lines and plays them in order.
class CGcsConversation
{
public:
    CGcsConversation() = default;
    virtual ~CGcsConversation();
    virtual void Start();
    // False cancels the conversation before it starts.
    virtual bool IsValid() = 0;
    // The line that has ended is deleted and the next one plays. The conversation is finished
    // when that one cannot play. False when the message belongs to no line.
    virtual bool OnMessage(pub::Controller::CommCompleteMessage const* done);
    virtual bool IsFinished();

    void AppendLine(CGcsLine* line) { m_Lines.insert(m_Lines.end(), 1, line); }

    std::vector<CGcsLine*> const& GetLines() const { return m_Lines; }

protected:
    std::vector<CGcsLine*> m_Lines;

private:
    bool m_Finished = false;

protected:
    // Takes ownership. A line that cannot play is deleted, and false is returned.
    bool AddLine(CGcsLine* line);
};

enum GcsFidgetKind
{
    GCS_FIDGET_SIMPLE = 0,            // one line
    GCS_FIDGET_FORMATION_STATUS = 1,   // the leader asks, the wingmen answer
    GCS_FIDGET_RUMOR = 2
};

// The event types, which are also the categories of IsGcsCommAllowed. Nothing uses
// GCS_EVENT_UNUSED_4.
enum GcsEventType
{
    GCS_EVENT_NONE = 0,
    GCS_EVENT_DOCK_HAIL = 1,            // a station hails a ship
    GCS_EVENT_DOCK_GRANTED = 2,
    GCS_EVENT_LAUNCH = 3,
    GCS_EVENT_UNUSED_4 = 4,
    GCS_EVENT_PLAYER_HAIL = 5,          // a player hails a ship
    GCS_EVENT_DAMAGED = 6,
    GCS_EVENT_KILLED = 7,
    GCS_EVENT_IN_SIGHTS = 8,
    GCS_EVENT_ENGAGE = 9,
    GCS_EVENT_COMBAT_OVER = 0xa,
    GCS_EVENT_NO_ENGAGE = 0xb,
    GCS_EVENT_HELP = 0xc,
    GCS_EVENT_DRIFT = 0xd,
    GCS_EVENT_FLEE = 0xe,
    GCS_EVENT_FRIENDLY_FIRE = 0xf,
    GCS_EVENT_LEADER_CHANGED = 0x10,    // a ship takes the lead
    GCS_EVENT_SCAN_ANNOUNCE = 0x11,     // this and the following: a patrol scans a ship
    GCS_EVENT_SCAN_NOTHING_FOUND = 0x12,
    GCS_EVENT_SCAN_CONTRABAND = 0x13,   // the order to drop the cargo
    GCS_EVENT_SCAN_JETTISONED = 0x14,
    GCS_EVENT_SCAN_RESPONSE = 0x15,     // the ship refuses
    GCS_EVENT_SCAN_HOSTILE = 0x16,
    GCS_EVENT_SCAN_UNUSED_17 = 0x17,    // not used
    GCS_EVENT_SCAN_LOOT_TAKEN = 0x18,
    GCS_EVENT_FIDGET = 0x19,            // idle talk near a player
};

class CGcsEvent
{
public:
    virtual GcsEventType GetType() const = 0;

    CSystemInfo* System = nullptr;
};

// The speaker comes first, then the listener.
class CGcsObjectEvent : public CGcsEvent
{
public:
    unsigned int Speaker = 0;
    unsigned int Listener = 0;
};

class CGcsDockHailEvent : public CGcsObjectEvent
{
public:
    GcsEventType GetType() const override;
};

// The answer of a dock or trade lane ring to a ship.
class CGcsDockGrantedEvent : public CGcsObjectEvent
{
public:
    GcsEventType GetType() const override;

    int DockIndex = -1;
    TerminalType DockType = TERM_NONE;
    DockHostResponse Response = DOCK_HOST_RESPONSE_NO_TERMINAL;
    // The ship asked before, so the request is not spoken again.
    bool WaitedInQueue = false;
};

// A ship leaves a terminal.
class CGcsLaunchEvent : public CGcsObjectEvent
{
public:
    GcsEventType GetType() const override;

    int DockIndex = 0;
    TerminalType DockType = TERM_NONE;
};

class CGcsPlayerObjectEvent : public CGcsEvent
{
public:
    GcsEventType GetType() const override;

    CContentPlayerState* Player = nullptr;  // whose ship hails
    CContentSpaceObj* Object = nullptr;     // the hailed object
};

// The events of combat. ObjectA is the ship that acts, ObjectB the other one; which one speaks
// depends on the type.
class CGcsCombatEvent : public CGcsEvent
{
public:
    GcsEventType GetType() const override;

    unsigned int ObjectA = 0;
    unsigned int ObjectB = 0;
    GcsEventType Type = GCS_EVENT_NONE;
};

// Health is the relative health of ObjectB.
class CGcsCombatDamageEvent : public CGcsCombatEvent
{
public:
    float Health = 0.0f;
};

class CGcsCombatOverEvent : public CGcsCombatEvent
{
public:
    pub::AI::CContentCallback::CSNType Reason = {};
};

class CGcsCombatNoEngageEvent : public CGcsCombatEvent
{
public:
    pub::AI::CContentCallback::CSNType Reason = {};
};

class CGcsCombatFleeEvent : public CGcsCombatEvent
{
public:
    pub::AI::CContentCallback::FleeReason Reason = {};
};

// The steps of a scan by a patrol (the patrol_path guide).
class CGcsScanEvent : public CGcsEvent
{
public:
    GcsEventType GetType() const override;

    GcsEventType Type = GCS_EVENT_NONE;
    unsigned int Speaker = 0;           // the patrol
    unsigned int Listener = 0;          // the scanned ship
    unsigned int LootTakerID = 0;       // the ship that took the loot
};

class CGcsFidgetEvent : public CGcsEvent
{
public:
    GcsEventType GetType() const override;

    CContentSpaceObj* Ship = nullptr;   // a formation leader or a single ship
    GcsFidgetKind Kind = GCS_FIDGET_SIMPLE;
};

// The end of a line, which Update reports when the delay has passed.
struct GcsDelayedMessage
{
    unsigned int SystemID;
    unsigned int Speaker;
    unsigned int Listener;
    unsigned int LastTextID;
    float Elapsed;                      // seconds
    float Delay;
};

// Sets g_GcsConversationManager before the members of the manager exist and clears it after
// they are gone.
class GcsConversationManagerInstance
{
public:
    GcsConversationManagerInstance();
    ~GcsConversationManagerInstance();
};

class CGcsConversationManager : public GcsConversationManagerInstance
{
public:
    CGcsConversationManager();
    ~CGcsConversationManager();

    // Reports the end of the line after *delay seconds. Used in multiplayer.
    virtual void QueueMessage(unsigned int const* systemID, unsigned int const* speaker,
                              unsigned int const* listener, unsigned int const* lastTextID,
                              float const* delay);

    // A line has ended: plays the next line of its conversation and deletes a finished
    // conversation.
    void OnMessage(pub::Controller::CommCompleteMessage const* done);
    // Sends the reports that are due. Does nothing in single player.
    void Update(float deltaTime);
    // The seconds of the first line for GCS_EVENT_KILLED, 1 for any other event, 0 when no
    // conversation starts.
    float QueueConversation(CGcsEvent const* event);
    // Starts a copy of the conversation. False when it cannot take place.
    bool Add(CRmConversationBase* conversation);

    void AppendDelayedMessage(GcsDelayedMessage const& entry) { m_DelayedMessages.insert(m_DelayedMessages.end(), 1, entry); }

private:
    bool m_Enabled = true;
    std::list<CGcsConversation*> m_Conversations;
    std::vector<GcsDelayedMessage> m_DelayedMessages;
};

extern CGcsConversationManager g_GcsConversations;
// Null while there is no manager.
extern CGcsConversationManager* g_GcsConversationManager;

enum GcsHandlerType
{
    GCS_HANDLER_DOCK_HAIL = 0,
    GCS_HANDLER_COMBAT = 1,
    GCS_HANDLER_FIDGET = 2
};

class CGcsHandler
{
public:
    virtual ~CGcsHandler() = default;
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms) = 0;
    virtual GcsHandlerType GetType() const = 0;
};

// A phantom around each station and capital ship with a voice. A SpacePop ship that enters it
// is hailed.
class CGcsDockHailHandler : public CGcsHandler
{
public:
    CGcsDockHailHandler() = default;
    ~CGcsDockHailHandler() override;
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    GcsHandlerType GetType() const override;

    // The ship is not hailed for delay seconds, by *phantom or, when that is null, by any
    // station.
    void SuppressHail(unsigned int const* ship, void* const* phantom, int delay);

    // For a ship that launches or appears near a station.
    static constexpr int LAUNCH_HAIL_SUPPRESS_SECONDS = 30;

    void OnSystemLoaded(unsigned int const* systemID);
    // *systemID 0 stands for every system.
    void OnSystemUnloaded(unsigned int const* systemID);

private:
    // System id -> phantom -> space object id of the solar.
    std::map<unsigned int, std::map<void*, unsigned int>> m_Phantoms;
    // Phantom (null for any) and ship.
    std::list<std::pair<void*, unsigned int>> m_RecentHails;
};

// Speaks for ships and stations in combat.
class CGcsCombatHandler : public CGcsHandler
{
public:
    // Sets the fuse time of a DeathFuseLitMessage to the length of the dying ship's line.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    GcsHandlerType GetType() const override;
};

// Squared range in which players hear the idle talk of a ship.
extern float g_GcsFidgetRangeSquared;

// Idle talk of NPC ships near players.
class CGcsFidgetHandler : public CGcsHandler
{
public:
    // On each heartbeat, by chance, for each player.
    void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    GcsHandlerType GetType() const override;
};

// Created at the first call; null for an unknown type. The handler set owns it.
CGcsHandler* __cdecl GetGcsHandler(GcsHandlerType type);

// Owns the handlers.
class CGcsHandlerSet
{
public:
    CGcsHandlerSet() = default;
    ~CGcsHandlerSet();
    // A player's hail is answered here; every handler gets the other messages.
    virtual void HandleMessage(pub::Controller::Message messageID, void const* parms);

    // Adds each handler once.
    void AddHandler(GcsHandlerType type);

private:
    std::vector<CGcsHandler*> m_Handlers;
};

extern CGcsHandlerSet g_GcsHandlers;

struct GcsRecentComm
{
    CSystemInfo* System;
    float Time;                         // game time in seconds
    Vector Position;                    // of the speaker, or without one of the listener
    unsigned int Speaker;
    unsigned int Listener;
};

// For the categories without their own interval.
void __cdecl SetGcsDefaultInterval(double interval);
// Seconds between two comms. The first value set for a category is kept.
void __cdecl SetGcsCategoryInterval(GcsEventType category, float interval);
// 0 to 1. The first value set for a category is kept.
void __cdecl SetGcsCategoryChance(GcsEventType category, float chance);
// Opens the category to speakers that are not SpacePop ships.
void __cdecl EnableGcsSpeakerCategory(GcsEventType category);
// Opens the category to listeners that are not SpacePop ships.
void __cdecl EnableGcsListenerCategory(GcsEventType category);

// Whether a comm of the category may be spoken now: npc_chatter, gcs_clamp, the speaker and
// listener, the interval and the chance.
bool __cdecl IsGcsCommAllowed(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                              unsigned int listener);
// Keeps the last ten comms per category.
void __cdecl RecordGcsComm(GcsEventType category, CSystemInfo* system, unsigned int speaker,
                           unsigned int listener);
