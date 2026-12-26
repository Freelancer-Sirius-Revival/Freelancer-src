// server_tests.cpp -- Missile guidance trace and missile test, spawned solar test and projectile counts.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Missile guidance trace and missile test (server role)
// ---------------------------------------------------------------------------
//
// missile_trace = true or missile_test = <launches> hook three of Server.dll's Common.dll imports.
// In Server.dll only CSrvGuided::Seek calls PhySys::AddToVelocity and
// PhySys::AddToAngularVelocityOS, so each call is one steering call of the missile whose object it
// passes (CSimple::GetID gives the id). A PhySys::Update call after which the system's IVP time
// (PhySys::GetCurrentTime) has moved ran a physics step. Trace lines:
// - `missile_step`, per physics step and tracked missile: the steering calls since the missile's
//   previous step (`ang_calls`, `vel_calls`), the IVP time the step advanced (`step_dt`), the turn
//   rate in rad/s after the step (`turn`), the rate the last turn call asked for (`turn_cmd`) and
//   the length of their difference (`turn_err`), the speed after the step (`speed`), the speed at
//   the last velocity call (`speed_call`) and the speed it asked for (`speed_cmd`), the IVP time
//   since the missile's first steering call (`age`), the angle between nose and velocity (`nose_vel_deg`) and the distance to the test's crate
//   (`dist`, -1 for a missile the test did not fire).
// - `missile_frame`, per server frame while a missile is tracked: real milliseconds since the
//   previous frame (`frame_ms`), the PhySys::Update calls and the sum of their dt, the physics
//   steps and the steering calls of the frame.
// - `missile_end`, when the missile is gone: its age, steps, the nearest distance to the crate
//   and whether the crate is gone too (the explosion of a hit destroys it).
// The missile test (MissileTestTick) gives the first player's ship a missile launcher while it is
// docked (pub::Player::SetShipAndLoadout: missile_test_loadout with missile_test_launcher on
// missile_test_hardpoint and missile_test_ammo_count rounds of missile_test_ammo in the hold). From
// missile_test_delay seconds after the launch is complete (the server closes the bay doors), every
// missile_test_interval seconds: the previous crate goes, pub::SpaceObj::CreateLoot places a crate
// missile_test_range metres from the ship, missile_test_angle degrees from its nose towards its x
// axis, moving at missile_test_target_speed along the ship's y axis; IServerImpl::SetTarget locks
// every gun of the ship on it and IServerImpl::FireWeapon fires all of them at a point straight
// ahead, as a client's fire request does (only a seeking munition leaves a launcher on a client's
// shot).
// With missile_test_object the target is the object of that nickname instead of a crate.

namespace {

// Totals over every traced missile, reported by missile_test_done: the missiles that ended, the
// hits among them, the largest turn rate after a physics step and the steps whose turn rate is
// above missile_test_max_turn by more than 0.001 rad/s.
struct MissileTotals {
    int ended = 0;
    int hits = 0;
    double maxTurn = 0.0;
    int turnOverSteps = 0;
};

MissileTotals g_MissileTotals;

struct MtVec3 {
    float x;
    float y;
    float z;
};

struct MtIvpTime {
    float base;
    float offset;
};

// pub::SpaceObj::LootInfo (src/include/Server/SpaceObjInfo.h).
struct MtLootInfo {
    unsigned int systemId;
    unsigned int equipArchId;
    unsigned int nameId;
    unsigned int ownerObjId;
    float velocity[3];
    float position[3];
    float orientation[9];
    float angularVelocity[3];
    unsigned int units;
    float hitPtsScale;
    unsigned char canAiTractor;
    unsigned char mission;
    unsigned int markForPlayer;
};

// The first word of a std::vector: an allocator word in the original, which never reads it, and the
// container proxy in the decomp (_ITERATOR_DEBUG_LEVEL=1). A checked iterator of a vector without
// a proxy ends the process when it is dereferenced, so a vector built here gets one.
struct MtVectorProxy {
    const void* container;
    const void* firstIterator;
};

// EquipDesc and EquipDescVector (src/include/Common/EquipDesc.h).
struct MtEquipDesc {
    unsigned char cached;
    unsigned short id;
    unsigned int archId;
    const char* hardpoint;  // CacheString
    unsigned char equipped;
    float health;
    int count;
    bool mission;
    unsigned int owner;
};
static_assert(sizeof(MtEquipDesc) == 0x20, "EquipDesc is 0x20 bytes");

struct MtEquipDescVector {
    const MtVectorProxy* proxy;
    MtEquipDesc* begin;
    MtEquipDesc* end;
    MtEquipDesc* cap;
};

// FireWeaponInfo and SetTargetInfo (src/include/Server/IServerTypes.h); the game's
// std::vector<unsigned short> has the original's layout (one word, then first, last and end;
// see MtVectorProxy), of which IServerImpl::FireWeapon reads first and last.
struct MtFireWeaponInfo {
    unsigned int objectId;
    float targetPos[3];
    const MtVectorProxy* proxy;
    unsigned short* first;
    unsigned short* last;
    unsigned short* end;
};

struct MtSetTargetInfo {
    unsigned int objectId;
    unsigned short subObjId;
    unsigned short pad06;
    unsigned int targetObjectId;
    unsigned short targetSubObjId;
    unsigned short pad0e;
};

using FnPhySysUpdate = void(__cdecl*)(unsigned int systemId, float dt);

using FnPhySysAdd = void(__cdecl*)(void* object, const MtVec3& delta);

using FnPhySysGetVector = MtVec3(__cdecl*)(const void* object);

using FnPhySysGetTime = MtIvpTime(__cdecl*)(unsigned int systemId);

// Exported member functions, called through __fastcall with a dummy edx (thiscall: this in ecx,
// the callee pops the stack arguments).
using FnSimpleGetId = const unsigned int*(__fastcall*)(const void* self, void* edx);

using FnVectorMember = void(__fastcall*)(void* self, void* edx);

using FnServerRequest = void(__fastcall*)(void* self, void* edx, unsigned int player, const void* info);

using FnIdByName = int(__cdecl*)(unsigned int& out, const char* name);

using FnGetLoadout = int(__cdecl*)(MtEquipDescVector& out, const unsigned int& loadoutId);

using FnSetShipAndLoadout = int(__cdecl*)(const unsigned int& player, unsigned int shipArch,
                                          const MtEquipDescVector& loadout);

using FnCreateLoot = int(__cdecl*)(unsigned int& outId, const MtLootInfo& info);

using FnDestroyObject = int(__cdecl*)(unsigned int id, int destroyType);

struct MissileExports {
    FnPhySysUpdate realUpdate = nullptr;
    FnPhySysAdd realAddToVelocity = nullptr;
    FnPhySysAdd realAddToAngularVelocityOS = nullptr;
    FnPhySysGetVector getVelocity = nullptr;
    FnPhySysGetVector getAngularVelocityOS = nullptr;
    FnPhySysGetTime getCurrentTime = nullptr;
    FnSimpleGetId getId = nullptr;
};

struct TrackedMissile {
    ULONGLONG startMs = 0;
    unsigned int target = 0;  // the test's crate; 0 for a missile the test did not fire
    int angCalls = 0;         // steering calls since the missile's previous physics step
    int velCalls = 0;
    double turnCmd[3] = {};   // world-space turn rate the last turn call asked for
    double speedCall = 0.0;   // speed at the last velocity call
    double speedCmd = 0.0;    // speed the last velocity call asked for
    double age = 0.0;         // IVP time of the steps since the first steering call
    int steps = 0;
    double minDist = -1.0;
};

struct MissileFrame {
    LONGLONG lastQpc = 0;
    int updates = 0;
    double updateDt = 0.0;
    int steps = 0;
    int angCalls = 0;
    int velCalls = 0;
};

MissileExports g_Missile;

std::map<unsigned int, TrackedMissile> g_TrackedMissiles;

MissileFrame g_MissileFrame;

unsigned int g_MissileTestTarget = 0;  // the crate of the latest launch

ULONGLONG g_MissileTestLaunchMs = 0;    // when the latest launch was

double Length3(const double v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// World = rotation * object space; the rotation is pub::SpaceObj::GetLocation's row-major matrix.
void RotateToWorld(const float rot[9], const double local[3], double out[3]) {
    for (int row = 0; row < 3; ++row) {
        out[row] = rot[row * 3 + 0] * local[0] + rot[row * 3 + 1] * local[1] + rot[row * 3 + 2] * local[2];
    }
}

TrackedMissile* TrackedMissileOf(const void* object) {
    const unsigned int id = *g_Missile.getId(object, nullptr);
    auto found = g_TrackedMissiles.find(id);
    if (found == g_TrackedMissiles.end()) {
        TrackedMissile missile;
        missile.startMs = GetTickCount64();
        // A missile that steers within 2 s of the test's launch is the test's.
        missile.target = missile.startMs - g_MissileTestLaunchMs < 2000 ? g_MissileTestTarget : 0;
        found = g_TrackedMissiles.emplace(id, missile).first;
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"missile_tracked\",\"id\":%u,\"target\":%u", id,
                      missile.target);
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_tracked");
    }
    return &found->second;
}

void __cdecl HookAddToAngularVelocityOS(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getAngularVelocityOS(object);
    const double wanted[3] = {static_cast<double>(current.x) + delta.x,
                              static_cast<double>(current.y) + delta.y,
                              static_cast<double>(current.z) + delta.z};
    float pos[3] = {};
    float rot[9] = {};
    const unsigned int id = *g_Missile.getId(object, nullptr);
    if (g_TraceFns.getLocation(id, pos, rot) == 0) {
        RotateToWorld(rot, wanted, missile->turnCmd);
    }
    ++missile->angCalls;
    ++g_MissileFrame.angCalls;
    g_Missile.realAddToAngularVelocityOS(object, delta);
}

void __cdecl HookAddToVelocity(void* object, const MtVec3& delta) {
    TrackedMissile* const missile = TrackedMissileOf(object);
    const MtVec3 current = g_Missile.getVelocity(object);
    const double now[3] = {current.x, current.y, current.z};
    const double wanted[3] = {now[0] + delta.x, now[1] + delta.y, now[2] + delta.z};
    missile->speedCall = Length3(now);
    missile->speedCmd = Length3(wanted);
    ++missile->velCalls;
    ++g_MissileFrame.velCalls;
    g_Missile.realAddToVelocity(object, delta);
}

// One physics step done: a `missile_step` line per tracked missile that still exists.
void TraceMissileSteps(double stepDt) {
    for (auto& entry : g_TrackedMissiles) {
        const unsigned int id = entry.first;
        TrackedMissile& missile = entry.second;
        float pos[3] = {};
        float rot[9] = {};
        float vel[3] = {};
        float ang[3] = {};
        if (g_TraceFns.getLocation(id, pos, rot) != 0 || g_TraceFns.getMotion(id, vel, ang) != 0) {
            continue;
        }
        ++missile.steps;
        missile.age += stepDt;
        const double turn[3] = {ang[0], ang[1], ang[2]};
        const double velocity[3] = {vel[0], vel[1], vel[2]};
        const double speed = Length3(velocity);
        const double turnRate = Length3(turn);
        g_MissileTotals.maxTurn = (std::max)(g_MissileTotals.maxTurn, turnRate);
        if (turnRate > g_Config.missileTestMaxTurn + 1e-3) {
            ++g_MissileTotals.turnOverSteps;
        }
        const double turnErr[3] = {turn[0] - missile.turnCmd[0], turn[1] - missile.turnCmd[1],
                                   turn[2] - missile.turnCmd[2]};
        const double nose[3] = {-rot[2], -rot[5], -rot[8]};
        double noseVelDeg = 0.0;
        if (speed > 0.0) {
            const double cosine = (nose[0] * velocity[0] + nose[1] * velocity[1] + nose[2] * velocity[2]) /
                                  (Length3(nose) * speed);
            noseVelDeg = std::acos((std::max)(-1.0, (std::min)(1.0, cosine))) * 57.29577951308232;
        }
        double dist = -1.0;
        float targetPos[3] = {};
        float targetRot[9] = {};
        if (missile.target != 0 && g_TraceFns.getLocation(missile.target, targetPos, targetRot) == 0) {
            const double offset[3] = {static_cast<double>(targetPos[0]) - pos[0],
                                      static_cast<double>(targetPos[1]) - pos[1],
                                      static_cast<double>(targetPos[2]) - pos[2]};
            dist = Length3(offset);
            if (missile.minDist < 0.0 || dist < missile.minDist) {
                missile.minDist = dist;
            }
        }
        char msg[640];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_step\",\"id\":%u,\"ang_calls\":%d,\"vel_calls\":%d,\"step_dt\":%.5f,"
                      "\"turn\":%.5f,\"turn_cmd\":%.5f,\"turn_err\":%.5f,\"speed\":%.4f,\"speed_call\":%.4f,"
                      "\"speed_cmd\":%.4f,\"age\":%.4f,\"nose_vel_deg\":%.4f,\"dist\":%.2f",
                      id, missile.angCalls, missile.velCalls, stepDt, turnRate,
                      missile.angCalls > 0 ? Length3(missile.turnCmd) : -1.0,
                      missile.angCalls > 0 ? Length3(turnErr) : -1.0, speed,
                      missile.velCalls > 0 ? missile.speedCall : -1.0,
                      missile.velCalls > 0 ? missile.speedCmd : -1.0, missile.age, noseVelDeg,
                      dist);
        WriteTraceLine(msg);
        missile.angCalls = 0;
        missile.velCalls = 0;
    }
}

