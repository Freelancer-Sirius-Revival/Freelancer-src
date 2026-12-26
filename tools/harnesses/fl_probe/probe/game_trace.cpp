// game_trace.cpp -- Game-event trace (Content.dll imports of Server.dll) and gameplay trace.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Game-event trace: IAT hooks on the Server.dll imports of Content.dll
// ---------------------------------------------------------------------------
//
// Content.dll is loaded by Server.dll when the first controller is created, after the probe
// attaches, so HookSwapBuffers calls InstallContentHooks every frame; it patches the IAT of
// each newly loaded Content.dll image. Every hooked call writes one JSONL event and counts it
// under its event name (and "<name>.<type>" for mission messages) for the wait_event step.
// The single-player server runs on the render thread, so the hooks and the step machine run
// on the same thread; the counters still go through g_Lock.

float g_ObjectivePosition[3] = {};
float g_DestinationPosition[3] = {};

std::string PositionText(const float position[3]) {
    char text[96];
    std::snprintf(text, sizeof(text), "%.0f, %.0f, %.0f", position[0], position[1], position[2]);
    return text;
}

namespace {

using FnControllerSendMessage = int(__cdecl*)(const unsigned int& controller, int message,
                                              const void* data);

using FnDisplayMissionMessage = int(__cdecl*)(const unsigned int& player, const void* fmtStr,
                                              int type, bool broadcast);

using FnSendComm = int(__cdecl*)(unsigned int sender, unsigned int target, unsigned int voice,
                                 const void* costume, unsigned int captionIds,
                                 unsigned int* textIds, int textCount,
                                 unsigned int permutationIds, float duration, bool interrupt);

using FnSubmitDirective = int(__cdecl*)(unsigned int ship, void* op);

using FnSetTimer = int(__cdecl*)(const unsigned int& controller, const void* timer, float timeout);

using FnSetMissionObjectives = int(__cdecl*)(const unsigned int& player, const unsigned int& mission,
                                             const unsigned int* objectives, unsigned int count,
                                             const void* title, int type, const void* description);

constexpr const char* kImportSetMissionObjectives =
    "?SetMissionObjectives@Player@pub@@YAHABI0PBUMissionObjective@12@IABUFmtStr@@W4RmMissionType@@2@Z";

constexpr const char* kImportControllerSendMessage =
    "?_SendMessage@Controller@pub@@YAHABIW4Message@12@PBX@Z";

constexpr const char* kImportDisplayMissionMessage =
    "?DisplayMissionMessage@Player@pub@@YAHABIABUFmtStr@@W4MissionMessageType@@_N@Z";

constexpr const char* kImportSendComm = "?SendComm@SpaceObj@pub@@YAHIIIPBUCostume@@IPBIHIM_N@Z";
// The name up to release 1.1 and in the original.
constexpr const char* kImportSendCommOld = "?SendComm@SpaceObj@pub@@YAHIIIPBUCostume@@IPAIHIM_N@Z";

constexpr const char* kImportSubmitDirective =
    "?SubmitDirective@AI@pub@@YA?AW4OpRtype@12@IPAVCBaseOp@12@@Z";

constexpr const char* kImportSetTimer = "?SetTimer@pub@@YAHABIABUTimerExpired@Controller@1@M@Z";

// pub::Controller::Message ids that Content.dll sends (src/include/Server/Controller.h).
constexpr int kMsgGuideNotFollowed = 0x1006;

constexpr int kMsgLeadObject = 0x1008;

constexpr int kMsgTetherObject = 0x1011;

constexpr int kMsgPlayerMissionChanged = 0x100b;

constexpr int kMsgNpcShipCreated = 0x1010;

// CContentNpcShip objects announced by NPC_SHIP_CREATED, sampled by trace_positions (at most 16).
std::vector<uintptr_t> g_NpcShipObjects;

FnControllerSendMessage g_OrigControllerSendMessage = nullptr;

FnDisplayMissionMessage g_OrigDisplayMissionMessage = nullptr;

FnSendComm g_OrigSendComm = nullptr;

FnSubmitDirective g_OrigSubmitDirective = nullptr;

FnSetTimer g_OrigSetTimer = nullptr;

FnSetMissionObjectives g_OrigSetMissionObjectives = nullptr;

HMODULE g_ContentModule = nullptr;

// The Server.dll of the g_Orig* addresses above.
HMODULE g_HookedServer = nullptr;

std::map<std::string, int> g_GameEventCounts;

const char* ControllerMessageName(int message) {
    switch (message) {
    case 0x1000: return "mission_start";
    case 0x1001: return "combat_state";
    case 0x1002: return "combat_drift";
    case 0x1003: return "npc_turned_hostile";
    case 0x1004: return "flee_request";
    case 0x1005: return "damage_reputation";
    case kMsgGuideNotFollowed: return "guide_not_followed";
    case 0x1007: return "jumpgate_act";
    case kMsgLeadObject: return "lead_object";
    case 0x1009: return "formation_leader_changed";
    case 0x100a: return "npc_system_exit";
    case kMsgPlayerMissionChanged: return "player_mission_changed";
    case 0x100c: return "encounter_launched";
    case 0x100d: return "rumor_heard";
    case 0x100e: return "ship_in_sights";
    case 0x100f: return "npc_system_enter";
    case kMsgNpcShipCreated: return "npc_ship_created";
    case kMsgTetherObject: return "tether_object";
    default: return "controller_message";
    }
}

const char* MissionMessageTypeName(int type) {
    switch (type) {
    case 0: return "failure";
    case 1: return "success";
    case 2: return "random_failure";
    case 3: return "random_success";
    case 5: return "ship_lost";
    case 7: return "objective";
    case 8: return "history";
    case 9: return "objective_history";
    case 10: return "prune_history";
    default: return "other";
    }
}

// The decomp's GuideNotFollowedMessage has no NoFail word (ship, fail text) and its
// TetherObjectMessage no TetherReleased byte; the original's carry both, always 0. The decomp's
// server.dll is recognised by an export name only it has.
bool DecompControllerMessages() {
    static int s_Decomp = -1;
    if (s_Decomp < 0) {
        HMODULE server = GetModuleHandleA("server.dll");
        if (!server) {
            return false;
        }
        s_Decomp = FindExport(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCCargoEnumerator@2@@Z") != nullptr
                       ? 1
                       : 0;
    }
    return s_Decomp == 1;
}

int __cdecl HookControllerSendMessage(const unsigned int& controller, int message,
                                      const void* data) {
    const char* name = ControllerMessageName(message);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"%s\",\"frame\":%d,\"controller\":%u,\"msg\":\"0x%x\"", name,
                            g_TotalFrames, controller, static_cast<unsigned int>(message));
    unsigned int words[5] = {};
    int leadProgress = -1;
    const bool decompMessages = DecompControllerMessages();
    if (message == kMsgGuideNotFollowed && decompMessages && ReadDwordsGuarded(data, words, 2)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"fail_text_id\":%u,\"fail_text_id_hex\":\"0x%08x\"",
                             words[0], words[1], words[1]);
    } else if (message == kMsgGuideNotFollowed && ReadDwordsGuarded(data, words, 3)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"no_fail\":%u,\"fail_text_id\":%u,\"fail_text_id_hex\":\"0x%08x\"",
                             words[0], words[1], words[2], words[2]);
    } else if (message == kMsgLeadObject && ReadDwordsGuarded(data, words, 4)) {
        float value = 0.0f;
        std::memcpy(&value, &words[3], sizeof(value));
        leadProgress = static_cast<int>(words[2]);
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"progress\":%u,\"value\":%.3f", words[0],
                             words[1], words[2], value);
    } else if (message == kMsgTetherObject && decompMessages && ReadDwordsGuarded(data, words, 3)) {
        len += std::snprintf(msg + len, sizeof(msg) - len, ",\"ship_id\":%u,\"watched_id\":%u",
                             words[0], words[1]);
    } else if (message == kMsgTetherObject && ReadDwordsGuarded(data, words, 4)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"ship_id\":%u,\"watched_id\":%u,\"released\":%u", words[0], words[1],
                             words[3] & 0xFFu);
    } else if (message == kMsgNpcShipCreated && ReadDwordsGuarded(data, words, 1)) {
        // Payload: CContentNpcShip* (src/Game/Content/Universe/SystemInfo.cpp).
        unsigned int shipId = 0;
        ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(words[0]) + 4),
                          &shipId, 1);
        if (g_NpcShipObjects.size() < 16) {
            g_NpcShipObjects.push_back(static_cast<uintptr_t>(words[0]));
        }
        if (shipId != 0 && g_NpcCreations.size() < 20000) {
            NpcCreation created;
            created.id = shipId;
            created.ms = ProbeClockMs();
            g_NpcCreations.push_back(created);
        }
        len += std::snprintf(msg + len, sizeof(msg) - len, ",\"ship_id\":%u", shipId);
    } else if (message == kMsgPlayerMissionChanged && ReadDwordsGuarded(data, words, 2)) {
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"mission_controller\":%u,\"player_id\":%u", words[0], words[1]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent(name);
    // A lead_object report is also counted under its progress (pub::AI LEAD_*, e.g.
    // lead_object.progress_2 for LEAD_GOTO_FLAT).
    if (leadProgress >= 0) {
        CountGameEvent(std::string(name) + ".progress_" + std::to_string(leadProgress));
    }
    return g_OrigControllerSendMessage(controller, message, data);
}

