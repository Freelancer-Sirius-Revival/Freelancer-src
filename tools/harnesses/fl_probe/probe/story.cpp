// story.cpp -- Original missions: the plugin that reads them and the steps that help the player.

#include "../test_plugins/story.h"
#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Original missions (test_plugin = story_server)
// ---------------------------------------------------------------------------
//
// A scenario with `test_plugin = story_server` loads test_plugins/story_server.cpp into the single
// player game (test_plugins.cpp). It reads the script missions of Content.dll once per frame and reports their
// triggers. StoryTick connects it as soon as it is loaded and gives it the addresses of
// two statics from the PDB files: the controllers of the server and the objects of the client.
//
// Events: story_mission.<script>, trigger_on.<name>, trigger_fired.<name>, trigger_off.<name>,
// story_mission_end.<script>, player_shoot_done. <script> is the name of the file in
// DATA\MISSIONS. on and off are read once per frame and logged in the order of the trigger ids,
// fired when it happens. When a mission is loaded again, the trigger events count from 0.
//
// Steps (StepAction::Story). Each one ends when the game has accepted it and fails like wait_event
// after `timeout` seconds:
// - player_move: `to` is a place (ScenePoint, label:<mission label>, objective or destination),
//   `distance` how far in front of it the ship stops, on the line to its present position. The ship
//   looks at `look_at`, else at the place when there is a distance.
// - player_follow: the same place and distance, and again whenever the ship is more than `beyond`
//   metres (twice the distance) from the place, during the next steps. `to = none` ends it, which a
//   scenario must do before the player docks, jumps or enters a trade lane.
// - player_fly: the order that the game's Goto key gives: the ship flies to `to` (as player_move)
//   and stops `distance` metres before it, so the ships that follow it keep up.
// - player_ring: the ship passes the rings `rings`, one after the other, in their direction: it is
//   placed `distance` metres (50) in front of the ring and later as far behind it. Each ring takes
//   `seconds` (0.2).
// - player_target: selects `object`.
// - player_shoot: hits of the player's gun on `target`, a label of the mission; the hits go on
//   during the next steps. `ships`, `hits`, `hits_per_frame`, `munition`; `target = none` ends them.
//   With `attacker` they are the hits of that ship.
// - protect: the objects with the label `target` take no damage. `none` ends it for all labels.
// - destroy: the objects with the label `target` explode, as after a collision, also those that the
//   mission has made invulnerable to weapons. `selected` is the target of the player's ship.

namespace {

// Null while the plugin is not loaded or not connected.
const StoryPluginApi* g_StoryApi = nullptr;

HMODULE g_FailedStoryPlugin = nullptr;

struct FollowOrder {
    std::string place;  // empty: none
    double distance = 0.0;
    double beyond = 0.0;
};

FollowOrder g_Follow;

// The ring step: the ship has been placed `places` times, twice for each ring, last at `movedMs`.
struct RingProgress {
    ULONGLONG stepStartMs = 0;  // g_StepStartMs of the step
    size_t places = 0;
    ULONGLONG movedMs = 0;
};

RingProgress g_Rings;

// Longer than the period in which the missions test their conditions (1/30 s).
constexpr ULONGLONG RING_PLACE_MS = 100;

void __cdecl OnStoryEvent(const char* kind, const char* counter, const char* fields) {
    std::string line = std::string("\"event\":\"") + kind + "\"";
    if (fields[0] != '\0') {
        line += std::string(",") + fields;
    }
    WriteGameEvent(line + ",\"frame\":" + std::to_string(g_TotalFrames));
    if (std::strcmp(kind, "story_mission") == 0 && GetGameEventCount(counter) > 0) {
        ForgetGameEvents("trigger_");
        ForgetGameEvents("story_mission_end.");
    }
    if (counter[0] != '\0') {
        CountGameEvent(counter);
    }
}

bool StoryPlace(const std::string& spec, double out[3]) {
    const std::string name = ToLower(Trim(spec));
    if (name == "objective" || name == "destination") {
        const float* place = name == "objective" ? g_ObjectivePosition : g_DestinationPosition;
        for (int i = 0; i < 3; ++i) {
            out[i] = place[i];
        }
        return GetGameEventCount("mission_objectives") > 0;
    }
    return ScenePoint(spec, out, nullptr);
}

// A mission message in space or an open panel stops the server of a single player game.
bool ServerPaused() {
    return g_GameState.serverTickPauseDepth != nullptr && *g_GameState.serverTickPauseDepth > 0;
}

// Moves the player's ship to `spec` when it is more than `beyond` metres away. False without a ship
// or without the place.
bool MovePlayerTo(const std::string& spec, double distance, double beyond, const std::string& lookAt) {
    double place[3] = {};
    float ship[3] = {};
    float rotation[9] = {};
    const unsigned int shipId = ScenePlayerShip();
    if (shipId == 0 || !StoryPlace(spec, place) || !ObjectLocationGuarded(shipId, ship, rotation)) {
        return false;
    }
    double away[3] = {ship[0] - place[0], ship[1] - place[1], ship[2] - place[2]};
    const double length = std::sqrt(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]);
    if (length <= beyond) {
        return true;
    }
    double target[3] = {place[0], place[1], place[2]};
    if (distance > 0.0) {
        if (length < 1.0) {
            away[2] = 1.0;
        }
        for (int i = 0; i < 3; ++i) {
            target[i] += away[i] / (std::max)(length, 1.0) * distance;
        }
    }
    double look[3] = {place[0], place[1], place[2]};
    if (!lookAt.empty() && !StoryPlace(lookAt, look)) {
        return false;
    }
    if (!lookAt.empty() || distance > 0.0) {
        LookRotation(target, look, rotation);
    }
    const float position[3] = {static_cast<float>(target[0]), static_cast<float>(target[1]),
                               static_cast<float>(target[2])};
    return g_StoryApi->MovePlayer(position, rotation) != 0;
}