void __cdecl HookPhySysUpdate(unsigned int systemId, float dt) {
    const MtIvpTime before = g_Missile.getCurrentTime(systemId);
    g_Missile.realUpdate(systemId, dt);
    const MtIvpTime after = g_Missile.getCurrentTime(systemId);
    ++g_MissileFrame.updates;
    g_MissileFrame.updateDt += dt;
    const double stepDt = (static_cast<double>(after.base) - before.base) +
                          (static_cast<double>(after.offset) - before.offset);
    if (after.base == before.base && after.offset == before.offset) {
        return;
    }
    ++g_MissileFrame.steps;
    TraceMissileSteps(stepDt);
}

// rc_trace = true (server): Server.dll's calls of PhySys::RCBegin (CSrvGameObject::EnterSystem:
// a player's ship enters a system as a copy, seeded with the server's position and velocity)
// and PhySys::RCSet (CStarSystem::SPObjUpdate: a position report of the owner) as `rc_begin`
// (`id`, `pos`, `vel`) and `rc_set` (`id`, `pos`, `ts`, the report's timestamp) trace lines with
// the wall clock.
using FnRcBegin = void(__cdecl*)(void* object, const float* pos, const float* vel, const float* orient,
                                 const float* angular);

using FnRcSet = void(__cdecl*)(void* object, const float* pos, const float* orient, double time);

FnRcBegin g_RealRcBegin = nullptr;

FnRcSet g_RealRcSet = nullptr;

FnSimpleGetId g_RcGetId = nullptr;

unsigned int RcObjectId(void* object) {
    if (object == nullptr || g_RcGetId == nullptr) {
        return 0;
    }
    __try {
        const unsigned int* id = g_RcGetId(object, nullptr);
        return id != nullptr ? *id : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// The server's copy of a launching ship (rc_trace): every RCBegin starts a watch of 3 s of real
// time. The axis is the copy's forward axis (-z of pub::SpaceObj::GetLocation's orientation) at
// the first server tick after the seed; `along` is a position's offset from the seed along it.
// The first RCSet of the ship writes the log line `rc_handover` (`id`, `gap_m`: distance from the
// seed to the first report, `along_m`, `ts`: the report's timestamp, `after_ms`: wall time since
// the seed, `seed`, `forward`: the axis). Every server tick reads the copy's position; at the
// end `launch_copy` (`id`, `back_m`: the largest drop of `along` below the furthest point
// reached, `tick_back_m`: the largest backward step between two ticks, `end_along_m`, `ticks`).
struct LaunchCopyWatch {
    unsigned int id = 0;
    double startMs = 0.0;
    float seed[3] = {};
    float forward[3] = {};
    bool hasAxis = false;
    bool reported = false;
    float firstReport[3] = {};
    double firstTs = 0.0;
    double firstAfterMs = 0.0;
    double maxAlong = 0.0;
    double lastAlong = 0.0;
    double backMax = 0.0;
    double tickBackMax = 0.0;
    int ticks = 0;
};

std::vector<LaunchCopyWatch> g_LaunchCopyWatches;

constexpr double LAUNCH_COPY_WATCH_MS = 3000.0;

double LaunchCopyAlong(const LaunchCopyWatch& watch, const float* pos) {
    double along = 0.0;
    for (int axis = 0; axis < 3; ++axis) {
        along += (static_cast<double>(pos[axis]) - watch.seed[axis]) * watch.forward[axis];
    }
    return along;
}

void WriteRcHandover(const LaunchCopyWatch& watch) {
    double gapSq = 0.0;
    for (int axis = 0; axis < 3; ++axis) {
        const double d = static_cast<double>(watch.firstReport[axis]) - watch.seed[axis];
        gapSq += d * d;
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"rc_handover\",\"id\":%u,\"gap_m\":%.2f,\"along_m\":%.2f,\"ts\":%.4f,\"after_ms\":%.1f,"
                  "\"seed\":[%.2f,%.2f,%.2f],\"forward\":[%.5f,%.5f,%.5f]",
                  watch.id, std::sqrt(gapSq), LaunchCopyAlong(watch, watch.firstReport), watch.firstTs,
                  watch.firstAfterMs, watch.seed[0], watch.seed[1], watch.seed[2], watch.forward[0],
                  watch.forward[1], watch.forward[2]);
    WriteLogLine(msg);
}

void StartLaunchCopyWatch(unsigned int id, const float* pos, double wallMs) {
    if (id == 0) {
        return;
    }
    LaunchCopyWatch watch;
    watch.id = id;
    watch.startMs = wallMs;
    std::copy(pos, pos + 3, watch.seed);
    g_LaunchCopyWatches.push_back(watch);
}

void NoteLaunchCopyReport(unsigned int id, const float* pos, double time, double wallMs) {
    for (LaunchCopyWatch& watch : g_LaunchCopyWatches) {
        if (watch.id != id || watch.reported) {
            continue;
        }
        watch.reported = true;
        std::copy(pos, pos + 3, watch.firstReport);
        watch.firstTs = time;
        watch.firstAfterMs = wallMs - watch.startMs;
        if (watch.hasAxis) {
            WriteRcHandover(watch);
        }
    }
}

void __cdecl HookRcBegin(void* object, const float* pos, const float* vel, const float* orient,
                         const float* angular) {
    char msg[260];
    const unsigned int id = RcObjectId(object);
    const double wallMs = WallClockMs();
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"rc_begin\",\"id\":%u,\"wall_ms\":%.3f,\"pos\":[%.2f,%.2f,%.2f],\"vel\":[%.2f,%.2f,%.2f]",
                  id, wallMs, pos[0], pos[1], pos[2], vel[0], vel[1], vel[2]);
    WriteTraceLine(msg);
    StartLaunchCopyWatch(id, pos, wallMs);
    g_RealRcBegin(object, pos, vel, orient, angular);
}

void __cdecl HookRcSet(void* object, const float* pos, const float* orient, double time) {
    char msg[260];
    const unsigned int id = RcObjectId(object);
    const double wallMs = WallClockMs();
    std::snprintf(msg, sizeof(msg), "\"event\":\"rc_set\",\"id\":%u,\"wall_ms\":%.3f,\"pos\":[%.2f,%.2f,%.2f],\"ts\":%.4f",
                  id, wallMs, pos[0], pos[1], pos[2], time);
    WriteTraceLine(msg);
    NoteLaunchCopyReport(id, pos, time, wallMs);
    g_RealRcSet(object, pos, orient, time);
}

// The frame's `missile_frame` line and the `missile_end` of every missile that is gone.
void TraceMissileFrame() {
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    const double frameMs = g_MissileFrame.lastQpc != 0
                               ? static_cast<double>(now.QuadPart - g_MissileFrame.lastQpc) * 1000.0 / g_QpcFrequency
                               : 0.0;
    g_MissileFrame.lastQpc = now.QuadPart;
    if (!g_TrackedMissiles.empty()) {
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_frame\",\"frame_ms\":%.3f,\"updates\":%d,\"update_dt\":%.5f,\"steps\":%d,"
                      "\"ang_calls\":%d,\"vel_calls\":%d,\"missiles\":%u",
                      frameMs, g_MissileFrame.updates, g_MissileFrame.updateDt, g_MissileFrame.steps,
                      g_MissileFrame.angCalls, g_MissileFrame.velCalls,
                      static_cast<unsigned int>(g_TrackedMissiles.size()));
        WriteTraceLine(msg);
    }
    g_MissileFrame.updates = 0;
    g_MissileFrame.updateDt = 0.0;
    g_MissileFrame.steps = 0;
    g_MissileFrame.angCalls = 0;
    g_MissileFrame.velCalls = 0;

    for (auto it = g_TrackedMissiles.begin(); it != g_TrackedMissiles.end();) {
        float pos[3] = {};
        float rot[9] = {};
        if (g_TraceFns.getLocation(it->first, pos, rot) == 0) {
            ++it;
            continue;
        }
        const TrackedMissile& missile = it->second;
        const bool targetGone = missile.target != 0 && g_TraceFns.getLocation(missile.target, pos, rot) != 0;
        char msg[300];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"missile_end\",\"id\":%u,\"age_s\":%.3f,\"steps\":%d,\"min_dist\":%.2f,\"target\":%u,"
                      "\"target_gone\":%s",
                      it->first, static_cast<double>(GetTickCount64() - missile.startMs) / 1000.0, missile.steps,
                      missile.minDist, missile.target, targetGone ? "true" : "false");
        WriteTraceLine(msg);
        WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("missile_end");
        ++g_MissileTotals.ended;
        if (targetGone) {
            ++g_MissileTotals.hits;
            CountGameEvent("missile_hit");
        }
        it = g_TrackedMissiles.erase(it);
    }
}