int __cdecl HookDisplayMissionMessage(const unsigned int& player, const void* fmtStr, int type,
                                      bool broadcast) {
    // FmtStr: +0x00 head of the value list, +0x04 mad-lib id (src/include/Common/FmtStr.h).
    unsigned int words[2] = {};
    const bool haveText = ReadDwordsGuarded(fmtStr, words, 2);
    const char* typeName = MissionMessageTypeName(type);
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"mission_message\",\"frame\":%d,\"player_id\":%u,\"type\":\"%s\",\"type_id\":%d,\"text_id\":%u,\"text_id_hex\":\"0x%08x\",\"has_values\":%s,\"broadcast\":%s",
                  g_TotalFrames, player, typeName, type, haveText ? words[1] : 0u,
                  haveText ? words[1] : 0u, (haveText && words[0] != 0) ? "true" : "false",
                  broadcast ? "true" : "false");
    WriteGameEvent(msg);
    CountGameEvent("mission_message");
    CountGameEvent(std::string("mission_message.") + typeName);
    return g_OrigDisplayMissionMessage(player, fmtStr, type, broadcast);
}

// MissionObjective (src/include/Server/Pub.h): Type, then a FmtStr (head of the value list, mad-lib
// id, 14 bytes of counters). FmtStr::Val: next, value, tag.
constexpr unsigned int kObjectiveWords = 7;

// The position of the first nav marker in the text of an objective.
bool ReadObjectivePosition(const unsigned int* objective, float position[3]) {
    unsigned int value[3] = {objective[1]};
    while (value[0] != 0 &&
           ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(value[0])), value, 3)) {
        unsigned int marker[5] = {};  // system, name, position
        if ((value[2] & 0xFFFFu) == 0x4E &&
            ReadDwordsGuarded(reinterpret_cast<const void*>(static_cast<uintptr_t>(value[1])), marker, 5)) {
            std::memcpy(position, marker + 2, 3 * sizeof(float));
            return true;
        }
    }
    return false;
}

// The objectives that Content sends to a player: the first with its type, text id and position,
// and the last position of the list. Counted as `mission_objectives`.
int __cdecl HookSetMissionObjectives(const unsigned int& player, const unsigned int& mission,
                                     const unsigned int* objectives, unsigned int count, const void* title,
                                     int type, const void* description) {
    std::string body;
    for (unsigned int i = 0; i < count && i < 32; ++i) {
        unsigned int objective[kObjectiveWords] = {};
        if (!ReadDwordsGuarded(objectives + i * kObjectiveWords, objective, kObjectiveWords)) {
            break;
        }
        char text[128];
        if (i == 0) {
            std::snprintf(text, sizeof(text), ",\"type\":%u,\"text_id\":%u,\"text_id_hex\":\"0x%08x\"", objective[0],
                          objective[2], objective[2]);
            body = text;
        }
        if (!ReadObjectivePosition(objective, g_DestinationPosition)) {
            continue;
        }
        if (i == 0) {
            std::memcpy(g_ObjectivePosition, g_DestinationPosition, sizeof(g_ObjectivePosition));
            body += ",\"position\":\"" + PositionText(g_ObjectivePosition) + "\"";
        }
    }
    if (count > 0) {
        body += ",\"destination\":\"" + PositionText(g_DestinationPosition) + "\"";
    }
    char msg[128];
    std::snprintf(msg, sizeof(msg), "\"event\":\"mission_objectives\",\"frame\":%d,\"player_id\":%u,\"count\":%u",
                  g_TotalFrames, player, count);
    WriteGameEvent(msg + body);
    CountGameEvent("mission_objectives");
    return g_OrigSetMissionObjectives(player, mission, objectives, count, title, type, description);
}

int __cdecl HookSendComm(unsigned int sender, unsigned int target, unsigned int voice,
                         const void* costume, unsigned int captionIds, unsigned int* textIds,
                         int textCount, unsigned int permutationIds, float duration,
                         bool interrupt) {
    unsigned int firstLine = 0;
    if (textCount > 0) {
        ReadDwordsGuarded(textIds, &firstLine, 1);
    }
    std::string lineIds;
    for (int i = 0; i < textCount && i < 32; ++i) {
        unsigned int line = 0;
        char hex[16] = {};
        if (ReadDwordsGuarded(textIds + i, &line, 1)) {
            std::snprintf(hex, sizeof(hex), "%s0x%08x", lineIds.empty() ? "" : " ", line);
        }
        lineIds += hex;
    }
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"send_comm\",\"frame\":%d,\"sender\":%u,\"target\":%u,\"voice\":%u,\"line_count\":%d,\"first_line\":%u,\"first_line_hex\":\"0x%08x\",\"duration\":%.2f",
                  g_TotalFrames, sender, target, voice, textCount, firstLine, firstLine, duration);
    WriteGameEvent(std::string(msg) + ",\"line_ids\":\"" + lineIds + "\"");
    CountGameEvent("send_comm");
    return g_OrigSendComm(sender, target, voice, costume, captionIds, textIds, textCount,
                          permutationIds, duration, interrupt);
}

// Ships that got a directive, sampled by the trace_positions option (at most 16).
std::vector<unsigned int> g_TracedShips;

