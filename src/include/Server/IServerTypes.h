// The records, enums and result codes of the IServer interface, for Server.dll, rpclocal.dll,
// freelancer.exe and Content.dll.
//
// Retail: Server.dll, the IServer interface.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

#include <cfloat>
#include <cstddef>
#include <cstring>
#include <list>
#include <vector>

// The buttons of pub::Player::PopUpDialog and the button that the player pressed (POP_UP_DIALOG).
// The scripts use YES, NO, LATER and CLOSE.
enum PopUpButton : unsigned int
{
    POP_UP_BUTTON_YES = 1,
    POP_UP_BUTTON_NO = 2,
    POP_UP_BUTTON_LATER = 4,
    POP_UP_BUTTON_CLOSE = 8    // the OK button of the client
};

// Why a trade has ended.
enum TradeEndReason : int
{
    TRADE_END_CANCELLED = 0,
    TRADE_END_COMPLETED = 1,
    TRADE_END_INVALID_REQUEST = 2,
    TRADE_END_VALIDATION_FAILED = 3,
    TRADE_END_INTERRUPTED = 4,
    TRADE_END_INSUFFICIENT_SPACE = 5,
    TRADE_END_PARTNER_BUSY = 6,
};

int const DEFAULT_GAME_SERVER_PORT = 14041;

// The argument of IServer::Startup.
#pragma pack(push, 1)
struct StartupInfo // retail: SStartupInfo
{
    // The module that exports GetClientInterface. rpclocal replaces it with its own path.
    char ModulePath[0x104];

    // The path of freelancer.ini.
    char INIPath[0x104];

    unsigned int MaxPlayers;

    // The DirectPlay port of the host; 0 leaves the choice to DirectPlay. The -P switch of
    // FLServer.
    unsigned int Port;

    // Players can damage each other. "Allow Players to Harm Other Players" in FLServer; always on
    // in single player.
    bool AllowPvp;

    // A login can create a new account. "Allow New Players" in FLServer; always on in single
    // player.
    bool AllowNewPlayers;

    unsigned char Pad_0x212[2];
};
#pragma pack(pop)

// The argument of IServer::Login.
#pragma pack(push, 1)
struct LoginInfo // retail: SLoginInfo
{
    // A received text is cut to the size of its array.
    wchar_t AccountName[40];
    // Never set and never read.
    unsigned char Field_0x50[0x50];
    // Only its length is known; the name is a guess.
    wchar_t Password[16];
    bool CreateFlag;            // create the account when it does not exist
};
#pragma pack(pop)

// The records below: a member with an unknown meaning is called Field_0x...

struct FireWeaponInfo // retail: XFireWeaponInfo
{
    FireWeaponInfo()
        : ObjectID(0)
    {
        TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
    }

    unsigned int ObjectID;
    Vector TargetPos;
    std::vector<unsigned short> Hardpoints;
};

struct ActivateEquipInfo // retail: XActivateEquip
{
    unsigned int ObjectID;
    unsigned short EquipID;
    bool Activate;
};

struct ActivateCruiseInfo // retail: XActivateCruise
{
    unsigned int ObjectID;
    bool Activate;
    bool DisruptCruise;
};

struct ActivateThrustersInfo // retail: XActivateThrusters
{
    unsigned int ObjectID;
    bool Activate;
};

struct SetTargetInfo // retail: XSetTarget
{
    unsigned int ObjectID;
    unsigned short SubObjID;        // can be SUBOBJ_ID_NONE
    unsigned int TargetObjectID;
    unsigned short TargetSubObjID;
};

struct TractorObjectsInfo // retail: XTractorObjects
{
    unsigned int ObjectID;
    unsigned short TractorEquipID;
    std::vector<unsigned int> TargetIDs;
};

struct GoTradelaneInfo // retail: XGoTradelane
{
    unsigned int ObjectID;        // must be the ship of the player
    unsigned int TradelaneRing1;
    unsigned int TradelaneRing2;
    // The ship starts in the middle of the first segment, without the entry effect for others.
    bool MidLane;
};

struct JettisonCargoInfo // retail: XJettisonCargo
{
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned int Count;
};

