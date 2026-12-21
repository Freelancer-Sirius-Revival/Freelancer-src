// Helpers that one Server.dll source file defines and another calls. Not part of Server.dll's
// public headers (src/include), which FLServer.exe also includes.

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

// IServerS.cpp and PlayerDB.cpp, control characters in weapon groups and logs.
constexpr int ASCII_DELETE = 0x7f;

// FLChatServer.cpp
constexpr int DEFAULT_GROUP_MEMBERS = 8;
constexpr int CHAT_TEXT_CAPACITY = 1024;
constexpr unsigned int CHAT_PLAYER_MASK = 0xffff;
constexpr unsigned int CHAT_ID_CONSOLE = 0;
constexpr unsigned int CHAT_ID_UNIVERSE = 0x00010000;
constexpr unsigned int CHAT_ID_GROUP = 0x00010003;
constexpr int NO_CHAT_SYSTEM_ID = -1;
constexpr unsigned short TEXT_STYLE_CHAT_UNIVERSE = 0xd681;
unsigned int MakeChatID(unsigned int id);
// Server.dll's own display-list append (shared with the cheat report).
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node);
// The group-control chat channel, 0x00010004, which CPlayerGroup's senders in
// PlayerGroup.cpp use too.
extern const unsigned int GROUP_CHAT_SOURCE_ID;

// The 8-byte block CPlayerGroup's group-control senders send through
// IChatClient::SendCommonChatMsg: the message type and its ushort argument zero-extended.
struct GroupMsgPayload
{
    unsigned int MsgType;
    unsigned int Param;
};

// ObjectLookup.cpp
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID);

// PlayerDB.cpp
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID);

// PubReputation.cpp: the vibe-ID bitmap allocator PlayerData::ApplySavedCharacter calls before
// Reputation::Vibe::Alloc.
void Server_VibeID_Alloc(unsigned int* outID);

// PlayerDB.cpp
constexpr int ACCOUNT_NAME_FILE_CHARS = 1024;
constexpr int ACCESS_READ_WRITE = 6;
constexpr int INVALID_FIND_HANDLE = -1;
unsigned short AccountNameFileXorKey();
// A name a client chose, for a log line: every character that is a control character or a
// line or paragraph separator, or that a (char) cast turns into a control character, becomes
// '?'. A null name gives the empty text.
std::wstring Server_LogName(wchar_t const* name);

// PlayerData.cpp and StarSystemObjects.cpp
constexpr int REMOVE_WHOLE_STACK = -1;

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

// Mission log checks in IServerS.cpp and serialization in CharacterFile.cpp
constexpr unsigned int LOG_LINE_SIZE = 0x1000;

// IServerImpl.cpp
void Server_SaveSinglePlayerState(ISave* writer);

// IServerS.cpp: lands the session's ship at baseID (IServerImpl::Dock, pub::Player::ForceLand).
void Server_LandPlayer(unsigned int baseID, unsigned int sessionID);

// The controller list (Dlls.cpp) and pub::SetTimer's body (PubMisc.cpp).
// Server_ControllerDispatch, pub::Controller::_SendMessage's dispatch
// core, is declared in Controller.h.
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval);
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int timerID,
                                                 unsigned int userData, float timeout);
// Whether a flid names a live or pending controller.
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid);
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName, void* parms,
                                     pub::Controller::Priority priority);
// Queues destruction for the next controller tick.
void Server_ControllerDestroy(unsigned int flid);

// Dlls.cpp supplies the client DLL and controller list used by
// IServerImpl::Startup, Shutdown and ElapseTime.
IClient* Server_LoadClientDll(const char* modulePath);
void Server_FreeClientDll();
IChatClient* Server_GetLoadedChatClientInterface();
IClient* Server_GetLoadedClientInterface();
void Server_LoadInitialDlls(const char* iniPath);
void Server_ControllerCleanup();
// Destroy pending controllers, then deliver periodic heartbeats.
void Server_UpdateControllers(float dt);
extern char g_DllPath[MAX_PATH]; // the path pub::DLLLoadLibrary loads from

// ObjectLookup.cpp
void Server_PlayerSubsystemInit(unsigned int maxPlayers, bool allowPvp);
void Server_CleanupPhysics();
void Server_UpdateSpace(float dt);

// Space/StarSystem.cpp
void Server_StepSystems(float dt);

// PubMisc.cpp
// Dispatches expired one-shot timers after controller heartbeats.
void Server_ExpireTimers(float dt);

// IServerImpl.cpp
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...);
// The IClient / IChatClient halves of rpclocal's Client object, set by IServerImpl::Startup:
// the interface the server talks back to the client through.
extern IClient* g_ClientInterface;
extern IChatClient* g_ChatClientInterface;
// The server clock: the running sum ElapseTime adds to and the base a loaded game sets.
extern double g_ElapsedTimeAccum;
extern double g_ServerTimeBase;
// The counter block IServerImpl::GetServerStats copies out.
extern ServerStats g_ServerStats;
// The single-player [Time] / feelings load.
void Server_LoadSinglePlayerState(INIReader& reader);

// Space/IServerS.cpp
// Decomp-only: moves the player's ship in space to position in the system systemID (0: its own
// system), with orientation or, when it is null, with the ship's own orientation; the client is
// told. A move to another system completes when the client reports the switch. False when the
// player has no ship in space, and for another system also when the system does not exist, the
// ship is leaving through a dock or gate or another such move waits.
bool Server_MovePlayerShip(unsigned int playerID, Vector const& position, Matrix const* orientation,
                           unsigned int systemID = 0);