// The directives of OpType (src/include/Common/PubTypes.h), from 3 on.
const char* DirectiveName(unsigned int opType) {
    constexpr const char* kNames[] = {
        "goto", "follow", "trail", "strafe", "face", "ram", "tractor_beam", "evade", "drastic_evade", "delay",
        "dock", "launch", "instant_tradelane", "formation", "guide", "wait_for_ship", "wait_for_player_maneuver",
        "idle", "cancel"};
    return opType >= 3 && opType - 3 < std::size(kNames) ? kNames[opType - 3] : "other";
}

int __cdecl HookSubmitDirective(unsigned int ship, void* op) {
    if (g_TracedShips.size() < 16 &&
        std::find(g_TracedShips.begin(), g_TracedShips.end(), ship) == g_TracedShips.end()) {
        g_TracedShips.push_back(ship);
    }
    // CBaseOp: +0x04 OpType, +0x08 priority (src/include/Common/DirectiveOps.h).
    unsigned int words[3] = {};
    const bool haveOp = ReadDwordsGuarded(op, words, 3);
    // CDirectiveGotoOp (op type 3): +0x0C kind, +0x10 destination, +0x54 max speed,
    // +0x5C tether object, +0x60 / +0x64 tether near / far range.
    unsigned int gotoWords[0x68 / 4] = {};
    const bool haveGoto = haveOp && words[1] == 3 && ReadDwordsGuarded(op, gotoWords, 0x68 / 4);
    // InstantTradelane carries the first two rings and the spawn offset in metres.
    // Keep the historical exit_ring and lane_speed_* keys for saved traces.
    unsigned int laneWords[6] = {};
    const bool haveLane = haveOp && words[1] == 15 && ReadDwordsGuarded(op, laneWords, 6);
    const int result = g_OrigSubmitDirective(ship, op);
    const std::string kind = DirectiveName(haveOp ? words[1] : ~0u);
    char msg[512];
    int len = std::snprintf(msg, sizeof(msg),
                            "\"event\":\"submit_directive\",\"kind\":\"%s\",\"frame\":%d,\"ship_id\":%u,\"op_type\":%d,\"priority\":%u,\"result\":%d",
                            kind.c_str(), g_TotalFrames, ship, haveOp ? static_cast<int>(words[1]) : -1,
                            haveOp ? words[2] : 0u, result);
    if (haveGoto) {
        float f[0x68 / 4];
        std::memcpy(f, gotoWords, sizeof(f));
        if (result == 1 && gotoWords[3] == 1) {  // OP_R_TYPE_ACCEPTED, GOTO_KIND_POINT
            RecordNpcGoto(ship, f + 4);
        }
        len += std::snprintf(msg + len, sizeof(msg) - len,
                             ",\"goto_kind\":%d,\"dest\":[%.0f,%.0f,%.0f],\"max_speed\":%.1f,\"tether_object\":%u,\"tether_near\":%.0f,\"tether_far\":%.0f",
                             static_cast<int>(gotoWords[3]), f[4], f[5], f[6], f[0x54 / 4],
                             gotoWords[0x5C / 4], f[0x60 / 4], f[0x64 / 4]);
    }
    (void)len;
    WriteGameEvent(msg);
    CountGameEvent("submit_directive");
    CountGameEvent("submit_directive." + kind);
    // A launch takes many frames. Another order in the same frame replaces it.
    static std::map<unsigned int, int> s_LaunchFrames;
    if (kind == "launch") {
        s_LaunchFrames[ship] = g_TotalFrames;
    } else if (kind != "cancel" && s_LaunchFrames.count(ship) != 0) {
        const int launchFrames = g_TotalFrames - s_LaunchFrames[ship];
        s_LaunchFrames.erase(ship);
        char launchMsg[160];
        std::snprintf(launchMsg, sizeof(launchMsg),
                      "\"event\":\"after_launch\",\"kind\":\"%s\",\"frame\":%d,\"ship_id\":%u,\"launch_frames\":%d",
                      kind.c_str(), g_TotalFrames, ship, launchFrames);
        WriteGameEvent(launchMsg);
        CountGameEvent("after_launch");
    }
    if (haveLane) {
        char laneMsg[384];
        std::snprintf(laneMsg, sizeof(laneMsg),
                      "\"event\":\"instant_tradelane\",\"frame\":%d,\"ship_id\":%u,\"lane_id\":%u,\"exit_ring\":%u,\"lane_speed_bits\":%u,\"lane_speed_hex\":\"0x%08x\",\"result\":%d",
                      g_TotalFrames, ship, laneWords[3], laneWords[4], laneWords[5], laneWords[5],
                      result);
        WriteGameEvent(laneMsg);
        CountGameEvent("instant_tradelane");
    }
    return result;
}

int __cdecl HookSetTimer(const unsigned int& controller, const void* timer, float timeout) {
    // pub::Controller::TimerExpired: +0x00 timer id, +0x04 user data.
    unsigned int words[2] = {};
    ReadDwordsGuarded(timer, words, 2);
    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"user_data\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], words[1], timeout);
    WriteLogLine(msg);
    // The user data is often a heap address, which differs between runs: not in the trace.
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"set_timer\",\"frame\":%d,\"controller\":%u,\"timer_id\":%u,\"timeout\":%.2f",
                  g_TotalFrames, controller, words[0], timeout);
    WriteTraceLine(msg);
    CountGameEvent("set_timer");
    return g_OrigSetTimer(controller, timer, timeout);
}

void ResolveNpcCommOffsetsFromPdb(HMODULE content);

// trace_positions: every interval a `positions` event with the player's ship (player id 1, the
// single-player client) and every ship that got a directive, read through Server.dll's
// pub::Player::GetShip and pub::SpaceObj::GetLocation.
using FnPlayerGetShip = int(__cdecl*)(const unsigned int& player, unsigned int& ship);

ULONGLONG g_LastPositionSampleMs = 0;

void ResolveNpcCommOffsetsFromPdb(HMODULE content) {
    // DbgHelp accepts any unique value as the handle when no process is read.
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F1F));
    long muted = -1;
    long lines = -1;
    const std::string exeDir = GetExeDir();
    if (SymInitialize(symHandle, exeDir.c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(content, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), content, &info, sizeof(info));
        const DWORD64 base =
            SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                            static_cast<DWORD64>(reinterpret_cast<uintptr_t>(content)),
                            info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
            auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
            sym->SizeOfStruct = sizeof(SYMBOL_INFO);
            sym->MaxNameLen = 255;
            if (SymGetTypeFromName(symHandle, base, "CContentNpcShip", sym)) {
                muted = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommMuted", 0);
                lines = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_CommLinesLeft", 0);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    if (muted >= 0 && lines >= 0) {
        g_Config.npcCommMutedOffset = static_cast<uint32_t>(muted);
        g_Config.npcCommLinesOffset = static_cast<uint32_t>(lines);
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"npc_comm_offsets\",\"source\":\"pdb\",\"ok\":%s,\"muted\":\"0x%lx\",\"lines_left\":\"0x%lx\"",
                  (muted >= 0 && lines >= 0) ? "true" : "false", static_cast<unsigned long>(muted),
                  static_cast<unsigned long>(lines));
    WriteLogLine(msg);
}

bool g_GameCursorResolved = false;