enum class MissileTestState { WaitDocked, WaitSpace, Firing, Done };

// Set when the server closes the doors of a bay, which it does when a launch is complete.
volatile LONG g_BayClosed = 0;

struct MissileTest {
    MissileTestState state = MissileTestState::WaitDocked;
    ULONGLONG nextMs = 0;
    int launches = 0;
    unsigned int launcherArch = 0;
    unsigned int ammoArch = 0;
};

MissileTest g_MissileTest;

// Gives the docked player's ship the test loadout; false when something is missing.
bool EquipMissileTestShip(unsigned int playerId) {
    HMODULE server = GetModuleHandleA("server.dll");
    HMODULE common = GetModuleHandleA("common.dll");
    const auto getLoadoutId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetLoadoutID@pub@@YAHAAIPBD@Z"));
    const auto getEquipmentId = reinterpret_cast<FnIdByName>(GetProcAddress(server, "?GetEquipmentID@pub@@YAHAAIPBD@Z"));
    const auto getLoadout = reinterpret_cast<FnGetLoadout>(
        GetProcAddress(server, "?GetLoadout@pub@@YAHAAUEquipDescVector@@ABI@Z"));
    const auto getShipArch = reinterpret_cast<FnPlayerGetId>(GetProcAddress(server, "?GetShipID@Player@pub@@YAHABIAAI@Z"));
    const auto setShipAndLoadout = reinterpret_cast<FnSetShipAndLoadout>(
        GetProcAddress(server, "?SetShipAndLoadout@Player@pub@@YAHABIIABUEquipDescVector@@@Z"));
    const auto destroyVector = reinterpret_cast<FnVectorMember>(GetProcAddress(common, "??1EquipDescVector@@QAE@XZ"));
    const auto cargoBay = reinterpret_cast<const char* const*>(
        GetProcAddress(common, "?CARGO_BAY_HP_NAME@EquipDesc@@2UCacheString@@B"));
    if (!getLoadoutId || !getEquipmentId || !getLoadout || !getShipArch || !setShipAndLoadout ||
        !destroyVector || !cargoBay) {
        WriteLogLine("\"event\":\"missile_test_setup\",\"ok\":false,\"detail\":\"exports\"");
        return false;
    }
    unsigned int loadoutId = 0;
    unsigned int shipArch = 0;
    const int loadoutResult = getLoadoutId(loadoutId, g_Config.missileTestLoadout.c_str());
    const int launcherResult = getEquipmentId(g_MissileTest.launcherArch, g_Config.missileTestLauncher.c_str());
    const int ammoResult = getEquipmentId(g_MissileTest.ammoArch, g_Config.missileTestAmmo.c_str());
    const int shipResult = getShipArch(playerId, shipArch);
    MtEquipDescVector loadout = {};
    const int getResult = loadoutResult == 0 ? getLoadout(loadout, loadoutId) : -1;
    std::vector<MtEquipDesc> items;
    if (loadout.begin != nullptr) {
        items.assign(loadout.begin, loadout.end);
    }
    destroyVector(&loadout, nullptr);
    bool mounted = false;
    for (MtEquipDesc& item : items) {
        if (item.hardpoint != nullptr && _stricmp(item.hardpoint, g_Config.missileTestHardpoint.c_str()) == 0) {
            item.archId = g_MissileTest.launcherArch;
            mounted = true;
        }
    }
    MtEquipDesc ammo = {};
    ammo.archId = g_MissileTest.ammoArch;
    ammo.hardpoint = *cargoBay;
    ammo.health = 1.0f;
    ammo.count = g_Config.missileTestAmmoCount;
    items.push_back(ammo);
    MtEquipDescVector changed = {};
    changed.begin = items.data();
    changed.end = items.data() + items.size();
    changed.cap = changed.end;
    const MtVectorProxy changedProxy = {&changed, nullptr};
    changed.proxy = &changedProxy;
    const bool ready = loadoutResult == 0 && launcherResult == 0 && ammoResult == 0 && shipResult == 0 &&
                       getResult == 0 && mounted;
    const int setResult = ready ? setShipAndLoadout(playerId, shipArch, changed) : -1;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_test_setup\",\"ok\":%s,\"loadout\":%d,\"launcher\":%d,\"ammo\":%d,\"ship\":%d,"
                  "\"get_loadout\":%d,\"mounted\":%s,\"items\":%u,\"set\":%d",
                  (ready && setResult == 0) ? "true" : "false", loadoutResult, launcherResult, ammoResult,
                  shipResult, getResult, mounted ? "true" : "false", static_cast<unsigned int>(items.size()),
                  setResult);
    WriteLogLine(msg);
    WriteTraceLine(msg);
    return ready && setResult == 0;
}

// One launch from the player's ship (see the section comment).
void LaunchTestMissile(unsigned int playerId, unsigned int ship, unsigned int system) {
    HMODULE server = GetModuleHandleA("server.dll");
    const auto createLoot = reinterpret_cast<FnCreateLoot>(
        GetProcAddress(server, "?CreateLoot@SpaceObj@pub@@YAHAAIABULootInfo@12@@Z"));
    const auto destroyObject = reinterpret_cast<FnDestroyObject>(
        GetProcAddress(server, "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z"));
    const auto setTarget = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?SetTarget@IServerImpl@@UAEXIABUSetTargetInfo@@@Z"));
    const auto fireWeapon = reinterpret_cast<FnServerRequest>(
        GetProcAddress(server, "?FireWeapon@IServerImpl@@UAEXIABUFireWeaponInfo@@@Z"));
    void* const serverImpl = reinterpret_cast<void*>(GetProcAddress(server, "g_Server"));
    if (!createLoot || !destroyObject || !setTarget || !fireWeapon || !serverImpl) {
        WriteLogLine("\"event\":\"missile_launch\",\"ok\":false,\"detail\":\"exports\"");
        return;
    }
    if (g_MissileTestTarget != 0 && g_Config.missileTestObject.empty()) {
        destroyObject(g_MissileTestTarget, 0);  // DESTROY_VANISH
        g_MissileTestTarget = 0;
    }
    float shipPos[3] = {};
    float rot[9] = {};
    if (g_TraceFns.getLocation(ship, shipPos, rot) != 0) {
        return;
    }
    const double nose[3] = {-rot[2], -rot[5], -rot[8]};
    const double side[3] = {rot[0], rot[3], rot[6]};
    const double up[3] = {rot[1], rot[4], rot[7]};
    const double angle = g_Config.missileTestAngle * 0.017453292519943295;
    MtLootInfo crate = {};
    crate.systemId = system;
    crate.equipArchId = g_MissileTest.ammoArch;
    crate.units = 1;
    crate.hitPtsScale = 1.0f;
    crate.orientation[0] = crate.orientation[4] = crate.orientation[8] = 1.0f;
    for (int axis = 0; axis < 3; ++axis) {
        const double direction = std::cos(angle) * nose[axis] + std::sin(angle) * side[axis];
        crate.position[axis] = static_cast<float>(shipPos[axis] + g_Config.missileTestRange * direction);
        crate.velocity[axis] = static_cast<float>(g_Config.missileTestTargetSpeed * up[axis]);
    }
    unsigned int crateId = 0;
    int lootResult = 0;
    if (g_Config.missileTestObject.empty()) {
        lootResult = createLoot(crateId, crate);
    } else {
        const auto createId = reinterpret_cast<FnCreateIdProbe>(
            GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
        crateId = createId != nullptr ? createId(g_Config.missileTestObject.c_str()) : 0;
    }
    g_MissileTestTarget = lootResult == 0 ? crateId : 0;

    // Every equipment id up to 255 locks on the crate and fires; of the fired ones only a missile
    // launcher launches anything (a gun fires nothing on a client's shot).
    std::vector<unsigned short> ids;
    for (unsigned short id = 2; id < 256; ++id) {
        ids.push_back(id);
    }
    for (unsigned short id : ids) {
        MtSetTargetInfo lock = {};
        lock.objectId = ship;
        lock.subObjId = id;
        lock.targetObjectId = crateId;
        lock.targetSubObjId = 1;  // SUBOBJ_ID_ROOT
        setTarget(serverImpl, nullptr, playerId, &lock);
    }
    MtFireWeaponInfo fire = {};
    fire.objectId = ship;
    for (int axis = 0; axis < 3; ++axis) {
        fire.targetPos[axis] = static_cast<float>(shipPos[axis] + 10000.0 * nose[axis]);
    }
    MtVectorProxy fireProxy = {&fire.proxy, nullptr};
    fire.proxy = &fireProxy;
    fire.first = ids.data();
    fire.last = ids.data() + ids.size();
    fire.end = fire.last;
    // The ship's own rounds before and after the shot.
    auto enumerateShipCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
        GetProcAddress(server, "?EnumerateCargo@SpaceObj@pub@@YAHABIAAUCCargoEnumerator@2@@Z"));
    if (enumerateShipCargo == nullptr) {
        enumerateShipCargo = reinterpret_cast<FnPlayerEnumerateCargo>(
            GetProcAddress(server, "?EnumerateCargo@SpaceObj@pub@@YAHABIAAUCargoEnumerator@2@@Z"));
    }
    auto shipRounds = [&]() {
        CargoCollector shipCargo;
        if (enumerateShipCargo == nullptr || enumerateShipCargo(ship, shipCargo) != 0) {
            return -2;
        }
        for (const auto& item : shipCargo.items) {
            if (item.first == g_MissileTest.ammoArch) {
                return item.second;
            }
        }
        return -1;
    };
    const int shipRoundsBefore = shipRounds();
    g_MissileTestLaunchMs = GetTickCount64();
    fireWeapon(serverImpl, nullptr, playerId, &fire);
    const int shipRoundsAfter = shipRounds();
    ++g_MissileTest.launches;
    char msg[512];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_launch\",\"n\":%d,\"ship\":%u,\"ship_pos\":[%.2f,%.2f,%.2f],\"target\":%u,"
                  "\"target_pos\":[%.2f,%.2f,%.2f],\"loot\":%d,\"range\":%.1f,\"angle\":%.1f,\"target_speed\":%.1f,"
                  "\"rounds_before\":%d,\"rounds_after\":%d",
                  g_MissileTest.launches, ship, shipPos[0], shipPos[1], shipPos[2], crateId, crate.position[0],
                  crate.position[1], crate.position[2], lootResult, g_Config.missileTestRange,
                  g_Config.missileTestAngle, g_Config.missileTestTargetSpeed, shipRoundsBefore, shipRoundsAfter);
    WriteTraceLine(msg);
    WriteLogLine(std::string(msg) + ",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("missile_launch");
}

