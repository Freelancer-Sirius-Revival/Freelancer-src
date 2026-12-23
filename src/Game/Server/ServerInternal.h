// Functions and variables shared between the files of the server. The public headers are in
// src/include/Server.

#pragma once

#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/PlayerData.h"

#include <string>

struct PlayerData;
struct CEqObj;
class CSrvGameObject;
class RenderDisplayList;
class CRDLNode;
class IClient;
class IChatClient;

constexpr int ASCII_DELETE = 0x7f;

// FLChatServer.cpp
constexpr int DEFAULT_GROUP_MEMBERS = 8;
constexpr int CHAT_TEXT_CAPACITY = 1024;
constexpr unsigned int CHAT_ID_CONSOLE = ChatAddress::CONSOLE;
constexpr unsigned int CHAT_ID_UNIVERSE = ChatAddress::UNIVERSE;
constexpr unsigned short TEXT_STYLE_CHAT_UNIVERSE = ChatStyle::UNIVERSE;
// Decomp-only: whether text, a chat line after its '/', is one of Server_SubmitChat's commands.
bool Server_IsChatCommand(const wchar_t* text);
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node);

// A group message to a client.
struct GroupMsgPayload
{
    unsigned int MsgType;
    unsigned int Param;
};

// ObjectLookup.cpp
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID);

// PlayerDB.cpp
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID);
// Takes the player out of the player lists of all other clients.
void PlayerDB_RemoveFromPlayerLists(unsigned int sessionID);

// PubReputation.cpp. NO_VIBE_ID without a free id.
unsigned int Server_VibeID_Alloc();
// The room that Reputation::Vibe::Get needs for the relations, whose count is an unsigned char. A
// character file can name a group in several `house` lines, so there can be more relations than groups.
constexpr unsigned int VIBE_RELATION_CAPACITY = 256;

// PlayerDB.cpp
constexpr int ACCOUNT_NAME_FILE_CHARS = 1024;
constexpr int ACCESS_READ_WRITE = 6;
constexpr int INVALID_FIND_HANDLE = -1;
unsigned short AccountNameFileXorKey();
// For names in the log: control characters and line separators become '?', also those that appear
// when the character is narrowed to char. null gives an empty text.
std::wstring Server_LogName(wchar_t const* name);

// SrvMisc.cpp
namespace pub
{
namespace SpaceObj
{
void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                    SubObjectID::EquipIDMaker* idMaker,
                                    COwnerList<CargoDesc> const* cargo,
                                    EquipDescVector* out);
} // namespace SpaceObj
} // namespace pub

// Size of a line of the mission log.
constexpr unsigned int LOG_LINE_SIZE = 0x1000;

// IServerImpl.cpp
void Server_SaveSinglePlayerState(ISave* writer);

// IServerS.cpp: the ship lands on the base.
void Server_LandPlayer(unsigned int baseID, unsigned int sessionID);

// Dlls.cpp and PubMisc.cpp
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval);
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int timerID,
                                                 unsigned int userData, float timeout);
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid);
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName, void* parms,
                                     pub::Controller::Priority priority);
// The controller is destroyed in the next tick.
void Server_ControllerDestroy(unsigned int flid);

// Dlls.cpp
IClient* Server_LoadClientDll(const char* modulePath);
void Server_FreeClientDll();
IChatClient* Server_GetLoadedChatClientInterface();
IClient* Server_GetLoadedClientInterface();
void Server_LoadInitialDlls(const char* iniPath);
void Server_ControllerCleanup();
// Destroys the waiting controllers, then sends heartbeats.
void Server_UpdateControllers(float dt);
extern char g_DllPath[MAX_PATH]; // the path that pub::DLLLoadLibrary loads from

// ObjectLookup.cpp
void Server_PlayerSubsystemInit(bool allowPvp);
void Server_CleanupPhysics();
void Server_UpdateSpace(float dt);

// Space/StarSystem.cpp
void Server_StepSystems(float dt);

// PubMisc.cpp. Call it after Server_UpdateControllers.
void Server_ExpireTimers(float dt);

// IServerImpl.cpp
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...);
// Everything the server sends to clients goes through these.
extern IClient* g_ClientInterface;
extern IChatClient* g_ChatClientInterface;
extern char g_InitialWorldPath[MAX_PATH]; // [Freelancer] initial_world
// The time of the server is the sum of both, in seconds. A loaded game sets g_ServerTimeBase.
extern double g_ElapsedTimeAccum;
extern double g_ServerTimeBase;
extern ServerStats g_ServerStats;
// Reads [Time] and the feelings.
void Server_LoadSinglePlayerState(INIReader& reader);

// Space/IServerS.cpp
// Decomp-only: moves the ship of a player to position in systemID (0 is his own system). A null
// orientation keeps the present one. A move to another system is complete when the client reports
// the switch. false when the player has no ship in space, and for another system also when it
// does not exist, the ship is leaving through a dock or gate, or another move waits.
bool Server_MovePlayerShip(unsigned int playerID, Vector const& position, Matrix const* orientation,
                           unsigned int systemID = 0);