// Reuse the loaded executable symbols for all cursor coordinates and sensitivity inputs.
template<class T>
T* CursorGlobal(HANDLE symbols, DWORD64 base, const char* name) {
    PdbGlobalSearch field = {name, 0};
    const std::string mask = std::string("*") + name;
    SymEnumSymbols(symbols, base, mask.c_str(), FindPdbGlobal, &field);
    return reinterpret_cast<T*>(static_cast<uintptr_t>(field.address));
}

}  // namespace

std::vector<NpcCreation> g_NpcCreations;

void CountGameEvent(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    ++g_GameEventCounts[name];
    LeaveCriticalSection(&g_Lock);
}

void ForgetGameEvents(const std::string& prefix) {
    EnterCriticalSection(&g_Lock);
    auto it = g_GameEventCounts.lower_bound(prefix);
    while (it != g_GameEventCounts.end() && it->first.compare(0, prefix.size(), prefix) == 0) {
        it = g_GameEventCounts.erase(it);
    }
    LeaveCriticalSection(&g_Lock);
}

int GetGameEventCount(const std::string& name) {
    EnterCriticalSection(&g_Lock);
    const auto it = g_GameEventCounts.find(name);
    const int count = (it == g_GameEventCounts.end()) ? 0 : it->second;
    LeaveCriticalSection(&g_Lock);
    return count;
}

// Copies count dwords from src; false when src is null or the read faults.
bool ReadDwordsGuarded(const void* src, unsigned int* out, int count) {
    if (!src) {
        return false;
    }
    __try {
        std::memcpy(out, src, static_cast<size_t>(count) * sizeof(unsigned int));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

void InstallContentHooks() {
    HMODULE content = GetModuleHandleA("content.dll");
    if (!content) {
        return;
    }
    // PatchModuleIat keeps an original address it already has.
    HMODULE server = GetModuleHandleA("server.dll");
    const bool newServer = (server != g_HookedServer);
    if (newServer) {
        g_HookedServer = server;
        g_OrigControllerSendMessage = nullptr;
        g_OrigDisplayMissionMessage = nullptr;
        g_OrigSetMissionObjectives = nullptr;
        g_OrigSendComm = nullptr;
        g_OrigSubmitDirective = nullptr;
        g_OrigSetTimer = nullptr;
    }
    const bool newImage = (content != g_ContentModule) || newServer;
    const bool sendMessage = PatchModuleIat(
        content, "Server.dll", kImportControllerSendMessage,
        reinterpret_cast<void*>(&HookControllerSendMessage),
        reinterpret_cast<void**>(&g_OrigControllerSendMessage));
    const bool displayMessage = PatchModuleIat(
        content, "Server.dll", kImportDisplayMissionMessage,
        reinterpret_cast<void*>(&HookDisplayMissionMessage),
        reinterpret_cast<void**>(&g_OrigDisplayMissionMessage));
    const bool objectives = PatchModuleIat(
        content, "Server.dll", kImportSetMissionObjectives,
        reinterpret_cast<void*>(&HookSetMissionObjectives),
        reinterpret_cast<void**>(&g_OrigSetMissionObjectives));
    const bool sendComm = PatchModuleIat(content, "Server.dll", kImportSendComm,
                                         reinterpret_cast<void*>(&HookSendComm),
                                         reinterpret_cast<void**>(&g_OrigSendComm)) ||
                          PatchModuleIat(content, "Server.dll", kImportSendCommOld,
                                         reinterpret_cast<void*>(&HookSendComm),
                                         reinterpret_cast<void**>(&g_OrigSendComm));
    const bool submitDirective = PatchModuleIat(
        content, "Server.dll", kImportSubmitDirective,
        reinterpret_cast<void*>(&HookSubmitDirective),
        reinterpret_cast<void**>(&g_OrigSubmitDirective));
    const bool setTimer = PatchModuleIat(content, "Server.dll", kImportSetTimer,
                                         reinterpret_cast<void*>(&HookSetTimer),
                                         reinterpret_cast<void**>(&g_OrigSetTimer));
    if (!newImage) {
        return;
    }
    g_ContentModule = content;
    char msg[384];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"content_hooks\",\"frame\":%d,\"base\":\"0x%p\",\"send_message\":%s,\"display_mission_message\":%s,\"mission_objectives\":%s,\"send_comm\":%s,\"submit_directive\":%s,\"set_timer\":%s",
                  g_TotalFrames, static_cast<void*>(content), sendMessage ? "true" : "false",
                  displayMessage ? "true" : "false", objectives ? "true" : "false", sendComm ? "true" : "false",
                  submitDirective ? "true" : "false", setTimer ? "true" : "false");
    WriteLogLine(msg);
    if (g_Config.npcCommOffsetsFromPdb) {
        ResolveNpcCommOffsetsFromPdb(content);
    }
    SceneOnContentLoaded(content);
}

void MaybeTracePositions() {
    if (g_Config.tracePositionsSec <= 0.0) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    if (now - g_LastPositionSampleMs < static_cast<ULONGLONG>(g_Config.tracePositionsSec * 1000.0)) {
        return;
    }
    g_LastPositionSampleMs = now;
    HMODULE server = GetModuleHandleA("server.dll");
    if (!server) {
        return;
    }
    const auto getShip = reinterpret_cast<FnPlayerGetShip>(
        FindExport(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    const auto getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        FindExport(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    if (!getShip || !getLocation) {
        return;
    }
    std::vector<unsigned int> ids;
    unsigned int playerShip = 0;
    const unsigned int playerId = 1;
    if (getShip(playerId, playerShip) == 0 && playerShip != 0) {
        ids.push_back(playerShip);
    }
    for (unsigned int id : g_TracedShips) {
        if (id != playerShip) {
            ids.push_back(id);
        }
    }
    if (ids.empty()) {
        return;
    }
    std::string body = "\"event\":\"positions\",\"frame\":" + std::to_string(g_TotalFrames) +
                       ",\"player_ship\":" + std::to_string(playerShip) + ",\"objects\":[";
    bool first = true;
    for (unsigned int id : ids) {
        float position[3] = {};
        float orientation[9] = {};
        if (getLocation(id, position, orientation) != 0) {
            continue;
        }
        char item[128];
        std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"pos\":[%.0f,%.0f,%.0f]}", first ? "" : ",",
                      id, position[0], position[1], position[2]);
        body += item;
        first = false;
    }
    body += "]";
    // CContentNpcShip (src/Game/Content/NPCs/ContentNpcShip.h): +0x04 SpaceObjID; the comm
    // fields at the offsets the scenario gives for the staged build.
    if (g_Config.npcCommLinesOffset != 0) {
        body += ",\"npc_comm\":[";
        first = true;
        for (uintptr_t object : g_NpcShipObjects) {
            unsigned int id = 0;
            unsigned int mutedWord = 0;
            unsigned int linesLeft = 0;
            if (!ReadDwordsGuarded(reinterpret_cast<const void*>(object + 4), &id, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset),
                                   &mutedWord, 1) ||
                !ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommLinesOffset),
                                   &linesLeft, 1)) {
                continue;
            }
            char item[128];
            std::snprintf(item, sizeof(item), "%s{\"id\":%u,\"muted\":%u,\"lines_left\":%d}",
                          first ? "" : ",", id, mutedWord & 0xFFu, static_cast<int>(linesLeft));
            body += item;
            first = false;
        }
        body += "]";
    }
    WriteGameEvent(body);
}

