// server_log.cpp -- Server-side settings and global reads, server log lines and watched objects.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Server-side settings and global reads
// ---------------------------------------------------------------------------
//
// Run once per frame by the process that runs the server (ServerTick in FLServer, SwapBuffers in
// single player):
// - random_population = false keeps Content.dll's population switch off. The flag
//   s_SpacePopPopulationEnabled (SpacePop.cpp) is also set by Act_RandomPop
//   through SpacePopSetPopulationEnabled. Its address comes from Content.pdb. Logged as
//   `random_population` when the probe writes it.
// - player_invulnerable = true calls pub::SpaceObj::SetInvincible(ship, true, false, 0) for the
//   ship of player 1 in every frame, the call of a mission's Act_Invulnerable = Player, true. The
//   end of a mission scene takes the protection away. Logged as `player_invulnerable` with the ship
//   and the result for every new ship.
// Every process: read_value = <label>, <module>, <symbol>, <type> reads the global <symbol> of
// <module> (address from the module's PDB; a static of an anonymous namespace matches by the
// last part of its name) once the module is loaded, every frame; `read_value` (kind <label>)
// logs the first value and every change. Types: float, double, int, byte, bool.

namespace {

using FnSetInvincible = int(__cdecl*)(unsigned int objId, bool invincible, bool playerCanDamage, float maxHpLoss);

struct ServerSideState {
    HMODULE contentModule = nullptr;
    bool* populationEnabled = nullptr;
    int populationWrites = 0;
    unsigned int invulnerableShip = 0;
};

ServerSideState g_ServerSide;

void KeepRandomPopulationOff() {
    if (!g_Config.randomPopulationOff) {
        return;
    }
    HMODULE content = GetModuleHandleA("content.dll");
    if (content == nullptr) {
        return;
    }
    if (content != g_ServerSide.contentModule) {
        g_ServerSide.contentModule = content;
        g_ServerSide.populationEnabled =
            reinterpret_cast<bool*>(ResolvePdbGlobalAddress(content, "s_SpacePopPopulationEnabled"));
        WriteLogLine(std::string("\"event\":\"random_population_access\",\"ok\":") +
                     (g_ServerSide.populationEnabled != nullptr ? "true" : "false") + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
    if (g_ServerSide.populationEnabled == nullptr || !*g_ServerSide.populationEnabled) {
        return;
    }
    const unsigned int before = *g_ServerSide.populationEnabled;
    *g_ServerSide.populationEnabled = false;
    ++g_ServerSide.populationWrites;
    if (g_ServerSide.populationWrites <= 5) {
        WriteLogLine("\"event\":\"random_population\",\"enabled\":false,\"was\":" + std::to_string(before) +
                     ",\"writes\":" + std::to_string(g_ServerSide.populationWrites) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
}

void KeepPlayerInvulnerable() {
    if (!g_Config.playerInvulnerable || !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (ship == 0) {
        return;
    }
    const auto setInvincible = reinterpret_cast<FnSetInvincible>(
        FindExport(GetModuleHandleA("server.dll"), "?SetInvincible@SpaceObj@pub@@YAHI_N0M@Z"));
    const int result = setInvincible != nullptr ? setInvincible(ship, true, false, 0.0f) : -1;
    if (ship == g_ServerSide.invulnerableShip) {
        return;
    }
    g_ServerSide.invulnerableShip = ship;
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"player_invulnerable\",\"ok\":%s,\"ship\":%u,\"result\":%d,\"frame\":%d",
                  (setInvincible != nullptr && result == 0) ? "true" : "false", ship, result, g_TotalFrames);
    WriteGameEvent(msg);
    CountGameEvent("player_invulnerable");
}

}  // namespace

// The address of a global from the module's PDB, 0 when not found.
uintptr_t ResolvePdbGlobalAddress(HMODULE mod, const std::string& name, const std::string& members, long* memberOffset) {
    static uintptr_t s_SymHandleSeed = 0x0F1F2000;
    HANDLE symHandle = reinterpret_cast<HANDLE>(++s_SymHandleSeed);
    std::string lastPart = name;
    const size_t colons = name.rfind("::");
    if (colons != std::string::npos) {
        lastPart = name.substr(colons + 2);
    }
    const std::string mask = "*" + lastPart;
    PdbGlobalSearch search = {name.c_str(), 0};
    if (SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        char path[MAX_PATH] = {};
        GetModuleFileNameA(mod, path, MAX_PATH);
        MODULEINFO info = {};
        K32GetModuleInformation(GetCurrentProcess(), mod, &info, sizeof(info));
        const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                             static_cast<DWORD64>(reinterpret_cast<uintptr_t>(mod)),
                                             info.SizeOfImage, nullptr, 0);
        if (base != 0) {
            SymEnumSymbols(symHandle, base, mask.c_str(), FindPdbGlobal, &search);
            if (memberOffset != nullptr) {
                *memberOffset = PdbPointeeMemberOffset(symHandle, base, search.typeIndex, members);
            }
            SymUnloadModule64(symHandle, base);
        }
        SymCleanup(symHandle);
    }
    return static_cast<uintptr_t>(search.address);
}

// ---------------------------------------------------------------------------
// Server log lines and watched objects (server role and single player)
// ---------------------------------------------------------------------------
//
// The server role's FDUMP lines: dacom.dll's g_Fdump (the function pointer every module's FDUMP
// calls) is replaced by HookFdump, which formats the line, passes it on to the function it
// replaced as one "%s" argument and logs the lines of the server's report checks:
// "LOG: anticheat <check> by ... client <n>: <finding>, hit <h>: <detail>" as `anticheat` (kind
// <check>, `finding`, `hit`, `text`; counted as `anticheat` and `anticheat.<check>`) and the
// original detector's "Possible cheating detected" as `cheat_detected`, and the connection limit
// lines ("Connections: ...") as `connection_limit` (kind `refused`, `login_timeout`,
// `pending_evicted`, `blocked`, `unblocked`; counted as `connection_limit.<kind>`). A module that sets
// g_Fdump again is wrapped again on the next frame.
// watch_object = <label>, <object>: the object's hull (pub::SpaceObj::GetHealth), shield and
// position, logged as `watch` (kind <label>) at the first read, when the hull or the shield
// changes by more than 0.01, when the object has moved more than 100 m since the last line, and
// once when it is gone.

namespace {

using FnFdump = void(__cdecl*)(int flags, const char* format, ...);

FnFdump* g_FdumpSlot = nullptr;

FnFdump g_RealFdump = nullptr;

// The kind of a "Connections: ..." line (the connection limits of DPServer.cpp), the kinds the
// runner gives the console's lines (`server_limit`); nullptr for any other line.
const char* ConnectionLineKind(const char* text) {
    const char* line = std::strstr(text, "Connections: ");
    if (line == nullptr) {
        return nullptr;
    }
    if (std::strstr(line, "connect from ") != nullptr && std::strstr(line, " refused") != nullptr) {
        return "refused";
    }
    if (std::strstr(line, "closed: no login within") != nullptr) {
        return "login_timeout";
    }
    if (std::strstr(line, "closed: pending limit") != nullptr) {
        return "pending_evicted";
    }
    if (std::strstr(line, " unblocked") != nullptr) {
        return "unblocked";
    }
    if (std::strstr(line, " blocked for ") != nullptr) {
        return "blocked";
    }
    return nullptr;
}

void NoteServerLogLine(const char* text) {
    const char* connectionKind = ConnectionLineKind(text);
    if (connectionKind != nullptr) {
        WriteGameEvent(std::string("\"event\":\"connection_limit\",\"kind\":\"") + connectionKind + "\",\"text\":\"" +
                       JsonEscape(Trim(text)) + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("connection_limit");
        CountGameEvent(std::string("connection_limit.") + connectionKind);
        return;
    }
    static const char kAnticheat[] = "LOG: anticheat ";
    const char* line = std::strstr(text, kAnticheat);
    if (line != nullptr) {
        const char* check = line + sizeof(kAnticheat) - 1;
        const char* checkEnd = std::strchr(check, ' ');
        const std::string checkName = checkEnd != nullptr ? std::string(check, checkEnd) : std::string(check);
        std::string finding;
        int hit = 0;
        const char* colon = std::strstr(check, ": ");
        if (colon != nullptr) {
            const char* body = colon + 2;
            const char* comma = std::strchr(body, ',');
            finding = comma != nullptr ? std::string(body, comma) : std::string(body);
            const char* hitText = std::strstr(body, "hit ");
            if (hitText != nullptr) {
                hit = std::atoi(hitText + 4);
            }
        }
        std::string trimmed = Trim(text);
        WriteGameEvent("\"event\":\"anticheat\",\"kind\":\"" + JsonEscape(checkName) + "\",\"finding\":\"" +
                       JsonEscape(finding) + "\",\"hit\":" + std::to_string(hit) + ",\"text\":\"" +
                       JsonEscape(trimmed) + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("anticheat");
        CountGameEvent("anticheat." + checkName);
        return;
    }
    if (std::strstr(text, "Possible cheating detected") != nullptr) {
        WriteGameEvent("\"event\":\"cheat_detected\",\"text\":\"" + JsonEscape(Trim(text)) + "\",\"frame\":" +
                       std::to_string(g_TotalFrames));
        CountGameEvent("cheat_detected");
    }
}

void __cdecl HookFdump(int flags, const char* format, ...) {
    char text[8192];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format != nullptr ? format : "", args);
    va_end(args);
    NoteServerLogLine(text);
    if (g_RealFdump != nullptr) {
        g_RealFdump(flags, "%s", text);
    }
}

void KeepFdumpHooked() {
    if (g_FdumpSlot == nullptr) {
        HMODULE dacom = GetModuleHandleA("dacom.dll");
        if (dacom == nullptr) {
            return;
        }
        g_FdumpSlot = reinterpret_cast<FnFdump*>(GetProcAddress(dacom, "g_Fdump"));
        WriteLogLine(std::string("\"event\":\"fdump_hook\",\"ok\":") + (g_FdumpSlot != nullptr ? "true" : "false"));
        if (g_FdumpSlot == nullptr) {
            g_FdumpSlot = reinterpret_cast<FnFdump*>(1);
        }
    }
    if (g_FdumpSlot == reinterpret_cast<FnFdump*>(1) || *g_FdumpSlot == &HookFdump) {
        return;
    }
    g_RealFdump = *g_FdumpSlot;
    *g_FdumpSlot = &HookFdump;
}

struct WatchState {
    bool logged = false;
    bool gone = false;
    unsigned int id = 0;
    float hull = 0.0f;
    float shield = 0.0f;
    float pos[3] = {};
    // watch_summary: the values at the first read, the extremes and the first changes.
    bool shieldUp = false;
    float trackedShield = 0.0f;
    float maximum = 0.0f;
    float parts = -1.0f;
    float hullFirst = 0.0f;
    float hullLow = 0.0f;
    float hullHigh = 0.0f;
    float hullStep = 0.0f;
    int hullChanges = 0;
    int hullChangesShielded = 0;
    float shieldFirst = 0.0f;
    float shieldLow = 0.0f;
    float shieldStep = 0.0f;
    int shieldDrops = 0;
    float partsFirst = -1.0f;
    float partsLow = -1.0f;
    float partsHigh = -1.0f;
    float partsMax = -1.0f;
};

std::vector<WatchState> g_WatchStates;

// The hit points of a ship's collision groups and attached equipment without the shield:
// CEqObj::GetTotalHitPts less CSimple::GetHitPts (Common.dll exports). Single player holds the
// server's and the client's ship under one id; the first of the list is read.
struct ShipPartsAccess {
    using FnObjectHitPts = float(__fastcall*)(const void* self, void* edx);
    bool resolved = false;
    void*(__cdecl* findFirst)(int objectClass) = nullptr;
    void*(__cdecl* findNext)() = nullptr;
    FnObjectHitPts total = nullptr;
    FnObjectHitPts totalMax = nullptr;
    FnObjectHitPts hull = nullptr;
};
ShipPartsAccess g_ShipParts;

bool ReadShipPartsGuarded(const unsigned int id, const float hullMax, float& parts, float& partsMax) {
    const ShipPartsAccess& a = g_ShipParts;
    __try {
        for (void* object = a.findFirst(0x503); object != nullptr; object = a.findNext()) {
            if (*reinterpret_cast<const unsigned int*>(static_cast<const uint8_t*>(object) + 0xb0) != id) {
                continue;
            }
            parts = a.total(object, nullptr) - a.hull(object, nullptr);
            partsMax = a.totalMax(object, nullptr) - hullMax;
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

bool ReadShipParts(const unsigned int id, const float hullMax, float& parts, float& partsMax) {
    ShipPartsAccess& a = g_ShipParts;
    if (!a.resolved) {
        const HMODULE common = GetModuleHandleA("common.dll");
        if (common == nullptr) {
            return false;
        }
        a.resolved = true;
        a.findFirst = reinterpret_cast<void*(__cdecl*)(int)>(
            FindExport(common, "?FindFirst@CObject@@SAPAU1@W4Class@1@@Z"));
        a.findNext = reinterpret_cast<void*(__cdecl*)()>(FindExport(common, "?FindNext@CObject@@SAPAU1@XZ"));
        a.total = reinterpret_cast<ShipPartsAccess::FnObjectHitPts>(
            FindExport(common, "?GetTotalHitPts@CEqObj@@UBEMXZ"));
        a.totalMax = reinterpret_cast<ShipPartsAccess::FnObjectHitPts>(
            FindExport(common, "?GetTotalMaxHitPts@CEqObj@@UBEMXZ"));
        a.hull = reinterpret_cast<ShipPartsAccess::FnObjectHitPts>(
            FindExport(common, "?GetHitPts@CSimple@@QBEMXZ"));
    }
    if (a.findFirst == nullptr || a.findNext == nullptr || a.total == nullptr || a.totalMax == nullptr ||
        a.hull == nullptr) {
        return false;
    }
    return ReadShipPartsGuarded(id, hullMax, parts, partsMax);
}

// Follows one read of a watched object for watch_summary and counts watch.<label>.hull and
// watch.<label>.shield_drop, which wait_event can wait for.
void TrackWatchedDamage(const std::string& label, WatchState& state, const float hull, const float maximum,
                        const float shield, const bool shieldUp, const float parts, const float partsMax) {
    if (!state.logged) {
        state.hullFirst = state.hullLow = state.hullHigh = hull;
        state.shieldFirst = state.shieldLow = shield;
        state.partsFirst = state.partsLow = state.partsHigh = parts;
    } else {
        // Differences of 0.01 and less are rounding.
        if (std::fabs(hull - state.hull) > 0.01f) {
            if (state.hullChanges++ == 0) {
                state.hullStep = hull - state.hull;
            }
            if (state.shieldUp && shieldUp) {
                ++state.hullChangesShielded;
            }
            CountGameEvent("watch." + label + ".hull");
        }
        if (shield < state.trackedShield - 0.01f) {
            if (state.shieldDrops++ == 0) {
                state.shieldStep = shield - state.trackedShield;
            }
            CountGameEvent("watch." + label + ".shield_drop");
        }
        state.hullLow = (std::min)(state.hullLow, hull);
        state.hullHigh = (std::max)(state.hullHigh, hull);
        state.shieldLow = (std::min)(state.shieldLow, shield);
        state.partsLow = (std::min)(state.partsLow, parts);
        state.partsHigh = (std::max)(state.partsHigh, parts);
    }
    state.trackedShield = shield;
    state.shieldUp = shieldUp;
    state.maximum = maximum;
    state.parts = parts;
    state.partsMax = partsMax;
}

}  // namespace

// watch_summary (kind <label>) at the quit, one line for each watched object that was found.
void LogWatchSummaries() {
    for (size_t i = 0; i < g_WatchStates.size() && i < g_Config.watchObjects.size(); ++i) {
        const WatchState& s = g_WatchStates[i];
        if (!s.logged) {
            continue;
        }
        char msg[640];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"watch_summary\",\"kind\":\"%s\",\"gone\":%s,\"hull_first\":%.2f,\"hull_last\":%.2f,"
                      "\"hull_low\":%.2f,\"hull_high\":%.2f,\"hull_max\":%.2f,\"hull_step\":%.2f,\"hull_changes\":%d,"
                      "\"hull_changes_shielded\":%d,\"shield_first\":%.2f,\"shield_last\":%.2f,\"shield_low\":%.2f,"
                      "\"shield_step\":%.2f,\"shield_drops\":%d,\"parts_first\":%.2f,\"parts_last\":%.2f,"
                      "\"parts_low\":%.2f,\"parts_high\":%.2f,\"parts_max\":%.2f",
                      JsonEscape(g_Config.watchObjects[i].label).c_str(), s.gone ? "true" : "false", s.hullFirst,
                      s.hull, s.hullLow, s.hullHigh, s.maximum, s.hullStep, s.hullChanges, s.hullChangesShielded,
                      s.shieldFirst, s.trackedShield, s.shieldLow, s.shieldStep, s.shieldDrops, s.partsFirst, s.parts,
                      s.partsLow, s.partsHigh, s.partsMax);
        WriteLogLine(msg);
    }
}

namespace {

void WatchObjectsTick() {
    if (g_Config.watchObjects.empty() || !ResolveTraceExports()) {
        return;
    }
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        FindExport(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    g_WatchStates.resize(g_Config.watchObjects.size());
    for (size_t i = 0; i < g_Config.watchObjects.size(); ++i) {
        const ProbeConfig::WatchObject& spec = g_Config.watchObjects[i];
        WatchState& state = g_WatchStates[i];
        unsigned int id = 0;
        if (spec.object == "player") {
            if (g_TraceFns.getShip(GamePlayerId(), id) != 0) {
                id = 0;
            }
        } else if (spec.object.rfind("id:", 0) == 0) {
            id = createId != nullptr ? createId(spec.object.substr(3).c_str()) : 0;
        } else {
            id = static_cast<unsigned int>(std::strtoul(spec.object.c_str(), nullptr, 0));
        }
        float hull = 0.0f;
        float maximum = 0.0f;
        float pos[3] = {};
        float rot[9] = {};
        const bool alive = id != 0 && g_TraceFns.getHealth(id, hull, maximum) == 0 &&
                           g_TraceFns.getLocation(id, pos, rot) == 0;
        float shield = -1.0f;
        float shieldMax = 0.0f;
        bool shieldUp = false;
        if (alive && g_TraceFns.getShieldHealth(id, shield, shieldMax, shieldUp) != 0) {
            shield = -1.0f;
        }
        if (!alive) {
            if (state.logged && !state.gone) {
                state.gone = true;
                WriteGameEvent("\"event\":\"watch\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"id\":" +
                               std::to_string(state.id) + ",\"gone\":true,\"frame\":" + std::to_string(g_TotalFrames));
            }
            continue;
        }
        float parts = -1.0f;
        float partsMax = -1.0f;
        ReadShipParts(id, maximum, parts, partsMax);
        TrackWatchedDamage(spec.label, state, hull, maximum, shield, shieldUp, parts, partsMax);
        const double dx = pos[0] - state.pos[0];
        const double dy = pos[1] - state.pos[1];
        const double dz = pos[2] - state.pos[2];
        const bool changed = !state.logged || state.gone || id != state.id || std::fabs(hull - state.hull) > 0.01f ||
                             std::fabs(shield - state.shield) > 0.01f || dx * dx + dy * dy + dz * dz > 10000.0;
        if (!changed) {
            continue;
        }
        state.logged = true;
        state.gone = false;
        state.id = id;
        state.hull = hull;
        state.shield = shield;
        std::memcpy(state.pos, pos, sizeof(state.pos));
        char msg[360];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"watch\",\"kind\":\"%s\",\"id\":%u,\"hull\":%.2f,\"max\":%.2f,\"shield\":%.2f,"
                      "\"parts\":%.2f,\"pos\":[%.1f,%.1f,%.1f],\"frame\":%d",
                      JsonEscape(spec.label).c_str(), id, hull, maximum, shield, parts, pos[0], pos[1], pos[2], g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("watch." + spec.label);
    }
}

struct ReadValueState {
    HMODULE module = nullptr;
    const void* address = nullptr;
    // For `symbol->member`: address is that of the pointer, and the value lies here in its object.
    long memberOffset = -1;
    bool logged = false;
    std::string last;
    int changes = 0;
};

std::vector<ReadValueState> g_ReadValueStates;

std::string FormatReadValue(const std::string& type, const void* address) {
    char buf[64];
    if (type == "double") {
        std::snprintf(buf, sizeof(buf), "%.17g", *static_cast<const double*>(address));
    } else if (type == "int") {
        std::snprintf(buf, sizeof(buf), "%d", *static_cast<const int*>(address));
    } else if (type == "byte") {
        std::snprintf(buf, sizeof(buf), "%u", static_cast<unsigned int>(*static_cast<const unsigned char*>(address)));
    } else if (type == "bool") {
        return *static_cast<const unsigned char*>(address) != 0 ? "true" : "false";
    } else {
        std::snprintf(buf, sizeof(buf), "%.9g", static_cast<double>(*static_cast<const float*>(address)));
    }
    return buf;
}

void ReadValuesTick() {
    if (g_Config.readValues.empty()) {
        return;
    }
    g_ReadValueStates.resize(g_Config.readValues.size());
    for (size_t i = 0; i < g_Config.readValues.size(); ++i) {
        const ProbeConfig::ReadValue& spec = g_Config.readValues[i];
        ReadValueState& state = g_ReadValueStates[i];
        HMODULE mod = GetModuleHandleA(spec.module.c_str());
        if (mod == nullptr) {
            continue;
        }
        if (mod != state.module) {
            state.module = mod;
            const size_t arrow = spec.symbol.find("->");
            if (arrow != std::string::npos) {
                const uintptr_t base = ResolvePdbGlobalAddress(mod, spec.symbol.substr(0, arrow),
                                                               spec.symbol.substr(arrow + 2), &state.memberOffset);
                state.address = state.memberOffset >= 0 ? reinterpret_cast<const void*>(base) : nullptr;
            } else {
                // `symbol+4` reads 4 bytes behind the start of the symbol.
                const size_t plus = spec.symbol.find('+');
                const uintptr_t base = ResolvePdbGlobalAddress(mod, spec.symbol.substr(0, plus));
                const unsigned long offset =
                    plus == std::string::npos ? 0 : std::strtoul(spec.symbol.c_str() + plus + 1, nullptr, 0);
                state.address = base != 0 ? reinterpret_cast<const void*>(base + offset) : nullptr;
            }
            state.logged = false;
            WriteLogLine("\"event\":\"read_value_access\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"module\":\"" +
                         JsonEscape(spec.module) + "\",\"symbol\":\"" + JsonEscape(spec.symbol) + "\",\"ok\":" +
                         (state.address != nullptr ? "true" : "false") + ",\"frame\":" +
                         std::to_string(g_TotalFrames));
        }
        if (state.address == nullptr) {
            continue;
        }
        const void* address = state.address;
        if (state.memberOffset >= 0) {
            const char* const object = *static_cast<const char* const*>(state.address);
            if (object == nullptr) {
                continue;
            }
            address = object + state.memberOffset;
        }
        const std::string value = FormatReadValue(spec.type, address);
        if (state.logged && value == state.last) {
            continue;
        }
        if (state.logged) {
            ++state.changes;
        }
        state.logged = true;
        state.last = value;
        WriteLogLine("\"event\":\"read_value\",\"kind\":\"" + JsonEscape(spec.label) + "\",\"module\":\"" +
                     JsonEscape(spec.module) + "\",\"symbol\":\"" + JsonEscape(spec.symbol) + "\",\"type\":\"" +
                     JsonEscape(spec.type) + "\",\"value\":" + value + ",\"change\":" +
                     std::to_string(state.changes) + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
}

// log_throttle = true: the client ship's throttle (IObjInspect::GetThrottle), logged as
// `ship_throttle` when it changes by more than 0.01.
void ThrottleLogTick() {
    static float s_Last = -100.0f;
    if (!g_Config.logThrottle || g_ProbeRole == "server") {
        return;
    }
    float throttle = 0.0f;
    if (!ReadClientShipThrottle(throttle) || std::fabs(throttle - s_Last) <= 0.01f) {
        return;
    }
    s_Last = throttle;
    char msg[120];
    std::snprintf(msg, sizeof(msg), "\"event\":\"ship_throttle\",\"value\":%.3f,\"frame\":%d", throttle,
                  g_TotalFrames);
    WriteLogLine(msg);
}

// log_window = true: the game window at every change (`window_state`: style, extended style, the
// window and client rectangles in screen pixels, the rectangle and work area of its monitor, the
// cursor clip, whether it is the foreground window and whether it is minimised) and the frames of
// each real second (`fps`).
void WindowLogTick() {
    static std::string s_Last;
    static ULONGLONG s_SecondStart = 0;
    static int s_SecondFrames = 0;
    if (!g_Config.logWindow || g_ProbeRole == "server") {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (s_SecondStart == 0) {
        s_SecondStart = now;
    }
    ++s_SecondFrames;
    if (now - s_SecondStart >= 1000) {
        WriteLogLine("\"event\":\"fps\",\"frames\":" + std::to_string(s_SecondFrames) + ",\"ms\":" +
                     std::to_string(now - s_SecondStart) + ",\"frame\":" + std::to_string(g_TotalFrames));
        s_SecondStart = now;
        s_SecondFrames = 0;
    }
    HWND hwnd = ResolveMainWindow();
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }
    RECT window = {};
    RECT client = {};
    GetWindowRect(hwnd, &window);
    GetClientRect(hwnd, &client);
    POINT origin = {0, 0};
    ClientToScreen(hwnd, &origin);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    RECT clip = {};
    GetClipCursor(&clip);
    const LONG style = GetWindowLongA(hwnd, GWL_STYLE);
    const LONG exStyle = GetWindowLongA(hwnd, GWL_EXSTYLE);
    char body[640];
    std::snprintf(body, sizeof(body),
                  "\"style\":\"0x%08lX\",\"ex_style\":\"0x%08lX\",\"window\":[%ld,%ld,%ld,%ld],\"client\":[%ld,%ld,%ld,%ld],"
                  "\"monitor\":[%ld,%ld,%ld,%ld],\"work\":[%ld,%ld,%ld,%ld],\"clip\":[%ld,%ld,%ld,%ld],"
                  "\"foreground\":%s,\"iconic\":%s,\"topmost\":%s,\"caption\":%s,\"popup\":%s",
                  static_cast<unsigned long>(style), static_cast<unsigned long>(exStyle), window.left, window.top,
                  window.right, window.bottom, origin.x, origin.y, origin.x + client.right, origin.y + client.bottom,
                  monitor.rcMonitor.left, monitor.rcMonitor.top, monitor.rcMonitor.right, monitor.rcMonitor.bottom,
                  monitor.rcWork.left, monitor.rcWork.top, monitor.rcWork.right, monitor.rcWork.bottom, clip.left,
                  clip.top, clip.right, clip.bottom, GetForegroundWindow() == hwnd ? "true" : "false",
                  IsIconic(hwnd) ? "true" : "false", (exStyle & WS_EX_TOPMOST) != 0 ? "true" : "false",
                  (style & WS_CAPTION) == WS_CAPTION ? "true" : "false", (style & WS_POPUP) != 0 ? "true" : "false");
    if (s_Last == body) {
        return;
    }
    s_Last = body;
    WriteLogLine(std::string("\"event\":\"window_state\",") + body + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("window_state");
}

// Brings the game's window to the front: SetForegroundWindow with the input of the foreground
// window's thread joined to the calling thread for the call (Windows refuses the call to a
// process that is not in front otherwise).
BOOL ActivateGameWindow(HWND hwnd) {
    const DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const DWORD ownThread = GetCurrentThreadId();
    const bool joined = foregroundThread != 0 && foregroundThread != ownThread &&
                        AttachThreadInput(foregroundThread, ownThread, TRUE) != FALSE;
    const BOOL ok = SetForegroundWindow(hwnd);
    if (joined) {
        AttachThreadInput(foregroundThread, ownThread, FALSE);
    }
    return ok;
}

// Captures a window into a 32-bit DIB: with clientOnly its client area as the screen shows it
// (BitBlt from the screen; a window on top would be captured instead), otherwise the whole
// window with PrintWindow (PW_RENDERFULLCONTENT). Computes an FNV-1a
// hash of the colour bytes and their mean, and saves the picture as <name>.png in the output
// folder when name is not empty. Runs on any thread; COM must be initialised for the PNG.
bool CaptureWindowPicture(HWND hwnd, bool clientOnly, const std::string& name, unsigned int& hash, double& mean) {
    hash = 2166136261u;
    mean = 0.0;
    RECT rect = {};
    if (clientOnly) {
        GetClientRect(hwnd, &rect);
    } else {
        GetWindowRect(hwnd, &rect);
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
        return false;
    }
    bool ok = false;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap != nullptr && bits != nullptr) {
        HGDIOBJ old = SelectObject(memory, bitmap);
        // PW_CLIENTONLY (1) | PW_RENDERFULLCONTENT (2).
        if (clientOnly) {
            // The client area as the screen shows it (PrintWindow gives black for the game's
            // Direct3D 9 window).
            POINT origin = {0, 0};
            ClientToScreen(hwnd, &origin);
            ok = BitBlt(memory, 0, 0, width, height, screen, origin.x, origin.y, SRCCOPY) != FALSE;
        } else {
            // PW_RENDERFULLCONTENT (2).
            ok = PrintWindow(hwnd, memory, 0x2u) != FALSE;
        }
        GdiFlush();
        uint8_t* pixels = static_cast<uint8_t*>(bits);
        const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
        unsigned long long sum = 0;
        for (size_t i = 0; i < count; ++i) {
            pixels[i * 4 + 3] = 0xFF;
            for (int c = 0; c < 3; ++c) {
                hash = (hash ^ pixels[i * 4 + c]) * 16777619u;
            }
            sum += pixels[i * 4] + pixels[i * 4 + 1] + pixels[i * 4 + 2];
        }
        mean = static_cast<double>(sum) / (3.0 * static_cast<double>(count));
        if (ok && !name.empty()) {
            SaveBgraPngWic(ResolveOutputPath(name + ".png"), static_cast<uint32_t>(width),
                           static_cast<uint32_t>(height), pixels);
        }
        SelectObject(memory, old);
    }
    if (bitmap != nullptr) {
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return ok;
}

struct InactiveWatch {
    HWND hwnd = nullptr;
    double seconds = 0.0;
    double every = 1.0;
    std::string capturePath;
    int stepOrder = 0;
};

DWORD WINAPI InactiveWatchThread(LPVOID param) {
    const InactiveWatch copy = *static_cast<InactiveWatch*>(param);
    delete static_cast<InactiveWatch*>(param);
    const InactiveWatch* const watch = &copy;
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const ULONGLONG start = GetTickCount64();
    const ULONGLONG total = static_cast<ULONGLONG>(watch->seconds * 1000.0);
    const ULONGLONG every = static_cast<ULONGLONG>(watch->every * 1000.0) > 50 ? static_cast<ULONGLONG>(watch->every * 1000.0) : 50;
    for (int index = 0;; ++index) {
        const ULONGLONG elapsed = GetTickCount64() - start;
        if (elapsed >= total) {
            break;
        }
        unsigned int hash = 0;
        double mean = 0.0;
        const bool ok = CaptureWindowPicture(watch->hwnd, true,
                                             watch->capturePath.empty() ? std::string()
                                                                        : watch->capturePath + "_" + std::to_string(index),
                                             hash, mean);
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"inactive_capture\",\"index\":%d,\"ms\":%llu,\"frames\":%d,"
                      "\"foreground_is_game\":%s,\"ok\":%s,\"hash\":\"%08x\",\"mean\":%.2f,\"step\":%d",
                      index, static_cast<unsigned long long>(elapsed), g_TotalFrames,
                      GetForegroundWindow() == watch->hwnd ? "true" : "false", ok ? "true" : "false", hash, mean,
                      watch->stepOrder);
        WriteLogLine(msg);
        CountGameEvent("inactive_capture");
        const ULONGLONG next = static_cast<ULONGLONG>(index + 1) * every;
        const ULONGLONG now = GetTickCount64() - start;
        if (next > now) {
            Sleep(static_cast<DWORD>((next < total ? next : total) - now));
        }
    }
    const BOOL ok = ActivateGameWindow(watch->hwnd);
    WriteLogLine("\"event\":\"window_action\",\"do\":\"reactivate\",\"ok\":" + std::string(ok ? "true" : "false") +
                 ",\"foreground_is_game\":" + (GetForegroundWindow() == watch->hwnd ? "true" : "false") +
                 ",\"frames\":" + std::to_string(g_TotalFrames) + ",\"step\":" + std::to_string(watch->stepOrder));
    CountGameEvent("window_reactivated");
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

// server_window_capture = <s> (FLServer): a thread of the probe finds FLServer's main window
// (the top-level window of this process with a status bar, msctls_statusbar32) and every that
// many real seconds logs `server_status_bar` with the status bar's panes (SB_GETPARTS, then
// SB_GETTEXTW of each, through SendMessageTimeout so that a busy window thread cannot hold the
// probe) and saves the window as server_window_<n>.png in the output folder (PrintWindow); the
// window is restored without activation first when it is minimised. Up to 40 captures.
// The status bar messages of commctrl.h, which the probe does not include.
constexpr UINT STATUS_GETPARTS = WM_USER + 6;

constexpr UINT STATUS_GETTEXTLENGTHW = WM_USER + 12;

constexpr UINT STATUS_GETTEXTW = WM_USER + 13;

struct ServerWindowFind {
    DWORD pid = 0;
    HWND frame = nullptr;
    HWND statusBar = nullptr;
};

BOOL CALLBACK FindServerStatusChild(HWND child, LPARAM param) {
    char cls[64] = {};
    GetClassNameA(child, cls, sizeof(cls));
    if (_stricmp(cls, "msctls_statusbar32") == 0) {
        *reinterpret_cast<HWND*>(param) = child;
        return FALSE;
    }
    return TRUE;
}

BOOL CALLBACK FindServerFrame(HWND hwnd, LPARAM param) {
    ServerWindowFind* find = reinterpret_cast<ServerWindowFind*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != find->pid) {
        return TRUE;
    }
    HWND status = nullptr;
    EnumChildWindows(hwnd, &FindServerStatusChild, reinterpret_cast<LPARAM>(&status));
    if (status == nullptr) {
        return TRUE;
    }
    find->frame = hwnd;
    find->statusBar = status;
    return FALSE;
}

DWORD WINAPI ServerWindowWatchThread(LPVOID) {
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const DWORD every = static_cast<DWORD>(g_Config.serverWindowCaptureSeconds * 1000.0);
    for (int index = 0; index < 40; ++index) {
        Sleep(every);
        ServerWindowFind find;
        find.pid = GetCurrentProcessId();
        EnumWindows(&FindServerFrame, reinterpret_cast<LPARAM>(&find));
        if (find.frame == nullptr) {
            WriteLogLine("\"event\":\"server_status_bar\",\"index\":" + std::to_string(index) + ",\"found\":false");
            continue;
        }
        if (IsIconic(find.frame)) {
            ShowWindow(find.frame, SW_SHOWNOACTIVATE);
            Sleep(300);
        }
        DWORD_PTR parts = 0;
        int rights[32] = {};
        SendMessageTimeoutW(find.statusBar, STATUS_GETPARTS, 32, reinterpret_cast<LPARAM>(rights), SMTO_ABORTIFHUNG,
                            1000, &parts);
        std::string panes;
        for (int part = 0; part < static_cast<int>(parts) && part < 32; ++part) {
            wchar_t textBuf[256] = {};
            DWORD_PTR lengthResult = 0;
            SendMessageTimeoutW(find.statusBar, STATUS_GETTEXTLENGTHW, static_cast<WPARAM>(part), 0, SMTO_ABORTIFHUNG,
                                1000, &lengthResult);
            if (LOWORD(lengthResult) < 255) {
                DWORD_PTR ignored = 0;
                SendMessageTimeoutW(find.statusBar, STATUS_GETTEXTW, static_cast<WPARAM>(part),
                                    reinterpret_cast<LPARAM>(textBuf), SMTO_ABORTIFHUNG, 1000, &ignored);
            }
            char utf8[512] = {};
            WideCharToMultiByte(CP_UTF8, 0, textBuf, -1, utf8, sizeof(utf8), nullptr, nullptr);
            panes += std::string(part == 0 ? "" : ",") + "{\"right\":" + std::to_string(rights[part]) +
                     ",\"text\":\"" + JsonEscape(utf8) + "\"}";
        }
        unsigned int hash = 0;
        double mean = 0.0;
        // The server has no output folder of its own: the pictures go beside its probe log.
        std::string name = "server_window_" + std::to_string(index);
        const size_t slash = g_LogPath.find_last_of("\\/");
        if (g_OutDir.empty() && slash != std::string::npos) {
            name = g_LogPath.substr(0, slash + 1) + name;
        }
        const bool ok = CaptureWindowPicture(find.frame, false, name, hash, mean);
        RECT rect = {};
        GetWindowRect(find.frame, &rect);
        WriteLogLine("\"event\":\"server_status_bar\",\"index\":" + std::to_string(index) +
                     ",\"found\":true,\"parts\":" + std::to_string(static_cast<int>(parts)) + ",\"panes\":[" + panes +
                     "],\"window\":[" + std::to_string(rect.left) + "," + std::to_string(rect.top) + "," +
                     std::to_string(rect.right) + "," + std::to_string(rect.bottom) + "],\"capture\":" +
                     (ok ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("server_status_bar");
    }
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

// The step `server_window` of a multiplayer client: a request in shared memory of this session
// (a named file mapping and event, no socket) that the server's probe answers on a thread of its
// own: it shows the window without activation when it is minimised, switches FLServer's view
// when another one is asked for (WM_COMMAND 32780 CMD_VIEW_STATUS_SUMMARY or 32781
// CMD_VIEW_CONSOLE; both toggle, so the command goes only when the other view is active: the
// summary form has no WS_THICKFRAME), waits 700 ms for the repaint, gives the window the
// request's size when it has one (SetWindowPos without activation, 500 ms more), scrolls the
// console to its end when asked, saves the window at the request's path (PrintWindow; with
// `tries` the brightest of that many captures) and logs `server_window`.
enum ServerWindowView { SERVER_VIEW_CURRENT = 0, SERVER_VIEW_SUMMARY = 1, SERVER_VIEW_CONSOLE = 2 };

constexpr int SERVER_WINDOW_REQUESTS = 8;

struct ServerWindowRequest {
    LONG view;
    LONG width;   // the window's size before the capture; 0: as it is
    LONG height;
    LONG scrollEnd;  // the console scrolled to its last line
    LONG tries;      // captures taken; the brightest is kept
    LONG command;    // a WM_COMMAND id posted to the frame before the capture; 0: none
    LONG commandWaitMs;
    char path[520];  // absolute, without the extension .png
};

// The visible top-level windows of this process.
std::vector<HWND> ProcessTopWindows() {
    std::vector<HWND> windows;
    EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
                reinterpret_cast<std::vector<HWND>*>(param)->push_back(hwnd);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows;
}

// `command` of a server_window request: the menu item's state after the frame has run its
// update handlers for the item's popup (WM_INITMENUPOPUP, as when the menu opens), then the
// command posted to the frame (MFC routes it to the active view first), then every top-level
// window of the process that is new after `commandWaitMs`: logged with class and title, the
// first saved as `<path>_command.png` (PrintWindow) and closed (WM_CLOSE), so that a dialog does
// not stay open. Logs `server_window_command`.
void RunServerWindowCommand(HWND frame, LONG command, LONG waitMs, const std::string& path) {
    std::string menuState = "\"not_found\"";
    HMENU menu = GetMenu(frame);
    const int popups = menu != nullptr ? GetMenuItemCount(menu) : 0;
    for (int index = 0; index < popups; ++index) {
        HMENU popup = GetSubMenu(menu, index);
        if (popup == nullptr || GetMenuState(popup, static_cast<UINT>(command), MF_BYCOMMAND) == static_cast<UINT>(-1)) {
            continue;
        }
        DWORD_PTR ignored = 0;
        SendMessageTimeoutA(frame, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(popup), MAKELPARAM(index, FALSE),
                            SMTO_ABORTIFHUNG, 1000, &ignored);
        const UINT state = GetMenuState(popup, static_cast<UINT>(command), MF_BYCOMMAND);
        char popupName[64] = {};
        GetMenuStringA(menu, static_cast<UINT>(index), popupName, sizeof(popupName), MF_BYPOSITION);
        menuState = std::string("{\"popup\":\"") + JsonEscape(popupName) + "\",\"grayed\":" +
                    ((state & (MF_GRAYED | MF_DISABLED)) != 0 ? "true" : "false") + "}";
        break;
    }
    const std::vector<HWND> before = ProcessTopWindows();
    PostMessageA(frame, WM_COMMAND, static_cast<WPARAM>(command), 0);
    Sleep(static_cast<DWORD>((std::max)(100L, waitMs)));
    std::string opened;
    HWND first = nullptr;
    for (HWND hwnd : ProcessTopWindows()) {
        if (std::find(before.begin(), before.end(), hwnd) != before.end()) {
            continue;
        }
        char cls[64] = {};
        char title[256] = {};
        GetClassNameA(hwnd, cls, sizeof(cls));
        GetWindowTextA(hwnd, title, sizeof(title));
        RECT rect = {};
        GetWindowRect(hwnd, &rect);
        opened += std::string(opened.empty() ? "" : ",") + "{\"class\":\"" + JsonEscape(cls) + "\",\"title\":\"" +
                  JsonEscape(title) + "\",\"width\":" + std::to_string(rect.right - rect.left) +
                  ",\"height\":" + std::to_string(rect.bottom - rect.top) + "}";
        if (first == nullptr) {
            first = hwnd;
        }
    }
    bool captured = false;
    if (first != nullptr) {
        unsigned int hash = 0;
        double mean = 0.0;
        captured = CaptureWindowPicture(first, false, path + "_command", hash, mean);
        PostMessageA(first, WM_CLOSE, 0, 0);
    }
    WriteLogLine("\"event\":\"server_window_command\",\"command\":" + std::to_string(command) + ",\"menu\":" + menuState +
                 ",\"wait_ms\":" + std::to_string(waitMs) + ",\"opened\":[" + opened + "],\"captured\":" +
                 (captured ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("server_window_command");
}

struct SharedServerWindowRequests {
    volatile LONG seq;  // the number of requests written; request n is in slot n % 8
    ServerWindowRequest requests[SERVER_WINDOW_REQUESTS];
};

constexpr const char* kSharedServerWindowName = "Local\\fl_probe_server_window";

constexpr const char* kServerWindowEventName = "Local\\fl_probe_server_window_request";

const char* ServerViewName(LONG view) {
    return view == SERVER_VIEW_SUMMARY ? "summary" : view == SERVER_VIEW_CONSOLE ? "console" : "current";
}

DWORD WINAPI ServerWindowRequestThread(LPVOID) {
    const HRESULT coInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                        sizeof(SharedServerWindowRequests), kSharedServerWindowName);
    HANDLE request = CreateEventA(nullptr, FALSE, FALSE, kServerWindowEventName);
    SharedServerWindowRequests* shared =
        mapping != nullptr ? static_cast<SharedServerWindowRequests*>(
                                 MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(SharedServerWindowRequests)))
                           : nullptr;
    if (shared == nullptr || request == nullptr) {
        WriteLogLine("\"event\":\"server_window_listen\",\"ok\":false");
        return 0;
    }
    WriteLogLine("\"event\":\"server_window_listen\",\"ok\":true");
    LONG done = 0;
    for (;;) {
        WaitForSingleObject(request, INFINITE);
        while (done < shared->seq) {
            const ServerWindowRequest wanted = shared->requests[done % SERVER_WINDOW_REQUESTS];
            ++done;
            ServerWindowFind find;
            find.pid = GetCurrentProcessId();
            EnumWindows(&FindServerFrame, reinterpret_cast<LPARAM>(&find));
            if (find.frame == nullptr) {
                WriteLogLine("\"event\":\"server_window\",\"seq\":" + std::to_string(done) + ",\"found\":false");
                CountGameEvent("server_window");
                continue;
            }
            if (IsIconic(find.frame)) {
                ShowWindow(find.frame, SW_SHOWNOACTIVATE);
                Sleep(300);
            }
            const LONG before =
                (GetWindowLongA(find.frame, GWL_STYLE) & WS_THICKFRAME) != 0 ? SERVER_VIEW_CONSOLE : SERVER_VIEW_SUMMARY;
            const bool switchView = wanted.view != SERVER_VIEW_CURRENT && wanted.view != before;
            if (switchView) {
                PostMessageA(find.frame, WM_COMMAND, wanted.view == SERVER_VIEW_SUMMARY ? 32780 : 32781, 0);
            }
            Sleep(700);
            if (wanted.width > 0 && wanted.height > 0) {
                SetWindowPos(find.frame, nullptr, 0, 0, wanted.width, wanted.height,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                Sleep(500);
            }
            if (wanted.scrollEnd) {
                // The console's rich edit control shows its last line.
                HWND edit = nullptr;
                EnumChildWindows(
                    find.frame,
                    [](HWND child, LPARAM param) -> BOOL {
                        char cls[64] = {};
                        GetClassNameA(child, cls, sizeof(cls));
                        if (_strnicmp(cls, "RichEdit", 8) != 0 || !IsWindowVisible(child)) {
                            return TRUE;
                        }
                        *reinterpret_cast<HWND*>(param) = child;
                        return FALSE;
                    },
                    reinterpret_cast<LPARAM>(&edit));
                DWORD_PTR ignored = 0;
                if (edit != nullptr) {
                    SendMessageTimeoutW(edit, WM_VSCROLL, SB_BOTTOM, 0, SMTO_ABORTIFHUNG, 1000, &ignored);
                }
            }
            if (wanted.command != 0) {
                RunServerWindowCommand(find.frame, wanted.command, wanted.commandWaitMs,
                                       std::string(wanted.path, strnlen(wanted.path, sizeof(wanted.path))));
            }
            const LONG after =
                (GetWindowLongA(find.frame, GWL_STYLE) & WS_THICKFRAME) != 0 ? SERVER_VIEW_CONSOLE : SERVER_VIEW_SUMMARY;
            // In the captures the summary form's controls and labels are not always all painted
            // (a part of them is covered by the form's background). Each try paints the whole
            // window again and captures it; the brightest try, the one with the most controls on
            // the dark background, is kept.
            const std::string path(wanted.path, strnlen(wanted.path, sizeof(wanted.path)));
            const int tries = (std::max)(1L, (std::min)(wanted.tries, 8L));
            unsigned int hash = 0;
            double mean = -1.0;
            int best = -1;
            bool ok = false;
            for (int attempt = 0; attempt < tries; ++attempt) {
                RedrawWindow(find.frame, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
                Sleep(400);
                unsigned int tryHash = 0;
                double tryMean = 0.0;
                const std::string tryName = tries == 1 ? path : path + "_try" + std::to_string(attempt);
                const bool tryOk = CaptureWindowPicture(find.frame, false, tryName, tryHash, tryMean);
                if (tryOk && tryMean > mean) {
                    mean = tryMean;
                    hash = tryHash;
                    best = attempt;
                    ok = true;
                }
            }
            if (tries > 1) {
                for (int attempt = 0; attempt < tries; ++attempt) {
                    const std::string tryFile = ResolveOutputPath(path + "_try" + std::to_string(attempt) + ".png");
                    if (attempt == best) {
                        ok = MoveFileExA(tryFile.c_str(), ResolveOutputPath(path + ".png").c_str(),
                                         MOVEFILE_REPLACE_EXISTING) != FALSE;
                    } else {
                        DeleteFileA(tryFile.c_str());
                    }
                }
            }
            RECT rect = {};
            GetWindowRect(find.frame, &rect);
            char hashText[16] = {};
            std::snprintf(hashText, sizeof(hashText), "%08x", hash);
            WriteLogLine("\"event\":\"server_window\",\"seq\":" + std::to_string(done) + ",\"found\":true,\"view_before\":\"" +
                         ServerViewName(before) + "\",\"view\":\"" + ServerViewName(after) + "\",\"switched\":" +
                         (switchView ? "true" : "false") + ",\"path\":\"" + JsonEscape(path + ".png") +
                         "\",\"ok\":" + (ok ? "true" : "false") + ",\"width\":" + std::to_string(rect.right - rect.left) +
                         ",\"height\":" + std::to_string(rect.bottom - rect.top) + ",\"hash\":\"" + hashText +
                         "\",\"best_try\":" + std::to_string(best) + ",\"mean\":" + std::to_string(mean) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("server_window");
        }
    }
    if (SUCCEEDED(coInit)) {
        CoUninitialize();
    }
    return 0;
}

void ServerWindowWatchTick() {
    static bool s_Listening = false;
    if (!s_Listening && g_ProbeRole == "server") {
        s_Listening = true;
        HANDLE listener = CreateThread(nullptr, 0, &ServerWindowRequestThread, nullptr, 0, nullptr);
        if (listener != nullptr) {
            CloseHandle(listener);
        }
    }
    static bool s_Started = false;
    if (s_Started || g_ProbeRole != "server" || g_Config.serverWindowCaptureSeconds <= 0.0) {
        return;
    }
    s_Started = true;
    HANDLE thread = CreateThread(nullptr, 0, &ServerWindowWatchThread, nullptr, 0, nullptr);
    if (thread != nullptr) {
        CloseHandle(thread);
    }
}

void HoverLogTick() {
    static const void* s_LastHover = reinterpret_cast<const void*>(1);
    if (!g_Config.logHover || g_ProbeRole == "server") {
        return;
    }
    ResolveWin3DAccess();
    if (!g_Win3D.ok) {
        return;
    }
    void* const hovered = *g_Win3D.hover;
    if (hovered == s_LastHover) {
        return;
    }
    s_LastHover = hovered;
    ControlInfo info;
    info.object = hovered;
    if (hovered != nullptr) {
        DescribeControl(info);
    }
    WriteLogLine("\"event\":\"hover\",\"name\":\"" + JsonEscape(info.name) + "\",\"class\":\"" +
                 JsonEscape(info.className) + "\",\"parent\":\"" + JsonEscape(info.parentName) + "\",\"x\":" +
                 std::to_string(g_VirtMouseX) + ",\"y\":" + std::to_string(g_VirtMouseY) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
    CountGameEvent(hovered != nullptr ? "hover" : "hover.none");
}

// ship_position_log = <ms>: every that many real milliseconds a `ship_pos` trace line with the
// player ship's position (`pos`, metres) and the wall clock (`wall_ms`, UTC milliseconds, from
// GetSystemTimePreciseAsFileTime, which the virtual clock does not touch), so that the client's
// and the server's samples can be put on one time line. The client reads its own ship
// (IObjInspect::GetPosition), the server and single player the first player's ship
// (pub::Player::GetShip, pub::SpaceObj::GetLocation). Nothing is written without a ship.
void ShipPositionLogTick() {
    static ULONGLONG s_Last = 0;
    if (g_Config.shipPositionLogMs <= 0) {
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (s_Last != 0 && now - s_Last < static_cast<ULONGLONG>(g_Config.shipPositionLogMs)) {
        return;
    }
    float pos[3] = {};
    float vel[3] = {};
    bool hasVel = false;
    unsigned int id = 0;
    if (g_ProbeRole == "client") {
        if (!ReadClientShipPosition(pos)) {
            return;
        }
    } else {
        float rot[9] = {};
        if (!ResolveTraceExports() || g_TraceFns.getShip(GamePlayerId(), id) != 0 || id == 0 ||
            g_TraceFns.getLocation(id, pos, rot) != 0) {
            return;
        }
        float angular[3] = {};
        hasVel = g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(id, vel, angular) == 0;
    }
    s_Last = now;
    FILETIME ft = {};
    GetSystemTimePreciseAsFileTime(&ft);
    const unsigned long long ticks = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    const double wallMs = static_cast<double>(ticks / 10ULL - 11644473600000000ULL) / 1000.0;
    char msg[260];
    int n = std::snprintf(msg, sizeof(msg), "\"event\":\"ship_pos\",\"side\":\"%s\",\"id\":%u,\"wall_ms\":%.3f,"
                          "\"pos\":[%.2f,%.2f,%.2f]",
                          g_ProbeRole == "client" ? "client" : "server", id, wallMs, pos[0], pos[1], pos[2]);
    // The server's copy: its velocity (pub::SpaceObj::GetMotion).
    if (hasVel && n > 0 && n < static_cast<int>(sizeof(msg))) {
        std::snprintf(msg + n, sizeof(msg) - n, ",\"vel\":[%.2f,%.2f,%.2f]", vel[0], vel[1], vel[2]);
    }
    WriteTraceLine(msg);
}

}  // namespace

// The client's half: writes the request and signals the server's probe.
void RunServerWindowStep(const ProbeStep& step) {
    const std::string viewName = ToLower(StepValue(step, "view", "current"));
    const LONG view = viewName == "summary" ? SERVER_VIEW_SUMMARY : viewName == "console" ? SERVER_VIEW_CONSOLE
                                                                                           : SERVER_VIEW_CURRENT;
    std::string path = ResolveOutputPath(StepValue(step, "path", "server_window.png"));
    const size_t dot = path.find_last_of('.');
    const size_t slash = path.find_last_of("\\/");
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        path.erase(dot);
    }
    bool ok = false;
    LONG seq = 0;
    HANDLE mapping = OpenFileMappingA(FILE_MAP_WRITE, FALSE, kSharedServerWindowName);
    HANDLE request = OpenEventA(EVENT_MODIFY_STATE, FALSE, kServerWindowEventName);
    if (mapping != nullptr && request != nullptr && path.size() < sizeof(ServerWindowRequest::path)) {
        SharedServerWindowRequests* shared = static_cast<SharedServerWindowRequests*>(
            MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(SharedServerWindowRequests)));
        if (shared != nullptr) {
            ServerWindowRequest& slot = shared->requests[shared->seq % SERVER_WINDOW_REQUESTS];
            slot.view = view;
            slot.width = 0;
            slot.height = 0;
            std::sscanf(StepValue(step, "size").c_str(), "%ld , %ld", &slot.width, &slot.height);
            slot.scrollEnd = ToLower(StepValue(step, "scroll")) == "end" ? 1 : 0;
            slot.tries = std::atol(StepValue(step, "tries", "1").c_str());
            slot.command = std::strtol(StepValue(step, "command", "0").c_str(), nullptr, 0);
            slot.commandWaitMs = std::atol(StepValue(step, "command_wait", "1500").c_str());
            std::memset(slot.path, 0, sizeof(slot.path));
            std::memcpy(slot.path, path.data(), path.size());
            MemoryBarrier();
            seq = InterlockedIncrement(&shared->seq);
            ok = SetEvent(request) != FALSE;
            UnmapViewOfFile(shared);
        }
    }
    if (mapping != nullptr) {
        CloseHandle(mapping);
    }
    if (request != nullptr) {
        CloseHandle(request);
    }
    WriteLogLine("\"event\":\"server_window_request\",\"step\":" + std::to_string(step.order) + ",\"view\":\"" +
                 ServerViewName(view) + "\",\"path\":\"" + JsonEscape(path + ".png") + "\",\"seq\":" + std::to_string(seq) +
                 ",\"ok\":" + (ok ? "true" : "false"));
}

// The step `window`: do = minimize (ShowWindow SW_MINIMIZE), restore (SW_RESTORE), activate_plain
// (SetForegroundWindow alone), clear_clip (ClipCursor(NULL)), deactivate
// (the taskbar window becomes the foreground window) or activate (the game's window again, with
// the input of the foreground window's thread joined for the call).
// Logged as `window_action` with the result and the foreground window afterwards.
void RunWindowStep(const ProbeStep& step) {
    const std::string what = ToLower(Trim(StepValue(step, "do")));
    HWND hwnd = ResolveMainWindow();
    BOOL ok = FALSE;
    if (hwnd != nullptr) {
        if (what == "minimize") {
            ok = ShowWindow(hwnd, SW_MINIMIZE);
        } else if (what == "restore") {
            ok = ShowWindow(hwnd, SW_RESTORE);
        } else if (what == "deactivate") {
            g_RealActivation = true;
            // The taskbar; when Windows refuses it, again with the input of the taskbar's
            // thread joined to this one.
            HWND tray = FindWindowA("Shell_TrayWnd", nullptr);
            ok = tray != nullptr && SetForegroundWindow(tray);
            if (tray != nullptr && GetForegroundWindow() == hwnd) {
                const DWORD trayThread = GetWindowThreadProcessId(tray, nullptr);
                const DWORD ownThread = GetCurrentThreadId();
                const bool joined = trayThread != 0 && AttachThreadInput(ownThread, trayThread, TRUE) != FALSE;
                ok = SetForegroundWindow(tray);
                if (joined) {
                    AttachThreadInput(ownThread, trayThread, FALSE);
                }
            }
            ok = ok && GetForegroundWindow() != hwnd;
        } else if (what == "activate_plain") {
            // SetForegroundWindow alone, which Windows refuses to a process that is not in
            // front (the window may still be activated without coming to the front).
            ok = SetForegroundWindow(hwnd);
        } else if (what == "clear_clip") {
            ok = ClipCursor(nullptr);
        } else if (what == "activate") {
            ok = ActivateGameWindow(hwnd);
        }
    }
    const double reactivateAfter = std::atof(StepValue(step, "reactivate_after").c_str());
    if (hwnd != nullptr && what == "deactivate" && reactivateAfter > 0.0) {
        InactiveWatch* watch = new InactiveWatch;
        watch->hwnd = hwnd;
        watch->seconds = reactivateAfter;
        const double every = std::atof(StepValue(step, "capture_every").c_str());
        watch->every = every > 0.0 ? every : 1.0;
        watch->capturePath = Trim(StepValue(step, "capture_path"));
        watch->stepOrder = step.order;
        HANDLE thread = CreateThread(nullptr, 0, &InactiveWatchThread, watch, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        } else {
            delete watch;
        }
    }
    WriteLogLine("\"event\":\"window_action\",\"do\":\"" + JsonEscape(what) + "\",\"ok\":" + (ok ? "true" : "false") +
                 ",\"foreground_is_game\":" + (GetForegroundWindow() == hwnd ? "true" : "false") + ",\"step\":" +
                 std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("window_action");
}

void ServerSideTick() {
    InstallProjectileCount();
    ClientReportTick();
    HoverLogTick();
    ThrottleLogTick();
    WindowLogTick();
    ShipPositionLogTick();
    ServerWindowWatchTick();
    TestPluginsTick();
    if (g_ProbeRole != "client") {
        KeepRandomPopulationOff();
        KeepPlayerInvulnerable();
        StoryTick();
        LaunchCopyWatchTick();
        SolarSpawnTick();
        if (g_ProbeRole == "server") {
            KeepFdumpHooked();
            DynamicSolarsTick();
            DestroySolarsTick();
            DestroyGroupsTick();
        }
        WatchObjectsTick();
    }
    ReadValuesTick();
}

}  // namespace probe