void MissileTestTick() {
    if (g_Config.missileTestLaunches <= 0 || g_MissileTest.state == MissileTestState::Done ||
        !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    unsigned int system = 0;
    unsigned int base = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (g_TraceFns.getSystem(playerId, system) != 0) {
        system = 0;
    }
    if (g_TraceFns.getBase(playerId, base) != 0) {
        base = 0;
    }
    const ULONGLONG nowMs = GetTickCount64();
    switch (g_MissileTest.state) {
    case MissileTestState::WaitDocked:
        if (base != 0) {
            g_MissileTest.state = EquipMissileTestShip(playerId) ? MissileTestState::WaitSpace : MissileTestState::Done;
        }
        break;
    case MissileTestState::WaitSpace:
        if (ship != 0 && base == 0 && g_BayClosed != 0) {
            g_MissileTest.state = MissileTestState::Firing;
            g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestDelay * 1000.0);
        }
        break;
    case MissileTestState::Firing:
        if (ship == 0 || base != 0 || nowMs < g_MissileTest.nextMs) {
            break;
        }
        if (g_MissileTest.launches >= g_Config.missileTestLaunches) {
            g_MissileTest.state = MissileTestState::Done;
            char done[320];
            std::snprintf(done, sizeof(done),
                          "\"event\":\"missile_test_done\",\"launches\":%d,\"ended\":%d,\"hits\":%d,\"max_turn\":%.5f,"
                          "\"turn_limit\":%.5f,\"turn_over_steps\":%d,\"frame\":%d",
                          g_MissileTest.launches, g_MissileTotals.ended, g_MissileTotals.hits, g_MissileTotals.maxTurn,
                          g_Config.missileTestMaxTurn, g_MissileTotals.turnOverSteps, g_TotalFrames);
            WriteLogLine(done);
            CountGameEvent("missile_test_done");
            break;
        }
        LaunchTestMissile(playerId, ship, system);
        g_MissileTest.nextMs = nowMs + static_cast<ULONGLONG>(g_Config.missileTestInterval * 1000.0);
        break;
    case MissileTestState::Done:
        break;
    }
}

}  // namespace

// Server.dll's imports, once its module is patched (PatchMultiplayerImports).
void InstallMissileHooks(HMODULE serverDll) {
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    g_Missile.getVelocity = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetVelocity@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getAngularVelocityOS = reinterpret_cast<FnPhySysGetVector>(
        GetProcAddress(common, "?GetAngularVelocityOS@PhySys@@YA?AVVector@@PBUCObject@@@Z"));
    g_Missile.getCurrentTime = reinterpret_cast<FnPhySysGetTime>(
        GetProcAddress(common, "?GetCurrentTime@PhySys@@YA?AVIVP_Time@@I@Z"));
    g_Missile.getId = reinterpret_cast<FnSimpleGetId>(GetProcAddress(common, "?GetID@CSimple@@QBEABIXZ"));
    const bool resolved = ResolveTraceExports() && g_Missile.getVelocity && g_Missile.getAngularVelocityOS &&
                          g_Missile.getCurrentTime && g_Missile.getId;
    bool update = false;
    bool velocity = false;
    bool angular = false;
    if (resolved) {
        update = PatchModuleIat(serverDll, "Common.dll", "?Update@PhySys@@YAXIM@Z",
                                reinterpret_cast<void*>(&HookPhySysUpdate),
                                reinterpret_cast<void**>(&g_Missile.realUpdate));
        velocity = PatchModuleIat(serverDll, "Common.dll", "?AddToVelocity@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                  reinterpret_cast<void*>(&HookAddToVelocity),
                                  reinterpret_cast<void**>(&g_Missile.realAddToVelocity));
        angular = PatchModuleIat(serverDll, "Common.dll",
                                 "?AddToAngularVelocityOS@PhySys@@YAXPAUCObject@@ABVVector@@@Z",
                                 reinterpret_cast<void*>(&HookAddToAngularVelocityOS),
                                 reinterpret_cast<void**>(&g_Missile.realAddToAngularVelocityOS));
    }
    char msg[200];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"missile_hooks\",\"exports\":%s,\"update\":%s,\"add_velocity\":%s,\"add_angular\":%s",
                  resolved ? "true" : "false", update ? "true" : "false", velocity ? "true" : "false",
                  angular ? "true" : "false");
    WriteLogLine(msg);
}