bool RunPlayerMove(const ProbeStep& step) {
    return MovePlayerTo(StepValue(step, "to"), std::atof(StepValue(step, "distance", "0").c_str()), -1.0,
                        StepValue(step, "look_at"));
}

bool RunPlayerFollow(const ProbeStep& step) {
    g_Follow = FollowOrder();
    const std::string place = StepValue(step, "to");
    if (ToLower(place) == "none") {
        return true;
    }
    FollowOrder order;
    order.place = place;
    order.distance = std::atof(StepValue(step, "distance", "0").c_str());
    order.beyond = 2.0 * order.distance;
    const std::string beyond = StepValue(step, "beyond");
    if (!beyond.empty()) {
        order.beyond = std::atof(beyond.c_str());
    }
    if (!MovePlayerTo(order.place, order.distance, order.beyond, "")) {
        return false;
    }
    g_Follow = order;
    return true;
}

bool RunPlayerFly(const ProbeStep& step) {
    double place[3] = {};
    const std::string spec = StepValue(step, "to");
    if (ScenePlayerShip() == 0 || !StoryPlace(spec, place)) {
        return false;
    }
    const float position[3] = {static_cast<float>(place[0]), static_cast<float>(place[1]),
                               static_cast<float>(place[2])};
    return g_StoryApi->FlyPlayer(position, SceneObjectOf(spec),
                                 static_cast<float>(std::atof(StepValue(step, "distance", "0").c_str()))) != 0;
}

bool RunPlayerRing(const ProbeStep& step) {
    const ULONGLONG now = ProbeClockMs();
    if (g_Rings.stepStartMs != g_StepStartMs) {
        g_Rings = RingProgress();
        g_Rings.stepStartMs = g_StepStartMs;
    }
    const bool behind = g_Rings.places % 2 != 0;
    const ULONGLONG ringMs = static_cast<ULONGLONG>(std::atof(StepValue(step, "seconds", "0.2").c_str()) * 1000.0);
    const ULONGLONG waitMs = behind && ringMs > 2 * RING_PLACE_MS ? ringMs - RING_PLACE_MS : RING_PLACE_MS;
    if (g_Rings.places > 0 && now - g_Rings.movedMs < waitMs) {
        return false;
    }
    const std::vector<std::string> rings = SplitCommaList(StepValue(step, "rings"));
    if (g_Rings.places >= 2 * rings.size()) {
        return true;
    }
    const std::string ring = "object:" + rings[g_Rings.places / 2];
    const std::string distance = StepValue(step, "distance", "50");
    // Backwards is the positive direction of the third axis.
    const std::string place = ring + "+local:0, 0, " + (behind ? "-" : "") + distance;
    const std::string ahead = ring + "+local:0, 0, -" + std::to_string(2.0 * std::atof(distance.c_str()));
    if (MovePlayerTo(place, 0.0, -1.0, ahead)) {
        ++g_Rings.places;
        g_Rings.movedMs = now;
    }
    return false;
}