// Whether any NPC ship traced by trace_npc_comm has its comm muted; false when none is traced.
bool ReadNpcCommMuted(bool& anyMuted) {
    anyMuted = false;
    if (g_Config.npcCommMutedOffset == 0 || g_NpcShipObjects.empty()) {
        return false;
    }
    bool read = false;
    for (uintptr_t object : g_NpcShipObjects) {
        unsigned int mutedWord = 0;
        if (ReadDwordsGuarded(reinterpret_cast<const void*>(object + g_Config.npcCommMutedOffset), &mutedWord, 1)) {
            read = true;
            anyMuted = anyMuted || (mutedWord & 0xFFu) != 0;
        }
    }
    return read;
}

long PdbMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member,
                     int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                return static_cast<long>(offset);
            }
        } else if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberOffset(symHandle, modBase, baseType, member, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

// The offset of a direct base class (by its name) within a type; -1 when it has none of that name.
long PdbBaseClassOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag != kSymTagBaseClass) {
            continue;
        }
        ULONG baseType = 0;
        DWORD baseOffset = 0;
        WCHAR* name = nullptr;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset) ||
            !SymGetTypeInfo(symHandle, modBase, baseType, TI_GET_SYMNAME, &name) || name == nullptr) {
            continue;
        }
        const bool match = std::wcscmp(name, baseName) == 0;
        LocalFree(name);
        if (match) {
            return static_cast<long>(baseOffset);
        }
    }
    return -1;
}

// The game's own cursor (s_CursorX / s_CursorY in freelancer.exe, Client/Common/Mouse.cpp) is
// the sum of the DirectInput mouse deltas times the mouse speed, so the virtual DirectInput
// mouse cannot place it at an absolute point. The probe writes the two globals instead; their
// addresses come from the staged freelancer.pdb.
const float* g_GameMouseSpeed = nullptr;
const double* g_GameMouseAxisScale = nullptr;
const unsigned* g_GameSurfaceWidth = nullptr;
int* g_GameCursorX = nullptr;
int* g_GameCursorY = nullptr;

BOOL CALLBACK FindPdbGlobal(PSYMBOL_INFO sym, ULONG /*size*/, PVOID context) {
    auto* search = static_cast<PdbGlobalSearch*>(context);
    const size_t nameLen = std::strlen(search->name);
    const size_t symLen = std::strlen(sym->Name);
    if (symLen < nameLen || std::strcmp(sym->Name + symLen - nameLen, search->name) != 0) {
        return TRUE;
    }
    if (symLen > nameLen && sym->Name[symLen - nameLen - 1] != ':') {
        return TRUE;
    }
    search->address = sym->Address;
    search->typeIndex = sym->TypeIndex;
    return FALSE;
}

// MouseFrameUpdate queues a move only for a whole pixel. WM_MOUSEMOVE resets
// fractional motion, so repeated one-count nudges can leave the pick ray unchanged.
LONG MouseMoveCounts() {
    if (!g_GameMouseSpeed || !g_GameMouseAxisScale || !g_GameSurfaceWidth) {
        return 1;
    }
    const double pixelsPerCount = *g_GameSurfaceWidth * *g_GameMouseAxisScale * *g_GameMouseSpeed;
    if (!(pixelsPerCount > 0.0 && pixelsPerCount < 1.0)) {
        return 1;
    }
    return static_cast<LONG>((std::min)(std::ceil(1.0 / pixelsPerCount), static_cast<double>(LONG_MAX)));
}