void LaunchCopyWatchTick() {
    if (g_LaunchCopyWatches.empty() || !ResolveTraceExports() || g_TraceFns.getLocation == nullptr) {
        return;
    }
    const double now = WallClockMs();
    for (size_t index = 0; index < g_LaunchCopyWatches.size();) {
        LaunchCopyWatch& watch = g_LaunchCopyWatches[index];
        float pos[3] = {};
        float rot[9] = {};
        const bool found = g_TraceFns.getLocation(watch.id, pos, rot) == 0;
        if (found && !watch.hasAxis) {
            watch.forward[0] = -rot[2];
            watch.forward[1] = -rot[5];
            watch.forward[2] = -rot[8];
            watch.hasAxis = true;
            if (watch.reported) {
                WriteRcHandover(watch);
            }
        }
        if (found) {
            const double along = LaunchCopyAlong(watch, pos);
            if (watch.ticks > 0) {
                watch.tickBackMax = (std::max)(watch.tickBackMax, watch.lastAlong - along);
            }
            watch.maxAlong = (std::max)(watch.maxAlong, along);
            watch.backMax = (std::max)(watch.backMax, watch.maxAlong - along);
            watch.lastAlong = along;
            ++watch.ticks;
        }
        if (found && now - watch.startMs < LAUNCH_COPY_WATCH_MS) {
            ++index;
            continue;
        }
        char msg[260];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"launch_copy\",\"id\":%u,\"back_m\":%.2f,\"tick_back_m\":%.2f,\"end_along_m\":%.2f,"
                      "\"ticks\":%d,\"gone\":%s",
                      watch.id, watch.backMax, watch.tickBackMax, watch.lastAlong, watch.ticks,
                      found ? "false" : "true");
        WriteLogLine(msg);
        g_LaunchCopyWatches.erase(g_LaunchCopyWatches.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void InstallRcTraceHooks(HMODULE serverDll) {
    HMODULE common = GetModuleHandleA("common.dll");
    if (common != nullptr) {
        g_RcGetId = reinterpret_cast<FnSimpleGetId>(GetProcAddress(common, "?GetID@CSimple@@QBEABIXZ"));
    }
    const bool begin = PatchModuleIat(serverDll, "Common.dll",
                                      "?RCBegin@PhySys@@YAXPAUCSimple@@ABVVector@@1ABVQuaternion@@1@Z",
                                      reinterpret_cast<void*>(&HookRcBegin),
                                      reinterpret_cast<void**>(&g_RealRcBegin));
    const bool set = PatchModuleIat(serverDll, "Common.dll",
                                    "?RCSet@PhySys@@YAXPAUCSimple@@ABVVector@@ABVQuaternion@@N@Z",
                                    reinterpret_cast<void*>(&HookRcSet), reinterpret_cast<void**>(&g_RealRcSet));
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"rc_trace_hooks\",\"begin\":%s,\"set\":%s,\"get_id\":%s",
                  begin ? "true" : "false", set ? "true" : "false", g_RcGetId != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

void MissileTick() {
    if (g_Missile.realUpdate == nullptr) {
        return;
    }
    TraceMissileFrame();
    MissileTestTick();
}

// ---------------------------------------------------------------------------
// Spawned solar test (solar_spawn) and projectile counts per owner (projectile_count)
// ---------------------------------------------------------------------------
//
// solar_spawn = true (the server role and single player): once the first player's ship is in
// space and slower than solar_spawn_speed m/s, at the latest solar_spawn_wait real seconds after
// the launch, the server spawns a solar with the calls of a random mission's solar
// (CRmRuntimeMachine::SpawnSolar): pub::Reputation::Alloc, SetAffiliation with
// solar_spawn_faction and SetAttitude solar_spawn_attitude (-1) towards the player's reputation (pub::Player::GetRep);
// pub::SpaceObj::CreateSolar with solar_spawn_arch, solar_spawn_loadout, solar_spawn_hitpts and
// the nickname solar_spawn_nickname, solar_spawn_distance metres ahead of the ship along its
// flight (along its nose when it is at rest) and solar_spawn_side metres along its x axis;
// pub::AI::SubmitState with a
// CSetPersonalityParams (state graph NOTHING as LEADER, ValueSet with the default
// Personality of Common.dll's constructor). Logged as `solar_spawn` with every result and the
// object id. solar_spawn_seconds later `solar_test_done` has the server's beams of the solar,
// the FIREWEAPON packets for it, the size of its CREATESOLAR packets and the player's hull and
// shield at the spawn and at the end.
// Packets (server role, from the packet hook): a CREATESOLAR (wire id 0x0242) or FIREWEAPON
// (0x0102) whose object id, the dword after the id, is the solar's: `solar_create_packet` with
// the size, and the count `solar_fireweapon` (first five logged).
// projectile_count = true (and solar_spawn, every role): the Init entry of Common.dll's CBeam
// vtable (CProjectile::Init, which CBeam does not override) is replaced; each beam is counted
// under its owner id (CProjectile::GetOwner, after Init). The owner CreateID(solar_spawn_nickname)
// counts as `solar_projectile` (first five logged). `projectile_summary` at the quit lists the
// owners with their counts.

namespace {

using FnRepAlloc = int(__cdecl*)(int& rep, const void* name, const void* shortName);

using FnRepSetAffiliation = int(__cdecl*)(const int& rep, const unsigned int& group);

using FnRepSetAttitude = int(__cdecl*)(const int& rep, const int& other, float attitude);

using FnPlayerGetRep = int(__cdecl*)(const unsigned int& player, int& rep);

using FnCreateSolar = int(__cdecl*)(unsigned int& outId, const void* info);

using FnSubmitState = int(__cdecl*)(unsigned int obj, void* op);

using FnGetStateGraph = int(__cdecl*)(const char* name, int graphType);

using FnThiscallNoArgs = void(__fastcall*)(void* self, void* edx);

using FnProjectileInit = void(__fastcall*)(void* self, void* edx, const void* parms);

using FnProjectileOwner = const unsigned int*(__fastcall*)(const void* self, void* edx);

// pub::SpaceObj::SolarInfo (src/include/Server/SpaceObjInfo.h).
struct MtSolarInfo {
    unsigned int controllerId;
    unsigned int solarArchId;
    unsigned int systemId;
    float position[3];
    float orientation[9];
    unsigned int loadoutId;
    unsigned int costume[4];
    unsigned int costumeAccessory[8];
    int costumeAccessoryCount;
    int vibeGroupId;
    unsigned int voiceId;
    unsigned int dockingBaseId;
    unsigned char visitValue;
    int hitPts;
    char nickname[0x44];
    unsigned int markPlayerId;
};
static_assert(sizeof(MtSolarInfo) == 208, "SolarInfo size");

// CSetPersonalityParams (src/include/Common/DirectiveOps.h): CBaseOp (vtable, type, priority),
// then these members; the embedded Personality follows. The buffer is larger than the struct.
constexpr size_t kPersonalityParamsStateGraph = 0x0C;

constexpr size_t kPersonalityParamsContentCallback = 0x10;

constexpr size_t kPersonalityParamsDirectiveCallback = 0x14;

constexpr size_t kPersonalityParamsSetPersonality = 0x18;

enum class SolarSpawnState { WaitSpace, WaitSlow, Spawned, Done };

struct SolarSpawnTest {
    SolarSpawnState state = SolarSpawnState::WaitSpace;
    ULONGLONG launchMs = 0;
    ULONGLONG spawnMs = 0;
    unsigned int objectId = 0;
    float hullAtSpawn = -1.0f;
    float shieldAtSpawn = -1.0f;
    int rep = 0;
    int playerRep = 0;
    ULONGLONG lastWatchMs = 0;
    volatile ULONGLONG firstShotMs = 0;
    unsigned int lastTarget = 0xFFFFFFFFu;
};

SolarSpawnTest g_SolarSpawn;

struct ProjectileCounts {
    bool hookTried = false;
    FnProjectileInit realInit = nullptr;
    FnProjectileOwner getOwner = nullptr;
    unsigned int solarId = 0;  // CreateID(solar_spawn_nickname)
    std::map<unsigned int, int> perOwner;
    volatile LONG solarFireWeapon = 0;
    volatile LONG solarCreatePackets = 0;
    unsigned long solarCreateSize = 0;
};

ProjectileCounts g_Projectiles;

unsigned int SolarSpawnObjectId() {
    if (g_Projectiles.solarId != 0) {
        return g_Projectiles.solarId;
    }
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    if (createId != nullptr) {
        g_Projectiles.solarId = createId(g_Config.solarSpawnNickname.c_str());
    }
    return g_Projectiles.solarId;
}

void __fastcall HookProjectileInit(void* self, void* edx, const void* parms) {
    g_Projectiles.realInit(self, edx, parms);
    const unsigned int owner = *g_Projectiles.getOwner(self, nullptr);
    EnterCriticalSection(&g_Lock);
    const int count = ++g_Projectiles.perOwner[owner];
    LeaveCriticalSection(&g_Lock);
    if (count == 1) {
        WriteLogLine("\"event\":\"projectile_owner\",\"owner\":" + std::to_string(owner) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
    if (owner != 0 && owner == SolarSpawnObjectId()) {
        CountGameEvent("solar_projectile");
        if (count <= 5) {
            WriteLogLine("\"event\":\"solar_projectile\",\"owner\":" + std::to_string(owner) + ",\"n\":" +
                         std::to_string(count) + ",\"frame\":" + std::to_string(g_TotalFrames));
        }
    }
}

void ReadShipHealth(unsigned int ship, float& hull, float& shield) {
    hull = -1.0f;
    shield = -1.0f;
    float maximum = 0.0f;
    bool up = false;
    if (ship == 0 || g_TraceFns.getHealth == nullptr || g_TraceFns.getHealth(ship, hull, maximum) != 0) {
        hull = -1.0f;
    }
    if (ship == 0 || g_TraceFns.getShieldHealth == nullptr ||
        g_TraceFns.getShieldHealth(ship, shield, maximum, up) != 0) {
        shield = -1.0f;
    }
}

// The spawn of the section comment; false when an export is missing or a call fails.
bool SpawnTestSolar(unsigned int playerId, unsigned int ship, unsigned int system) {
    HMODULE server = GetModuleHandleA("server.dll");
    HMODULE common = GetModuleHandleA("common.dll");
    const auto repAlloc = reinterpret_cast<FnRepAlloc>(GetProcAddress(server, "?Alloc@Reputation@pub@@YAHAAHABUFmtStr@@1@Z"));
    const auto repSetAffiliation = reinterpret_cast<FnRepSetAffiliation>(
        GetProcAddress(server, "?SetAffiliation@Reputation@pub@@YAHABHABI@Z"));
    const auto repSetAttitude = reinterpret_cast<FnRepSetAttitude>(
        GetProcAddress(server, "?SetAttitude@Reputation@pub@@YAHABH0M@Z"));
    const auto playerGetRep = reinterpret_cast<FnPlayerGetRep>(GetProcAddress(server, "?GetRep@Player@pub@@YAHABIAAH@Z"));
    const auto repGetGroup = reinterpret_cast<FnIdByName>(
        GetProcAddress(server, "?GetReputationGroup@Reputation@pub@@YAHAAIPBD@Z"));
    const auto createSolar = reinterpret_cast<FnCreateSolar>(
        GetProcAddress(server, "?CreateSolar@SpaceObj@pub@@YAHAAIABUSolarInfo@12@@Z"));
    const auto submitState = reinterpret_cast<FnSubmitState>(
        GetProcAddress(server, "?SubmitState@AI@pub@@YA?AW4OpRtype@12@IPAVCBaseOp@12@@Z"));
    const auto getStateGraph = reinterpret_cast<FnGetStateGraph>(
        GetProcAddress(common, "?GetStateGraph@StateGraph@pub@@YAHPBDW4Type@12@@Z"));
    const auto paramsCtor = reinterpret_cast<FnThiscallNoArgs>(
        GetProcAddress(common, "??0CSetPersonalityParams@AI@pub@@QAE@XZ"));
    const auto createId = reinterpret_cast<FnCreateIdProbe>(GetProcAddress(common, "?CreateID@@YAIPBD@Z"));
    if (!repAlloc || !repSetAffiliation || !repSetAttitude || !playerGetRep || !repGetGroup || !createSolar || !submitState ||
        !getStateGraph || !paramsCtor || !createId) {
        WriteGameEvent("\"event\":\"solar_spawn\",\"ok\":false,\"detail\":\"exports\"");
        return false;
    }
    float shipPos[3] = {};
    float rot[9] = {};
    if (g_TraceFns.getLocation(ship, shipPos, rot) != 0) {
        return false;
    }

    // FmtStr: list head, mad-lib id, 14 counters; all zero is the empty string.
    unsigned char emptyName[24] = {};
    int rep = 0;
    const int allocResult = repAlloc(rep, emptyName, emptyName);
    unsigned int group = 0;
    const int groupResult = repGetGroup(group, g_Config.solarSpawnFaction.c_str());
    const int affiliationResult = groupResult == 0 ? repSetAffiliation(rep, group) : -1;
    int playerRep = 0;
    const int getRepResult = playerGetRep(playerId, playerRep);
    const int attitudeResult = getRepResult == 0 ? repSetAttitude(rep, playerRep, (float)g_Config.solarSpawnAttitude) : -1;

    // Ahead along the ship's flight (its nose when it is at rest), then sideways along its x axis.
    double forward[3] = {-rot[2], -rot[5], -rot[8]};
    const double side[3] = {rot[0], rot[3], rot[6]};
    float linear[3] = {};
    float angular[3] = {};
    if (g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(ship, linear, angular) == 0) {
        const double speed = std::sqrt(linear[0] * linear[0] + linear[1] * linear[1] + linear[2] * linear[2]);
        if (speed > 1.0) {
            for (int axis = 0; axis < 3; ++axis) {
                forward[axis] = linear[axis] / speed;
            }
        }
    }
    MtSolarInfo info = {};
    info.solarArchId = createId(g_Config.solarSpawnArch.c_str());
    info.loadoutId = createId(g_Config.solarSpawnLoadout.c_str());
    info.systemId = system;
    for (int axis = 0; axis < 3; ++axis) {
        info.position[axis] = g_Config.solarSpawnAtSet
                                  ? g_Config.solarSpawnAt[axis]
                                  : static_cast<float>(shipPos[axis] + g_Config.solarSpawnDistance * forward[axis] +
                                                       g_Config.solarSpawnSide * side[axis]);
    }
    info.orientation[0] = info.orientation[4] = info.orientation[8] = 1.0f;
    info.vibeGroupId = rep;
    info.hitPts = g_Config.solarSpawnHitPts;
    strncpy_s(info.nickname, g_Config.solarSpawnNickname.c_str(), _TRUNCATE);
    unsigned int objectId = 0;
    const int createResult = createSolar(objectId, &info);

    int stateResult = -1;
    int stateGraph = -1;
    if (createResult == 0) {
        alignas(16) static unsigned char params[0x4000];
        std::memset(params, 0, sizeof(params));
        paramsCtor(params, nullptr);
        stateGraph = getStateGraph("NOTHING", 0);  // pub::StateGraph::LEADER
        std::memcpy(params + kPersonalityParamsStateGraph, &stateGraph, 4);
        std::memset(params + kPersonalityParamsContentCallback, 0, 4);
        std::memset(params + kPersonalityParamsDirectiveCallback, 0, 4);
        params[kPersonalityParamsSetPersonality] = 1;
        stateResult = submitState(objectId, params);
    }
    g_SolarSpawn.objectId = createResult == 0 ? objectId : 0;
    g_SolarSpawn.rep = rep;
    g_SolarSpawn.playerRep = playerRep;
    ReadShipHealth(ship, g_SolarSpawn.hullAtSpawn, g_SolarSpawn.shieldAtSpawn);
    const bool ok = allocResult == 0 && affiliationResult == 0 && attitudeResult == 0 && createResult == 0 &&
                    stateResult == 0;
    const double distance = std::sqrt(std::pow(info.position[0] - shipPos[0], 2.0) +
                                      std::pow(info.position[1] - shipPos[1], 2.0) +
                                      std::pow(info.position[2] - shipPos[2], 2.0));
    char msg[900];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"solar_spawn\",\"ok\":%s,\"object\":%u,\"expected_id\":%u,\"arch\":\"%s\",\"loadout\":\"%s\","
                  "\"pos\":[%.1f,%.1f,%.1f],\"ship_pos\":[%.1f,%.1f,%.1f],\"ship_vel\":[%.1f,%.1f,%.1f],"
                  "\"forward\":[%.3f,%.3f,%.3f],\"fixed_place\":%s,\"distance\":%.1f,\"rep\":%d,\"player_rep\":%d,\"alloc\":%d,"
                  "\"group\":%d,\"affiliation\":%d,\"get_rep\":%d,\"attitude\":%d,\"create\":%d,\"state_graph\":%d,\"submit_state\":%d,"
                  "\"hull\":%.1f,\"shield\":%.1f,\"frame\":%d",
                  ok ? "true" : "false", objectId, SolarSpawnObjectId(), g_Config.solarSpawnArch.c_str(),
                  g_Config.solarSpawnLoadout.c_str(), info.position[0], info.position[1], info.position[2], shipPos[0],
                  shipPos[1], shipPos[2], linear[0], linear[1], linear[2], forward[0], forward[1], forward[2],
                  g_Config.solarSpawnAtSet ? "true" : "false", distance, rep, playerRep, allocResult, groupResult,
                  affiliationResult, getRepResult, attitudeResult,
                  createResult, stateGraph, stateResult, g_SolarSpawn.hullAtSpawn, g_SolarSpawn.shieldAtSpawn,
                  g_TotalFrames);
    WriteGameEvent(msg);
    CountGameEvent("solar_spawn");
    return ok;
}

// solar_watch = <s>: every that many real seconds after the spawn, `solar_state` with what the
// server knows about the solar and the first player's ship: their distance, the ship's speed,
// the solar's target (pub::SpaceObj::GetTarget), the solar's attitude towards the player's
// reputation and back (pub::Reputation::GetAttitude), whether the solar is alive, its beams and
// FIREWEAPON packets so far and the seconds of the first shot. A change of the solar's target is
// logged at once as `solar_target`.
void SolarWatchTick(unsigned int ship, ULONGLONG nowMs) {
    if (g_Config.solarWatchSeconds <= 0.0 || g_SolarSpawn.objectId == 0) {
        return;
    }
    using FnGetAttitude = int(__cdecl*)(const int& a, const int& b, float& out);
    using FnExistsAndAlive = int(__cdecl*)(unsigned int obj);
    HMODULE server = GetModuleHandleA("server.dll");
    const auto getAttitude =
        reinterpret_cast<FnGetAttitude>(GetProcAddress(server, "?GetAttitude@Reputation@pub@@YAHABH0AAM@Z"));
    const auto existsAndAlive =
        reinterpret_cast<FnExistsAndAlive>(GetProcAddress(server, "?ExistsAndAlive@SpaceObj@pub@@YAHI@Z"));
    const unsigned int solar = g_SolarSpawn.objectId;
    unsigned int target = 0;
    if (g_TraceFns.getTarget(solar, target) != 0) {
        target = 0;
    }
    const bool targetChanged = target != g_SolarSpawn.lastTarget;
    const bool due = nowMs - g_SolarSpawn.lastWatchMs >= static_cast<ULONGLONG>(g_Config.solarWatchSeconds * 1000.0);
    if (!targetChanged && !due) {
        return;
    }
    float solarPos[3] = {};
    float shipPos[3] = {};
    float rot[9] = {};
    const bool haveSolar = g_TraceFns.getLocation(solar, solarPos, rot) == 0;
    const bool haveShip = ship != 0 && g_TraceFns.getLocation(ship, shipPos, rot) == 0;
    double distance = -1.0;
    if (haveSolar && haveShip) {
        distance = std::sqrt(std::pow(solarPos[0] - shipPos[0], 2.0) + std::pow(solarPos[1] - shipPos[1], 2.0) +
                             std::pow(solarPos[2] - shipPos[2], 2.0));
    }
    float linear[3] = {};
    float angular[3] = {};
    double speed = -1.0;
    if (ship != 0 && g_TraceFns.getMotion(ship, linear, angular) == 0) {
        speed = std::sqrt(linear[0] * linear[0] + linear[1] * linear[1] + linear[2] * linear[2]);
    }
    float attitude = 0.0f;
    float reverse = 0.0f;
    const int attitudeResult = getAttitude != nullptr ? getAttitude(g_SolarSpawn.rep, g_SolarSpawn.playerRep, attitude) : -99;
    const int reverseResult = getAttitude != nullptr ? getAttitude(g_SolarSpawn.playerRep, g_SolarSpawn.rep, reverse) : -99;
    const int alive = existsAndAlive != nullptr ? existsAndAlive(solar) : -99;
    EnterCriticalSection(&g_Lock);
    const auto beamsIt = g_Projectiles.perOwner.find(solar);
    const int beams = beamsIt == g_Projectiles.perOwner.end() ? 0 : beamsIt->second;
    LeaveCriticalSection(&g_Lock);
    const ULONGLONG firstShot = g_SolarSpawn.firstShotMs;
    char msg[640];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"%s\",\"after_spawn_s\":%.2f,\"distance\":%.1f,\"ship_pos\":[%.1f,%.1f,%.1f],"
                  "\"ship_speed\":%.1f,\"target\":%u,\"target_is_ship\":%s,\"attitude\":%.2f,\"attitude_result\":%d,"
                  "\"reverse_attitude\":%.2f,\"alive\":%d,\"beams\":%d,\"fireweapon\":%ld,\"first_shot_s\":%.2f,\"frame\":%d",
                  targetChanged ? "solar_target" : "solar_state",
                  static_cast<double>(nowMs - g_SolarSpawn.spawnMs) / 1000.0, distance, shipPos[0], shipPos[1], shipPos[2],
                  speed, target, (target != 0 && target == ship) ? "true" : "false", attitude, attitudeResult, reverse, alive,
                  beams, g_Projectiles.solarFireWeapon,
                  firstShot != 0 ? static_cast<double>(firstShot - g_SolarSpawn.spawnMs) / 1000.0 : -1.0, g_TotalFrames);
    (void)reverseResult;
    WriteGameEvent(msg);
    if (targetChanged) {
        CountGameEvent("solar_target");
    }
    g_SolarSpawn.lastTarget = target;
    g_SolarSpawn.lastWatchMs = nowMs;
}

}  // namespace

void InstallProjectileCount() {
    if (g_Projectiles.hookTried || !(g_Config.projectileCount || g_Config.solarSpawn)) {
        return;
    }
    HMODULE common = GetModuleHandleA("common.dll");
    if (common == nullptr) {
        return;
    }
    g_Projectiles.hookTried = true;
    void* const init = reinterpret_cast<void*>(GetProcAddress(common, "?Init@CProjectile@@UAEXABUCreateParms@1@@Z"));
    void** const vtable = reinterpret_cast<void**>(GetProcAddress(common, "??_7CBeam@@6B@"));
    g_Projectiles.getOwner =
        reinterpret_cast<FnProjectileOwner>(GetProcAddress(common, "?GetOwner@CProjectile@@QBEABIXZ"));
    int slot = -1;
    for (int i = 0; init != nullptr && vtable != nullptr && g_Projectiles.getOwner != nullptr && i < 64; ++i) {
        if (vtable[i] == init) {
            slot = i;
            break;
        }
    }
    bool ok = false;
    DWORD oldProtect = 0;
    if (slot >= 0 && VirtualProtect(&vtable[slot], sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        g_Projectiles.realInit = reinterpret_cast<FnProjectileInit>(vtable[slot]);
        vtable[slot] = reinterpret_cast<void*>(&HookProjectileInit);
        DWORD ignored = 0;
        VirtualProtect(&vtable[slot], sizeof(void*), oldProtect, &ignored);
        ok = true;
    }
    WriteLogLine(std::string("\"event\":\"projectile_hook\",\"ok\":") + (ok ? "true" : "false") + ",\"slot\":" +
                 std::to_string(slot) + ",\"solar_id\":" + std::to_string(SolarSpawnObjectId()));
}

void LogProjectileSummary() {
    if (!g_Projectiles.hookTried) {
        return;
    }
    std::string owners;
    EnterCriticalSection(&g_Lock);
    for (const auto& entry : g_Projectiles.perOwner) {
        owners += (owners.empty() ? "" : ",") + std::string("[") + std::to_string(entry.first) + "," +
                  std::to_string(entry.second) + "]";
    }
    const auto solar = g_Projectiles.perOwner.find(g_Projectiles.solarId);
    const int solarCount = solar == g_Projectiles.perOwner.end() ? 0 : solar->second;
    LeaveCriticalSection(&g_Lock);
    WriteLogLine("\"event\":\"projectile_summary\",\"solar_id\":" + std::to_string(g_Projectiles.solarId) +
                 ",\"solar\":" + std::to_string(solarCount) + ",\"owners\":[" + owners + "],\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// Server role: an ACTIVATEOBJECT to a client (id, object, activate byte, animation) that closes the
// doors of a bay.
void NoteBayPacket(const unsigned char* bytes, unsigned long size) {
    if (g_Config.missileTestLaunches <= 0 || bytes == nullptr || size < 7) {
        return;
    }
    const unsigned int id = static_cast<unsigned int>(bytes[0] | (bytes[1] << 8));
    if (id == 0x020A && bytes[6] == 0) {
        InterlockedExchange(&g_BayClosed, 1);
    }
}

// Server role: a packet to a client that names the spawned solar.
void NoteSolarPacket(const unsigned char* bytes, unsigned long size) {
    if (!g_Config.solarSpawn || bytes == nullptr || size < 6) {
        return;
    }
    const unsigned int id = static_cast<unsigned int>(bytes[0] | (bytes[1] << 8));
    if (id != 0x0242 && id != 0x0102) {
        return;
    }
    unsigned int objectId = 0;
    std::memcpy(&objectId, bytes + 2, 4);
    if (objectId == 0 || objectId != SolarSpawnObjectId()) {
        return;
    }
    if (id == 0x0242) {
        InterlockedIncrement(&g_Projectiles.solarCreatePackets);
        g_Projectiles.solarCreateSize = size;
        WriteGameEvent("\"event\":\"solar_create_packet\",\"object\":" + std::to_string(objectId) + ",\"size\":" +
                       std::to_string(size) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("solar_create_packet");
        return;
    }
    const LONG count = InterlockedIncrement(&g_Projectiles.solarFireWeapon);
    CountGameEvent("solar_fireweapon");
    if (count == 1 && g_SolarSpawn.spawnMs != 0) {
        g_SolarSpawn.firstShotMs = GetTickCount64();
        char msg[160];
        std::snprintf(msg, sizeof(msg), "\"event\":\"solar_first_shot\",\"after_spawn_s\":%.2f,\"frame\":%d",
                      static_cast<double>(g_SolarSpawn.firstShotMs - g_SolarSpawn.spawnMs) / 1000.0, g_TotalFrames);
        WriteGameEvent(msg);
    }
    if (count <= 5) {
        WriteLogLine("\"event\":\"solar_fireweapon\",\"object\":" + std::to_string(objectId) + ",\"n\":" +
                     std::to_string(count) + ",\"size\":" + std::to_string(size) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
    }
}

void SolarSpawnTick() {
    if (!g_Config.solarSpawn || g_SolarSpawn.state == SolarSpawnState::Done || !ResolveTraceExports()) {
        return;
    }
    const unsigned int playerId = GamePlayerId();
    unsigned int ship = 0;
    unsigned int system = 0;
    unsigned int base = 0;
    if (g_TraceFns.getShip(playerId, ship) != 0) {
        ship = 0;
    }
    if (g_TraceFns.getSystem(playerId, system) != 0) {
        system = 0;
    }
    if (g_TraceFns.getBase(playerId, base) != 0) {
        base = 0;
    }
    const ULONGLONG nowMs = GetTickCount64();
    switch (g_SolarSpawn.state) {
    case SolarSpawnState::WaitSpace:
        if (ship != 0 && base == 0) {
            g_SolarSpawn.state = SolarSpawnState::WaitSlow;
            g_SolarSpawn.launchMs = nowMs;
        }
        break;
    case SolarSpawnState::WaitSlow: {
        if (ship == 0 || base != 0) {
            g_SolarSpawn.state = SolarSpawnState::WaitSpace;
            break;
        }
        float linear[3] = {};
        float angular[3] = {};
        double speed = 1.0e9;
        if (g_TraceFns.getMotion != nullptr && g_TraceFns.getMotion(ship, linear, angular) == 0) {
            speed = std::sqrt(linear[0] * linear[0] + linear[1] * linear[1] + linear[2] * linear[2]);
        }
        // At least 2 s after the launch: the launch sequence still moves the ship at first.
        const bool settled = nowMs - g_SolarSpawn.launchMs > 2000 && speed < g_Config.solarSpawnSpeed;
        const bool late = nowMs - g_SolarSpawn.launchMs > static_cast<ULONGLONG>(g_Config.solarSpawnWait * 1000.0);
        if (!settled && !late) {
            break;
        }
        g_SolarSpawn.spawnMs = nowMs;
        SpawnTestSolar(playerId, ship, system);
        g_SolarSpawn.state = g_SolarSpawn.objectId != 0 ? SolarSpawnState::Spawned : SolarSpawnState::Done;
        break;
    }
    case SolarSpawnState::Spawned: {
        SolarWatchTick(ship, nowMs);
        if (nowMs - g_SolarSpawn.spawnMs < static_cast<ULONGLONG>(g_Config.solarSpawnSeconds * 1000.0)) {
            break;
        }
        g_SolarSpawn.state = SolarSpawnState::Done;
        float hull = -1.0f;
        float shield = -1.0f;
        ReadShipHealth(ship, hull, shield);
        float solarHull = -1.0f;
        float solarShield = -1.0f;
        ReadShipHealth(g_SolarSpawn.objectId, solarHull, solarShield);
        EnterCriticalSection(&g_Lock);
        const auto solar = g_Projectiles.perOwner.find(g_SolarSpawn.objectId);
        const int serverBeams = solar == g_Projectiles.perOwner.end() ? 0 : solar->second;
        LeaveCriticalSection(&g_Lock);
        char msg[480];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"solar_test_done\",\"object\":%u,\"server_beams\":%d,\"fireweapon\":%ld,"
                      "\"create_packets\":%ld,\"create_size\":%lu,\"hull_at_spawn\":%.1f,\"shield_at_spawn\":%.1f,"
                      "\"hull\":%.1f,\"shield\":%.1f,\"solar_hull\":%.1f,\"frame\":%d",
                      g_SolarSpawn.objectId, serverBeams, g_Projectiles.solarFireWeapon,
                      g_Projectiles.solarCreatePackets, g_Projectiles.solarCreateSize, g_SolarSpawn.hullAtSpawn,
                      g_SolarSpawn.shieldAtSpawn, hull, shield, solarHull, g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("solar_test_done");
        break;
    }
    case SolarSpawnState::Done:
        break;
    }
}

namespace {

// When an entry of destroy_solar or light_fuse is due: <seconds> after the server's first tick
// (start), after the first player was first in a base (base) or in space in that system (space).
struct SolarEventState {
    ULONGLONG sinceMs = 0;
    bool done = false;
};

unsigned int CreateIdOf(const std::string& name) {
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        GetProcAddress(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    return createId != nullptr ? createId(name.c_str()) : 0;
}

int LoadServerSystem(unsigned int systemId) {
    const auto loadSystem = reinterpret_cast<int(__cdecl*)(const unsigned int&)>(
        GetProcAddress(GetModuleHandleA("server.dll"), "?LoadSystem@System@pub@@YAHABI@Z"));
    return loadSystem != nullptr ? loadSystem(systemId) : -1;
}

// True once per entry, when it is due.
bool SolarEventDue(const ProbeConfig::DestroySolar& spec, SolarEventState& state) {
    if (state.done) {
        return false;
    }
    const ULONGLONG nowMs = GetTickCount64();
    if (state.sinceMs == 0) {
        const unsigned int playerId = GamePlayerId();
        unsigned int value = 0;
        unsigned int playerSystem = 0;
        bool reached = spec.when == "start";
        if (spec.when == "base") {
            reached = g_TraceFns.getBase(playerId, value) == 0 && value != 0;
        } else if (spec.when == "space") {
            reached = g_TraceFns.getShip(playerId, value) == 0 && value != 0 &&
                      g_TraceFns.getSystem(playerId, playerSystem) == 0 && playerSystem == CreateIdOf(spec.system);
        }
        if (!reached) {
            return false;
        }
        state.sinceMs = nowMs;
    }
    if (static_cast<double>(nowMs - state.sinceMs) < spec.seconds * 1000.0) {
        return false;
    }
    state.done = true;
    return true;
}

// The id of the group; 0 when the solar has none of that number or it is gone already, -1 without
// an export or the object.
int DestroySolarGroup(unsigned int solarId, int number) {
    constexpr unsigned int CLASS_SOLAR = 0x303;  // CObject::CLASS_SOLAR
    constexpr int FATE_SEPARATED = 2;             // DamageEntry::SubObjFate::SEPARATED
    const HMODULE common = GetModuleHandleA("common.dll");
    const auto find = reinterpret_cast<void*(__cdecl*)(const unsigned int&, unsigned int)>(
        GetProcAddress(common, "?Find@CObject@@SAPAU1@ABIW4Class@1@@Z"));
    const auto release = reinterpret_cast<unsigned int(__fastcall*)(void*, void*)>(
        GetProcAddress(common, "?Release@CObject@@QAEIXZ"));
    const auto getGroups = reinterpret_cast<const void*(__fastcall*)(const void*, void*)>(
        GetProcAddress(common, "?GetArchGroups@CEqObj@@QBEABVArchGroupManager@@XZ"));
    const auto isOnMap = reinterpret_cast<bool(__fastcall*)(const void*, void*, unsigned short, bool)>(
        GetProcAddress(common, "?IsOnMap@ArchGroupManager@@QBE_NG_N@Z"));
    const auto listCtor = reinterpret_cast<void(__fastcall*)(void*, void*)>(
        GetProcAddress(common, "??0DamageList@@QAE@XZ"));
    const auto listDtor = reinterpret_cast<void(__fastcall*)(void*, void*)>(
        GetProcAddress(common, "??1DamageList@@QAE@XZ"));
    const auto addEntry = reinterpret_cast<void(__fastcall*)(void*, void*, unsigned short, float, int)>(
        GetProcAddress(common, "?AddDamageEntry@DamageList@@QAEXGMW4SubObjFate@DamageEntry@@@Z"));
    const auto setHitPts = reinterpret_cast<bool(__fastcall*)(void*, void*, unsigned short, float)>(
        GetProcAddress(common, "?SetSubObjHitPts@CEqObj@@UAE_NGM@Z"));
    const auto destroySubObjs = reinterpret_cast<void(__fastcall*)(void*, void*, const void*, bool)>(
        GetProcAddress(common, "?DestroySubObjs@CEqObj@@UAEXABUDamageList@@_N@Z"));
    if (find == nullptr || release == nullptr || getGroups == nullptr || isOnMap == nullptr || listCtor == nullptr ||
        listDtor == nullptr || addEntry == nullptr || setHitPts == nullptr || destroySubObjs == nullptr) {
        return -1;
    }
    void* const object = find(solarId, CLASS_SOLAR);
    if (object == nullptr) {
        return -1;
    }
    const void* const groups = getGroups(object, nullptr);
    int groupId = 0;
    for (int id = 1, seen = 0; id <= 0xFFFF; ++id) {
        if (isOnMap(groups, nullptr, static_cast<unsigned short>(id), false) && ++seen == number) {
            groupId = id;
            break;
        }
    }
    if (groupId != 0 && isOnMap(groups, nullptr, static_cast<unsigned short>(groupId), true)) {
        groupId = 0;
    }
    if (groupId != 0) {
        alignas(8) unsigned char list[128] = {};  // DamageList, larger than the struct
        listCtor(list, nullptr);
        addEntry(list, nullptr, static_cast<unsigned short>(groupId), 0.0f, FATE_SEPARATED);
        setHitPts(object, nullptr, static_cast<unsigned short>(groupId), 0.0f);
        destroySubObjs(object, nullptr, list, false);
        listDtor(list, nullptr);
    }
    release(object, nullptr);  // Find adds a reference
    return groupId;
}

}  // namespace

// destroy_solar = <system>, <solar>, <when>, <seconds>: pub::System::LoadSystem, then
// pub::SpaceObj::Destroy with DESTROY_FUSE, once per entry. Logged as `destroy_solar` (kind
// <solar>).
void DestroySolarsTick() {
    if (g_Config.destroySolars.empty() || !ResolveTraceExports()) {
        return;
    }
    static std::vector<SolarEventState> s_States(g_Config.destroySolars.size());
    const auto destroyObject = reinterpret_cast<FnDestroyObject>(
        GetProcAddress(GetModuleHandleA("server.dll"), "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z"));
    for (size_t i = 0; i < s_States.size(); ++i) {
        const ProbeConfig::DestroySolar& spec = g_Config.destroySolars[i];
        if (!SolarEventDue(spec, s_States[i])) {
            continue;
        }
        const unsigned int solarId = CreateIdOf(spec.solar);
        const int loaded = LoadServerSystem(CreateIdOf(spec.system));
        const int destroyed = destroyObject != nullptr ? destroyObject(solarId, 1) : -1;  // DESTROY_FUSE
        const bool ok = loaded == 0 && destroyed == 0;
        WriteGameEvent("\"event\":\"destroy_solar\",\"kind\":\"" + JsonEscape(spec.solar) + "\",\"ok\":" +
                       (ok ? "true" : "false") + ",\"id\":" + std::to_string(solarId) + ",\"load\":" +
                       std::to_string(loaded) + ",\"destroy\":" + std::to_string(destroyed) + ",\"frame\":" +
                       std::to_string(g_TotalFrames));
        if (ok) {
            CountGameEvent("destroy_solar");
        }
    }
}

// destroy_group = <system>, <solar>, <number>, <when>, <seconds>: pub::System::LoadSystem, then the
// server's object loses its <number>th collision group (from 1, in the order of the ids), with the
// calls of CSrvEqObj::ApplyDamageList for a separated group: SetSubObjHitPts and DestroySubObjs.
// Without the message to the players in the system, so for a time when nobody is there. A fuse
// would not do: the server updates a solar only near a player. Logged as `destroy_group` (kind
// <solar>).
void DestroyGroupsTick() {
    if (g_Config.destroyGroups.empty() || !ResolveTraceExports()) {
        return;
    }
    static std::vector<SolarEventState> s_States(g_Config.destroyGroups.size());
    for (size_t i = 0; i < s_States.size(); ++i) {
        const ProbeConfig::DestroyGroup& spec = g_Config.destroyGroups[i];
        if (!SolarEventDue(spec.at, s_States[i])) {
            continue;
        }
        const unsigned int solarId = CreateIdOf(spec.at.solar);
        const int loaded = LoadServerSystem(CreateIdOf(spec.at.system));
        const int groupId = DestroySolarGroup(solarId, spec.number);
        const bool ok = loaded == 0 && groupId > 0;
        WriteGameEvent("\"event\":\"destroy_group\",\"kind\":\"" + JsonEscape(spec.at.solar) + "\",\"ok\":" +
                       (ok ? "true" : "false") + ",\"id\":" + std::to_string(solarId) + ",\"load\":" +
                       std::to_string(loaded) + ",\"group\":" + std::to_string(groupId) + ",\"frame\":" +
                       std::to_string(g_TotalFrames));
        if (ok) {
            CountGameEvent("destroy_group");
        }
    }
}

// dynamic_solar = <system>, <nickname>, <archetype>, <hit points>, <x>, <y>, <z>:
// pub::System::LoadSystem, pub::Reputation::Alloc and pub::SpaceObj::CreateSolar at the server's
// first tick. Logged as `dynamic_solar` (kind <nickname>).
void DynamicSolarsTick() {
    static bool s_Done = false;
    if (s_Done || g_Config.dynamicSolars.empty() || !ResolveTraceExports()) {
        return;
    }
    s_Done = true;
    const HMODULE server = GetModuleHandleA("server.dll");
    const auto repAlloc = reinterpret_cast<FnRepAlloc>(GetProcAddress(server, "?Alloc@Reputation@pub@@YAHAAHABUFmtStr@@1@Z"));
    const auto createSolar = reinterpret_cast<FnCreateSolar>(
        GetProcAddress(server, "?CreateSolar@SpaceObj@pub@@YAHAAIABUSolarInfo@12@@Z"));
    for (const ProbeConfig::DynamicSolar& spec : g_Config.dynamicSolars) {
        const unsigned int systemId = CreateIdOf(spec.system);
        const int loaded = LoadServerSystem(systemId);
        unsigned char emptyName[24] = {};  // FmtStr, see SpawnTestSolar
        int rep = 0;
        const int allocResult = repAlloc != nullptr ? repAlloc(rep, emptyName, emptyName) : -1;
        MtSolarInfo info = {};
        info.solarArchId = CreateIdOf(spec.archetype);
        info.systemId = systemId;
        std::memcpy(info.position, spec.pos, sizeof(info.position));
        info.orientation[0] = info.orientation[4] = info.orientation[8] = 1.0f;
        info.vibeGroupId = rep;
        info.hitPts = spec.hitPts;
        strncpy_s(info.nickname, spec.nickname.c_str(), _TRUNCATE);
        unsigned int objectId = 0;
        const int created = createSolar != nullptr ? createSolar(objectId, &info) : -1;
        const bool ok = loaded == 0 && allocResult == 0 && created == 0;
        WriteGameEvent("\"event\":\"dynamic_solar\",\"kind\":\"" + JsonEscape(spec.nickname) + "\",\"ok\":" +
                       (ok ? "true" : "false") + ",\"id\":" + std::to_string(objectId) + ",\"load\":" +
                       std::to_string(loaded) + ",\"create\":" + std::to_string(created) + ",\"frame\":" +
                       std::to_string(g_TotalFrames));
    }
}

}  // namespace probe