bool RunPlayerShoot(const ProbeStep& step) {
    const std::string target = StepValue(step, "target");
    if (ToLower(target) == "none") {
        return g_StoryApi->Shoot("", "", 0, 0, 0, 0) != 0;
    }
    const std::string attackerSpec = StepValue(step, "attacker");
    const unsigned int attacker = attackerSpec.empty() ? 0 : SceneObjectOf(attackerSpec);
    if (!attackerSpec.empty() && attacker == 0) {
        return false;
    }
    return g_StoryApi->Shoot(target.c_str(), StepValue(step, "munition").c_str(),
                              std::atoi(StepValue(step, "ships", "0").c_str()),
                              std::atoi(StepValue(step, "hits", "0").c_str()),
                              (std::max)(1, std::atoi(StepValue(step, "hits_per_frame", "1").c_str())), attacker) != 0;
}

}  // namespace

void StoryTick() {
    HMODULE plugin = GetModuleHandleA(STORY_PLUGIN_MODULE);
    g_StoryApi = nullptr;
    if (plugin == nullptr || plugin == g_FailedStoryPlugin) {
        return;
    }
    const auto getApi = reinterpret_cast<StoryPluginGetApiFn>(GetProcAddress(plugin, STORY_PLUGIN_API_EXPORT));
    const StoryPluginApi* api = getApi != nullptr ? getApi() : nullptr;
    if (api != nullptr && api->IsConnected() != 0) {
        g_StoryApi = api;
        const bool paused = ServerPaused();
        api->Tick(paused ? 1 : 0);
        if (!paused && !g_Follow.place.empty()) {
            MovePlayerTo(g_Follow.place, g_Follow.distance, g_Follow.beyond, "");
        }
        return;
    }
    const uintptr_t controllers = ResolvePdbGlobalAddress(GetModuleHandleA("server.dll"), "s_ActiveControllers");
    const uintptr_t clientObjects = ResolvePdbGlobalAddress(GetModuleHandleA(nullptr), "s_ClientObjDB");
    if (api != nullptr && controllers != 0 && clientObjects != 0) {
        api->Connect(reinterpret_cast<const void*>(controllers), reinterpret_cast<void*>(clientObjects), OnStoryEvent);
    }
    const bool ok = api != nullptr && api->IsConnected() != 0;
    WriteLogLine(std::string("\"event\":\"story_access\",\"ok\":") + (ok ? "true" : "false") + ",\"controllers\":" +
                 (controllers != 0 ? "true" : "false") + ",\"client_objects\":" +
                 (clientObjects != 0 ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    if (ok) {
        g_StoryApi = api;
    } else {
        g_FailedStoryPlugin = plugin;
    }
}

// The object with the mission label that is nearest to the player, 0 when there is none.
unsigned int StoryObjectOf(const std::string& label) {
    if (g_StoryApi == nullptr) {
        return 0;
    }
    unsigned int objects[256];
    const int count = g_StoryApi->FindObjects(label.c_str(), objects, 256);
    float ship[3] = {};
    float position[3] = {};
    float rotation[9] = {};
    ObjectLocationGuarded(ScenePlayerShip(), ship, rotation);
    unsigned int nearest = 0;
    double nearestDistance = 0.0;
    for (int i = 0; i < count; ++i) {
        if (!ObjectLocationGuarded(objects[i], position, rotation)) {
            continue;
        }
        double distance = 0.0;
        for (int axis = 0; axis < 3; ++axis) {
            const double delta = static_cast<double>(position[axis]) - ship[axis];
            distance += delta * delta;
        }
        if (nearest == 0 || distance < nearestDistance) {
            nearest = objects[i];
            nearestDistance = distance;
        }
    }
    return nearest;
}

bool RunStoryStep(const ProbeStep& step) {
    if (g_StoryApi == nullptr || ServerPaused()) {
        return false;
    }
    if (step.sceneAction == "player_move") {
        return RunPlayerMove(step);
    }
    if (step.sceneAction == "player_follow") {
        return RunPlayerFollow(step);
    }
    if (step.sceneAction == "player_fly") {
        return RunPlayerFly(step);
    }
    if (step.sceneAction == "player_ring") {
        return RunPlayerRing(step);
    }
    if (step.sceneAction == "player_target") {
        const unsigned int object = SceneObjectOf(StepValue(step, "object"));
        return object != 0 && g_StoryApi->SetTarget(object) != 0;
    }
    if (step.sceneAction == "player_shoot") {
        return RunPlayerShoot(step);
    }
    if (step.sceneAction == "destroy") {
        const std::string label = StepValue(step, "target");
        return (ToLower(label) == "selected" ? g_StoryApi->DestroyTarget()
                                             : g_StoryApi->DestroyObjects(label.c_str())) != 0;
    }
    if (step.sceneAction == "save_game") {
        return g_StoryApi->SaveGame() != 0;
    }
    const std::string target = StepValue(step, "target");
    g_StoryApi->Protect(ToLower(target) == "none" ? "" : target.c_str());
    return true;
}

}  // namespace probe