struct SPUseItem // retail: SSPUseItem
{
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

struct GFGoodBuyInfo // retail: SGFGoodBuyInfo
{
    unsigned int BaseID;
    unsigned int Field_0x04;   // 0 from the client
    unsigned int GoodID;
    unsigned int Count;
};
static_assert(sizeof(GFGoodBuyInfo) == 0x10, "SGFGoodBuyInfo sizeof 0x10");

struct GFGoodSellInfo // retail: SGFGoodSellInfo
{
    unsigned int BaseID;
    unsigned int GoodID;
    unsigned int Count;
};

// The server passes it on in GF_GOOD_VAPORIZED. The client never sends it.
struct GFGoodVaporizedInfo // retail: SGFGoodVaporizedInfo
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

struct SPObjUpdateInfo // retail: SSPObjUpdateInfo
{
    unsigned int ObjectID;
    Quaternion Orientation;
    Vector Position;
    double Timestamp;            // sent as a float
    float Throttle;
    unsigned char State;         // the state of the ship
};

struct SPMunitionCollisionInfo // retail: SSPMunitionCollisionInfo
{
    unsigned int ProjectileArchID;
    unsigned int AttackerID;       // the shooter
    unsigned int ObjectID;         // the object that was hit
    unsigned short SubObjID;
    Vector HitPos;
};

// A collision, reported by the client of one of the objects. The server damages the target.
struct SPObjCollisionInfo // retail: SSPObjCollisionInfo
{
    unsigned int SourceID;          // the reporting object
    unsigned short SourceSubObjID;
    unsigned int TargetID;          // the other object
    unsigned short TargetSubObjID;
    float Damage;
};

struct SPBadLandsObjCollisionInfo // retail: SSPBadLandsObjCollisionInfo
{
    // The killer of the object; the name is a guess.
    unsigned int BadLandsObjID;
    unsigned int ObjectID;      // the object to destroy
    unsigned short SubObjID;  // sent, but not read by the server
};

// The data of SetVisitedState and SendCommonSetVisitedState: this header and Count entries of 5
// bytes. The client sends a single visit, the server the whole visit map.
struct VisitedStateHeader
{
    int Count;                  // a negative count is refused
};
static_assert(sizeof(VisitedStateHeader) == 4, "visited-state header is 4 bytes");

#pragma pack(push, 1)
struct VisitedStateEntry
{
    unsigned int ID;            // the solar, zone, base, system or faction
    unsigned char VisitFlags;
};
#pragma pack(pop)
static_assert(sizeof(VisitedStateEntry) == 5, "visited-state entry is 5 bytes");

// The data of a best-path message: this header and Count points. The request is a
// BestPathRequest; the reply holds the points of the path.
struct BestPathHeader
{
    unsigned int ClientCookie;   // returned in the reply
    int Count;                   // the points that follow
    // Reply: there is no path. Request: 0.
    unsigned char NoPath;
    unsigned char Pad_0x09[3];
};
static_assert(sizeof(BestPathHeader) == 0x0c, "best-path header is 0x0c bytes");

struct BestPathPoint
{
    Vector Position;
    // Reply: the ring or jump object of the point. Request: 0.
    unsigned int ObjectID;
    unsigned int SystemID;
};
static_assert(sizeof(BestPathPoint) == 0x14, "best-path point is 0x14 bytes");

// The request: Count is 2.
struct BestPathRequest
{
    BestPathHeader Header;
    BestPathPoint From;
    BestPathPoint To;
};
static_assert(offsetof(BestPathRequest, From) == 0x0c, "BestPathRequest::From offset");
static_assert(offsetof(BestPathRequest, To) == 0x20, "BestPathRequest::To offset");
static_assert(sizeof(BestPathRequest) == 0x34, "best-path request is 0x34 bytes");

// The player statistics for the client's information sheet: this header, ShipKillCount entries of
// PlayerStatsShipKills, then ReputationCount entries of Reputation::Relation. The ids are the
// headings of the client in resources.dll.
struct PlayerStatsHeader
{
    // random (types 0 to 5) and scripted (type 7) missions; 0x64b "Total Missions:"
    int RandomMissionsCompleted;
    int RandomMissionsAborted;   // random missions; not shown
    int RandomMissionsFailed;    // random missions; not shown
    float TotalCashEarned;       // not shown
    float TotalTimePlayed;       // in seconds; 0x646 "Total Time:"
    int SystemsVisited;          // 0x647
    int BasesVisited;            // 0x648
    int HolesVisited;            // jump holes found; 0x649
    int ShipKillCount;           // entries of the first table
    int Rank;                    // 0x61d "Current Level:"
    int Worth;                   // cash and assets; 0x61e "Current Worth:"
    // 0x61f; 0x7fffffff at the highest level, 0 or less when the next level needs a mission
    int MoneyNeededToNextRank;
    int ReputationCount;         // entries of the second table
};
static_assert(offsetof(PlayerStatsHeader, ShipKillCount) == 0x20, "player-stats ShipKillCount offset");
static_assert(offsetof(PlayerStatsHeader, ReputationCount) == 0x30, "player-stats ReputationCount offset");
static_assert(sizeof(PlayerStatsHeader) == 0x34, "player-stats header is 0x34 bytes");

// The kills of one ship archetype. The table is sorted by the id.
struct PlayerStatsShipKills
{
    unsigned int ShipArchID;
    int Count;
};
static_assert(sizeof(PlayerStatsShipKills) == 8, "player-stats ship-kill entry is 8 bytes");

struct CollisionGroupDesc;

// The answer to a login, sent in FLPACKET_SERVER_LOGINRESPONSE.
enum LoginStatus : unsigned char
{
    LOGIN_BANNED = 0,
    LOGIN_ALREADY_LOGGED_IN = 1,  // the account is in use
    // The account does not exist or could not be created. The client then asks for it to be
    // created in single player.
    LOGIN_NO_ACCOUNT = 2,
    LOGIN_ACCEPTED = 3,
    // The folder of the account cannot be read, or single player has no usable character. The
    // client has no message for it.
    LOGIN_NO_CHARACTER = 6,
    LOGIN_ACCOUNT_LOCKED = 7,
};

// Why an object is invincible; the server keeps one entry for each reason. It is sent as one
// byte, and every byte value is accepted. A client can turn it on only for INVINCIBILITY_DOCKING
// (while the ship is in a dock queue) and INVINCIBILITY_CAMERA.
enum InvincibilityReason : int
{
    INVINCIBILITY_LAUNCH = 1,    // from the launch until LaunchComplete
    // While a ship docks or goes through a jump gate or hole.
    INVINCIBILITY_DOCKING = 2,
    INVINCIBILITY_SCRIPT = 3,    // pub::SpaceObj::SetInvincible
    INVINCIBILITY_FUSE = 4,      // a fuse
    INVINCIBILITY_CAMERA = 5,    // a camera scene of the client
};

enum class CommResult : int
{
    SUCCESS = 0,
    FAILED = 1,
    CANCELLED = 2,
    TIMEOUT = 3
};

enum class FLConnection : int // retail: EFLConnection
{
    NONE = 0,
    LOCAL = 1,
    REMOTE = 2
};

// The player has chosen a maneuver.
struct SetManeuverInfo // retail: XSetManeuver
{
    unsigned int ShipFrom;    // the ship of the player
    unsigned int ObjectID;    // the target
    unsigned int ManeuverID;
};

// The base of the packets (RPC/Packet.h; docs/re/rpclocal.md).
class CDAPacket;

class EquipDescList;
struct EquipDesc;

// The file name of a saved character, compared without regard to case. The copy is not limited: a
// text must be shorter than the buffer.
struct CharacterID // retail: CHARACTER_ID
{
    char Buffer[0x200];