void ResolveGameCursor() {
    if (g_GameCursorResolved) {
        return;
    }
    g_GameCursorResolved = true;
    if (g_OriginalClient) {
        ResolveOriginalCursor();
        return;
    }
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F2F));
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(exe, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            g_GameMouseSpeed = CursorGlobal<const float>(symHandle, base, "s_MouseSpeed");
            g_GameMouseAxisScale = CursorGlobal<const double>(symHandle, base, "s_MouseAxisScale");
            g_GameSurfaceWidth = CursorGlobal<const unsigned>(symHandle, base, "g_RenderSurfaceWidth");
            int* cursorX = CursorGlobal<int>(symHandle, base, "s_CursorX");
            int* cursorY = CursorGlobal<int>(symHandle, base, "s_CursorY");
            if (cursorX && cursorY) {
                g_GameCursorX = cursorX;
                g_GameCursorY = cursorY;
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"game_cursor\",\"source\":\"pdb\",\"ok\":%s",
                  g_GameCursorX != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// Gameplay trace (trace = true)
// ---------------------------------------------------------------------------
//
// Every frame, through Server.dll exports only (no member offsets): the player's ship, system
// and base (`player` on change), money (`money`), cargo (`cargo`), the ships of the player's
// system (`spawn` / `despawn`) and their targets (`target`). Every trace_interval game seconds
// a `state` sample with position, orientation (Euler angles in degrees, the order of a save's
// `rotate`), velocity, hull and shield of the player's ship and of every ship within
// trace_radius of it, plus the number of rand calls so far. Content.dll's traced Server.dll
// calls and the scenario steps go into the same file.

namespace {

struct TraceShipState {
    unsigned int target = 0;
    float hull = 0.0f;
};

bool g_TracePlayerKnown = false;

unsigned int g_TracePlayer[3] = {};  // ship, system, base

bool g_TraceMoneyKnown = false;

int g_TraceMoney = 0;

bool g_TraceCargoKnown = false;

std::vector<std::pair<unsigned int, int>> g_TraceCargo;

std::map<unsigned int, TraceShipState> g_TraceShips;

bool g_TraceStateSampled = false;

ULONGLONG g_TraceLastStateMs = 0;

// Euler angles in degrees of an orientation built by EulerMatrix (Rz(roll) * Ry(yaw) *
// Rx(pitch), src/Game/Common/Physics/Csys.cpp).
void MatrixToEulerDegrees(const float* m, double* out) {
    constexpr double kRadToDeg = 57.29577951308232;
    const double sinYaw = (std::max)(-1.0, (std::min)(1.0, -static_cast<double>(m[6])));
    out[0] = std::atan2(static_cast<double>(m[7]), static_cast<double>(m[8])) * kRadToDeg;
    out[1] = std::asin(sinYaw) * kRadToDeg;
    out[2] = std::atan2(static_cast<double>(m[3]), static_cast<double>(m[0])) * kRadToDeg;
}

std::string FormatTraceObject(unsigned int id) {
    const TraceExports& fns = g_TraceFns;
    float pos[3] = {};
    float rot[9] = {};
    float vel[3] = {};
    float angular[3] = {};
    float hull = 0.0f;
    float hullMax = 0.0f;
    float shield = 0.0f;
    float shieldMax = 0.0f;
    bool shieldUp = false;
    if (fns.getLocation(id, pos, rot) != 0) {
        return "";
    }
    fns.getMotion(id, vel, angular);
    fns.getHealth(id, hull, hullMax);
    const bool haveShield = fns.getShieldHealth(id, shield, shieldMax, shieldUp) == 0;
    double euler[3] = {};
    MatrixToEulerDegrees(rot, euler);
    char item[400];
    std::snprintf(item, sizeof(item),
                  "{\"id\":%u,\"pos\":[%.2f,%.2f,%.2f],\"rot\":[%.2f,%.2f,%.2f],\"vel\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"shield\":%.2f,\"shield_up\":%s}",
                  id, pos[0], pos[1], pos[2], euler[0], euler[1], euler[2], vel[0], vel[1], vel[2],
                  hull, haveShield ? shield : -1.0f, (haveShield && shieldUp) ? "true" : "false");
    return item;
}

// The player the server-side traces follow: the first client id (1 to 64) whose character is in
// a base or in space, kept once found; 1 until then. Connections that never log in
// (idle_connections) take the low client ids, so the game client's id can be higher.
unsigned int g_GamePlayerId = 0;

bool PlayerHasPlaceGuarded(unsigned int id) {
    __try {
        unsigned int system = 0;
        unsigned int base = 0;
        return (g_TraceFns.getSystem(id, system) == 0 && system != 0) ||
               (g_TraceFns.getBase(id, base) == 0 && base != 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Where the player was last seen: in space (a ship, no base) or in a base.
bool g_PlayerWasInSpace = false;

bool g_PlayerWasInBase = false;

// group_feeling: pub::Reputation::GetReputationGroup for both nicknames and the group/group
// pub::Reputation::GetReputation, logged as `group_feeling` (kind = label, the ids, the result
// and the value).
using FnGroupFeeling = int(__cdecl*)(const unsigned int& groupA, const unsigned int& groupB, float& value);

using FnGroupByName = int(__cdecl*)(unsigned int& out, const char* name);

void LogGroupFeelings() {
    if (g_Config.groupFeelings.empty()) {
        return;
    }
    HMODULE server = GetModuleHandleA("server.dll");
    const auto byName = reinterpret_cast<FnGroupByName>(
        FindExport(server, "?GetReputationGroup@Reputation@pub@@YAHAAIPBD@Z"));
    const auto feeling = reinterpret_cast<FnGroupFeeling>(
        FindExport(server, "?GetReputation@Reputation@pub@@YAHABI0AAM@Z"));
    if (byName == nullptr || feeling == nullptr) {
        WriteLogLine("\"event\":\"group_feeling\",\"ok\":false");
        return;
    }
    for (const auto& g : g_Config.groupFeelings) {
        if (g.from == "player") {
            continue;
        }
        unsigned int a = 0;
        unsigned int b = 0;
        byName(a, g.from.c_str());
        byName(b, g.to.c_str());
        float value = 0.0f;
        const int result = feeling(a, b, value);
        char msg[320];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"group_feeling\",\"kind\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"from_id\":%u,"
                      "\"to_id\":%u,\"result\":%d,\"value\":%.3f,\"frame\":%d",
                      JsonEscape(g.label).c_str(), JsonEscape(g.from).c_str(), JsonEscape(g.to).c_str(), a, b, result,
                      static_cast<double>(value), g_TotalFrames);
        WriteLogLine(msg);
    }
}

// group_feeling = <label>, player, <group>: the player's reputation with the group, logged at the
// first value and at every change and counted as `group_feeling.<label>`.
void LogPlayerFeelings(unsigned int playerId) {
    using FnPlayerGetRep = int(__cdecl*)(const unsigned int& player, int& rep);
    using FnRepFeeling = int(__cdecl*)(const int& rep, const unsigned int& group, float& value);
    static std::map<std::string, float> s_Values;
    HMODULE server = GetModuleHandleA("server.dll");
    for (const auto& g : g_Config.groupFeelings) {
        if (g.from != "player") {
            continue;
        }
        const auto byName = reinterpret_cast<FnGroupByName>(
            FindExport(server, "?GetReputationGroup@Reputation@pub@@YAHAAIPBD@Z"));
        const auto getRep = reinterpret_cast<FnPlayerGetRep>(FindExport(server, "?GetRep@Player@pub@@YAHABIAAH@Z"));
        const auto feeling = reinterpret_cast<FnRepFeeling>(
            FindExport(server, "?GetReputation@Reputation@pub@@YAHABHABIAAM@Z"));
        unsigned int group = 0;
        int rep = 0;
        float value = 0.0f;
        if (byName == nullptr || getRep == nullptr || feeling == nullptr || byName(group, g.to.c_str()) != 0 ||
            getRep(playerId, rep) != 0 || feeling(rep, group, value) != 0) {
            continue;
        }
        const auto known = s_Values.find(g.label);
        if (known != s_Values.end() && known->second == value) {
            continue;
        }
        s_Values[g.label] = value;
        char msg[240];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"group_feeling\",\"kind\":\"%s\",\"from\":\"player\",\"to\":\"%s\",\"to_id\":%u,"
                      "\"value\":%.3f,\"frame\":%d",
                      JsonEscape(g.label).c_str(), JsonEscape(g.to).c_str(), group, static_cast<double>(value),
                      g_TotalFrames);
        WriteLogLine(msg);
        CountGameEvent("group_feeling." + g.label);
    }
}

// Logs and counts the player's moves between space and a base, from two samples of {ship,
// system, base}: `docked` (into a base after being in space), `launched` (into space after being
// in a base), `entered_base` and `entered_space` (the first place of the run, as after a save or
// character load). On a dock the ship id becomes 0 a few frames before the base id is set.
void NotePlayerChange(const unsigned int before[3], const unsigned int after[3]) {
    const bool inBase = after[2] != 0;
    const bool inSpace = after[0] != 0 && after[2] == 0;
    const char* change = nullptr;
    if (inBase && before[2] == 0) {
        change = g_PlayerWasInSpace ? "docked" : "entered_base";
        g_PlayerWasInBase = true;
        g_PlayerWasInSpace = false;
    } else if (inSpace && !(before[0] != 0 && before[2] == 0)) {
        change = g_PlayerWasInBase ? "launched" : "entered_space";
        g_PlayerWasInSpace = true;
        g_PlayerWasInBase = false;
    }
    if (change == nullptr) {
        return;
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg), "\"event\":\"%s\",\"ship\":%u,\"system\":%u,\"base\":%u,\"frame\":%d", change,
                  after[0], after[1], after[2], g_TotalFrames);
    WriteLogLine(msg);
    CountGameEvent(change);
    if (std::strcmp(change, "entered_base") == 0 || std::strcmp(change, "entered_space") == 0) {
        LogGroupFeelings();
    }
}

// The entry one-shot and the riding flag change independently. Sample both from
// the local ship, even when the regular position trace is sampled less often.
void TraceLaneEntry() {
    const GameStateAccess& gs = g_GameState;
    if (!gs.playerShipWatched || !*gs.playerShipWatched || gs.watchableInObjRW < 0 ||
        gs.objRWInShip < 0 || gs.laneFlags < 0) {
        return;
    }
    const uint8_t* ship = *gs.playerShipWatched - gs.watchableInObjRW - gs.objRWInShip;
    const uint8_t* flags = ship + gs.laneFlags;
    const bool riding = (flags[0] & 0x80) != 0;
    const bool enter = (flags[1] & 2) != 0;
    static bool wasRiding = false;
    static bool played = false;
    if (riding && !wasRiding) {
        WriteGameEvent("\"event\":\"lane_join\"");
        CountGameEvent("lane_join");
    }
    if (enter && !played) {
        WriteGameEvent(std::string("\"event\":\"lane_enter_fx\",\"riding\":") + (riding ? "1" : "0"));
        CountGameEvent("lane_enter_fx");
    }
    wasRiding = riding;
    played = enter;
}

void TraceTickBody() {
    const TraceExports& fns = g_TraceFns;
    const unsigned int playerId = GamePlayerId();
    unsigned int player[3] = {};
    if (fns.getShip(playerId, player[0]) != 0) {
        player[0] = 0;
    }
    if (fns.getSystem(playerId, player[1]) != 0) {
        player[1] = 0;
    }
    if (fns.getBase(playerId, player[2]) != 0) {
        player[2] = 0;
    }
    if (g_Config.audioFocusTest && player[0] != 0 && g_TotalFrames >= 90) {
        g_Config.audioFocusTest = false;
        TestAudioFocus();
    }
    if (g_Config.laneTrace && player[0] != 0) {
        TraceLaneEntry();
    }
    if (g_Config.channelTrace && player[0] != 0) {
        g_Config.channelTrace = false;
        ProbeChannelPlayback([](const char* line) { WriteGameEvent(line); });
    }
    if (g_Config.jointDump && player[0] != 0) {
        g_Config.jointDump = false;
        ProbeJointDump([](const char* line) { WriteGameEvent(line); });
        CountGameEvent("joint_dump_done");
    }
    if (!g_TracePlayerKnown || std::memcmp(player, g_TracePlayer, sizeof(player)) != 0) {
        const unsigned int nowhere[3] = {};
        NotePlayerChange(g_TracePlayerKnown ? g_TracePlayer : nowhere, player);
        g_TracePlayerKnown = true;
        std::memcpy(g_TracePlayer, player, sizeof(player));
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"player\",\"ship\":%u,\"system\":%u,\"base\":%u",
                      player[0], player[1], player[2]);
        WriteTraceLine(msg);
    }

    if (player[1] != 0 || player[2] != 0) {
        LogPlayerFeelings(playerId);
    }

    int cash = 0;
    if (fns.inspectCash(playerId, cash) == 0 && (!g_TraceMoneyKnown || cash != g_TraceMoney)) {
        if (g_TraceMoneyKnown) {
            WriteLogLine("\"event\":\"money_changed\",\"value\":" + std::to_string(cash) + ",\"delta\":" +
                         std::to_string(cash - g_TraceMoney) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("money_changed");
        }
        g_TraceMoneyKnown = true;
        g_TraceMoney = cash;
        WriteTraceLine("\"event\":\"money\",\"value\":" + std::to_string(cash));
    }

    CargoCollector cargo;
    if (fns.enumerateCargo(playerId, cargo) == 0) {
        std::sort(cargo.items.begin(), cargo.items.end());
        if (!g_TraceCargoKnown || cargo.items != g_TraceCargo) {
            if (g_TraceCargoKnown) {
                WriteLogLine("\"event\":\"cargo_changed\",\"items\":" + std::to_string(cargo.items.size()) +
                             ",\"frame\":" + std::to_string(g_TotalFrames));
                CountGameEvent("cargo_changed");
            }
            g_TraceCargoKnown = true;
            g_TraceCargo = cargo.items;
            std::string body = "\"event\":\"cargo\",\"items\":[";
            for (size_t i = 0; i < cargo.items.size(); ++i) {
                body += (i ? ",[" : "[") + std::to_string(cargo.items[i].first) + "," +
                        std::to_string(cargo.items[i].second) + "]";
            }
            WriteTraceLine(body + "]");
        }
    }

    // Every ship of the player's system: OBJ_SHIP_MASK 0x7f0000; a negative radius skips the
    // distance test (CObjectList::CollectInSphere).
    std::vector<unsigned int> ids;
    if (player[1] != 0) {
        static unsigned int buffer[2048];
        unsigned int count = 0;
        const float origin[3] = {};
        if (fns.scanObjects(player[1], buffer, 2048, origin, -1.0f, 0x7f0000u, count) == 0) {
            ids.assign(buffer, buffer + (std::min)(count, 2048u));
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        }
    }
    for (auto it = g_TraceShips.begin(); it != g_TraceShips.end();) {
        if (std::binary_search(ids.begin(), ids.end(), it->first)) {
            ++it;
            continue;
        }
        char msg[128];
        std::snprintf(msg, sizeof(msg), "\"event\":\"despawn\",\"id\":%u,\"last_hull\":%.2f",
                      it->first, it->second.hull);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("despawn");
        it = g_TraceShips.erase(it);
    }
    for (unsigned int id : ids) {
        TraceShipState now;
        if (fns.getTarget(id, now.target) != 0) {
            now.target = 0;
        }
        float hullMax = 0.0f;
        fns.getHealth(id, now.hull, hullMax);
        const auto found = g_TraceShips.find(id);
        if (found == g_TraceShips.end()) {
            unsigned int type = 0;
            fns.getType(id, type);
            float pos[3] = {};
            float rot[9] = {};
            fns.getLocation(id, pos, rot);
            char msg[200];
            std::snprintf(msg, sizeof(msg),
                          "\"event\":\"spawn\",\"id\":%u,\"type\":\"0x%x\",\"pos\":[%.2f,%.2f,%.2f],\"hull\":%.2f,\"target\":%u",
                          id, type, pos[0], pos[1], pos[2], now.hull, now.target);
            WriteTraceLine(msg);
        } else if (found->second.target != now.target) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "\"event\":\"target\",\"id\":%u,\"target\":%u", id,
                          now.target);
            WriteTraceLine(msg);
        }
        g_TraceShips[id] = now;
    }

    const ULONGLONG nowMs = ProbeClockMs();
    if (g_TraceStateSampled &&
        nowMs - g_TraceLastStateMs < static_cast<ULONGLONG>(g_Config.traceInterval * 1000.0)) {
        return;
    }
    g_TraceStateSampled = true;
    g_TraceLastStateMs = nowMs;
    std::vector<unsigned int> sampled;
    float playerPos[3] = {};
    float playerRot[9] = {};
    const bool havePlayerPos =
        player[0] != 0 && fns.getLocation(player[0], playerPos, playerRot) == 0;
    for (unsigned int id : ids) {
        if (g_Config.traceRadius < 0.0 || id == player[0]) {
            sampled.push_back(id);
            continue;
        }
        float pos[3] = {};
        float rot[9] = {};
        if (!havePlayerPos || fns.getLocation(id, pos, rot) != 0) {
            continue;
        }
        const double dx = static_cast<double>(pos[0]) - playerPos[0];
        const double dy = static_cast<double>(pos[1]) - playerPos[1];
        const double dz = static_cast<double>(pos[2]) - playerPos[2];
        if (dx * dx + dy * dy + dz * dz <= g_Config.traceRadius * g_Config.traceRadius) {
            sampled.push_back(id);
        }
    }
    std::string body = "\"event\":\"state\",\"rand\":" +
                       std::to_string(InterlockedCompareExchange(&g_RandCalls, 0, 0)) +
                       ",\"objs\":[";
    bool first = true;
    for (unsigned int id : sampled) {
        const std::string item = FormatTraceObject(id);
        if (item.empty()) {
            continue;
        }
        body += (first ? "" : ",") + item;
        first = false;
    }
    WriteTraceLine(body + "]");
}

// Server.dll calls on objects that are being torn down can fault; a fault stops the trace.
bool TraceTickGuarded() {
    __try {
        TraceTickBody();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// The player's ship in single player (wait_state): position and speed; false without a ship.
bool ReadPlayerMotionGuarded(float pos[3], double& speed) {
    __try {
        const unsigned int playerId = GamePlayerId();
        unsigned int ship = 0;
        if (g_TraceFns.getShip(playerId, ship) != 0 || ship == 0) {
            return false;
        }
        float rot[9] = {};
        if (g_TraceFns.getLocation(ship, pos, rot) != 0) {
            return false;
        }
        float velocity[3] = {};
        float angular[3] = {};
        g_TraceFns.getMotion(ship, velocity, angular);
        speed = std::sqrt(static_cast<double>(velocity[0]) * velocity[0] +
                          static_cast<double>(velocity[1]) * velocity[1] +
                          static_cast<double>(velocity[2]) * velocity[2]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The player's ship: its position (a multiplayer client from its ship object, single player
// through Server.dll) and its speed from the distance to the position of an earlier frame at
// least kSpeedWindowMs of game time before. A ship in a trade lane moves without physics
// velocity, so the speed comes from the positions.
constexpr ULONGLONG kSpeedWindowMs = 100;

float g_SpeedPos[3] = {};

ULONGLONG g_SpeedMs = 0;

double g_Speed = 0.0;

}  // namespace

TraceExports g_TraceFns;

// A game that is loaded loads Server.dll again, which can come to another address.
bool ResolveTraceExports() {
    HMODULE server = GetModuleHandleA("server.dll");
    if (server != nullptr && g_TraceFns.server == server) {
        return true;
    }
    g_TraceFns = TraceExports();
    if (!server) {
        return false;
    }
    TraceExports fns;
    fns.getShip = reinterpret_cast<FnPlayerGetId>(
        FindExport(server, "?GetShip@Player@pub@@YAHABIAAI@Z"));
    fns.getSystem = reinterpret_cast<FnPlayerGetId>(
        FindExport(server, "?GetSystem@Player@pub@@YAHABIAAI@Z"));
    fns.getBase = reinterpret_cast<FnPlayerGetId>(
        FindExport(server, "?GetBase@Player@pub@@YAHABIAAI@Z"));
    fns.inspectCash = reinterpret_cast<FnPlayerInspectCash>(
        FindExport(server, "?InspectCash@Player@pub@@YAHABIAAH@Z"));
    // The decomp's export names the enumerator CCargoEnumerator, the original's CargoEnumerator.
    fns.enumerateCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        FindExport(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    if (fns.enumerateCargo == nullptr) {
        fns.enumerateCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
            FindExport(server, "?EnumerateCargo@Player@pub@@YAHABIAAUCargoEnumerator@2@@Z"));
    }
    fns.scanObjects = reinterpret_cast<FnScanObjects>(
        FindExport(server, "?ScanObjects@System@pub@@YAHABIQAIIABVVector@@MIAAI@Z"));
    fns.getLocation = reinterpret_cast<FnSpaceObjGetLocation>(
        FindExport(server, "?GetLocation@SpaceObj@pub@@YAHIAAVVector@@AAVMatrix@@@Z"));
    fns.getMotion = reinterpret_cast<FnObjGetMotion>(
        FindExport(server, "?GetMotion@SpaceObj@pub@@YAHIAAVVector@@0@Z"));
    fns.getHealth = reinterpret_cast<FnObjGetHealth>(
        FindExport(server, "?GetHealth@SpaceObj@pub@@YAHABIAAM1@Z"));
    fns.getShieldHealth = reinterpret_cast<FnObjGetShieldHealth>(
        FindExport(server, "?GetShieldHealth@SpaceObj@pub@@YAHABIAAM1AA_N@Z"));
    fns.getTarget = reinterpret_cast<FnObjGetId>(
        FindExport(server, "?GetTarget@SpaceObj@pub@@YAHABIAAI@Z"));
    fns.getType = reinterpret_cast<FnObjGetType>(
        FindExport(server, "?GetType@SpaceObj@pub@@YAHIAAI@Z"));
    const bool complete = fns.getShip && fns.getSystem && fns.getBase && fns.inspectCash &&
                          fns.enumerateCargo && fns.scanObjects && fns.getLocation &&
                          fns.getMotion && fns.getHealth && fns.getShieldHealth &&
                          fns.getTarget && fns.getType;
    char msg[96];
    std::snprintf(msg, sizeof(msg), "\"event\":\"trace_exports\",\"ok\":%s",
                  complete ? "true" : "false");
    WriteLogLine(msg);
    fns.server = server;
    if (!complete) {
        g_Config.trace = false;
        return false;
    }
    g_TraceFns = fns;
    return true;
}

unsigned int GamePlayerId() {
    if (g_GamePlayerId != 0) {
        return g_GamePlayerId;
    }
    if (g_TraceFns.getSystem == nullptr || g_TraceFns.getBase == nullptr) {
        return 1;
    }
    for (unsigned int id = 1; id <= 64; ++id) {
        if (PlayerHasPlaceGuarded(id)) {
            g_GamePlayerId = id;
            if (id != 1) {
                WriteLogLine("\"event\":\"game_player\",\"id\":" + std::to_string(id) + ",\"frame\":" +
                             std::to_string(g_TotalFrames));
            }
            return id;
        }
    }
    return 1;
}

bool g_SpeedKnown = false;

bool ReadPlayerMotion(float pos[3], double& speed) {
    bool haveShip = false;
    if (g_ProbeRole == "client") {
        haveShip = ReadClientShipPosition(pos);
    } else if (ResolveTraceExports()) {
        double physicsSpeed = 0.0;
        haveShip = ReadPlayerMotionGuarded(pos, physicsSpeed);
    }
    if (!haveShip) {
        g_SpeedMs = 0;
        g_SpeedKnown = false;
        return false;
    }
    const ULONGLONG nowMs = ProbeClockMs();
    // A reading older than a second (an earlier step) starts a new window.
    if (g_SpeedMs == 0 || nowMs - g_SpeedMs > 1000) {
        std::memcpy(g_SpeedPos, pos, sizeof(g_SpeedPos));
        g_SpeedMs = nowMs;
        g_SpeedKnown = false;
    } else if (nowMs - g_SpeedMs >= kSpeedWindowMs) {
        const double dx = pos[0] - g_SpeedPos[0];
        const double dy = pos[1] - g_SpeedPos[1];
        const double dz = pos[2] - g_SpeedPos[2];
        g_Speed = std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0 / static_cast<double>(nowMs - g_SpeedMs);
        g_SpeedKnown = true;
        std::memcpy(g_SpeedPos, pos, sizeof(g_SpeedPos));
        g_SpeedMs = nowMs;
    }
    speed = g_Speed;
    return true;
}

// A multiplayer client has no server of its own to read; its trace holds the packets it sends.
void TraceTick() {
    if (!g_Config.trace || g_ProbeRole == "client" || !ResolveTraceExports()) {
        return;
    }
    if (!TraceTickGuarded()) {
        WriteTraceLine("\"event\":\"trace_fault\"");
        WriteLogLine("\"event\":\"trace_fault\",\"frame\":" + std::to_string(g_TotalFrames));
        g_Config.trace = false;
    }
}

}  // namespace probe