    COMMON_API CharacterID();

    COMMON_API bool IsValid() const;  // retail: is_valid
    COMMON_API void Invalidate();  // retail: invalidate

    COMMON_API CharacterID const& operator=(CharacterID const& other);
};

static_assert(sizeof(CharacterID) == 0x200, "CharacterID must match the retail 512-byte buffer");

COMMON_API bool operator<(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator==(CharacterID const& lhs, CharacterID const& rhs);
COMMON_API bool operator!=(CharacterID const& lhs, CharacterID const& rhs);

// The choices for a new character. A received name is cut to the size of Name.
struct CreateCharacterInfo // retail: SCreateCharacterInfo
{
    wchar_t Name[24];
    // Ids of the tables in NewChar::g_TheDB:
    unsigned int FactionID;  // [Faction]
    unsigned int BaseID;  // the home base, `base` in [Faction]
    unsigned int PackageID;  // [Package]
    unsigned int PilotID;  // [Pilot]
};

// The statistics of the server since its start.
struct ServerStats
{
    unsigned int PlayerCount;           // active players now
    unsigned int LoginSuccessCount;     // accepted logins
    unsigned int LogoutCount;
    unsigned int LoginFailCount;        // refused logins
    // Ships of players destroyed in multiplayer.
    unsigned int PlayerDeathCount;
    unsigned int Field_0x14;            // 0
    unsigned int Field_0x18;            // 0
    unsigned int AbortMissionCount;
    unsigned int Field_0x20;            // 0
    unsigned int Field_0x24;            // 0
    unsigned int Field_0x28;            // 0
};

// The sender names no star system.
constexpr int NO_CHAT_SYSTEM_ID = -1;

// The part of a ChatID that holds the player id.
constexpr unsigned int CHAT_PLAYER_MASK = 0xffff;

// The ids of the chat channels. Player ids have 0 in the upper 16 bits.
namespace ChatAddress
{
    constexpr unsigned int CONSOLE = 0x00000000;
    constexpr unsigned int UNIVERSE = 0x00010000;
    constexpr unsigned int SYSTEM = 0x00010001;
    constexpr unsigned int LOCAL = 0x00010002;
    constexpr unsigned int GROUP = 0x00010003;
    constexpr unsigned int GROUP_CONTROL = 0x00010004;
}

// The ids of the chat styles, for the server, the dialogs of FLServer and the client.
namespace ChatStyle
{
    constexpr unsigned short UNIVERSE = 0xd681;
    constexpr unsigned short SYSTEM = 0xd801;
    constexpr unsigned short LOCAL = 0x1d9d;
    constexpr unsigned short GROUP = 0xba28;
    constexpr unsigned short PLAYER = 0x8283;
    constexpr unsigned short NOTICE = 0x3ea8;
}

// Who sends or receives a chat message: a player id in the low 16 bits or a channel of
// ChatAddress.
struct ChatID // retail: CHAT_ID
{
    unsigned int ID;

    ChatID() : ID(0) {}
    ChatID(unsigned int id) : ID(id) {}
    unsigned short GetPlayerID() const { return (unsigned short)ID; }
};

inline ChatID ChatIDForPlayer(unsigned int playerID)
{
    return ChatID(playerID & CHAT_PLAYER_MASK);
}
