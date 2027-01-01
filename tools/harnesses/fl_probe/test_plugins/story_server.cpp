// fl_probe_story_server.dll: a test DLL (test_plugin.h) in the single player game for scenarios that
// play the original missions (tier story). It reports the triggers of every script mission and helps the
// player: it moves the ship, selects a target, reports hits of the player's gun and protects
// objects. probe/story.cpp calls it through story.h.
//
// It includes the headers of Content.dll and reads its objects, so it must be built from the same
// tree as the game. The runner builds it with cl (build_test_plugin) and stages it beside the EXE
// (test_plugin). It changes one thing in a mission: each trigger gets a further action that reports
// that the trigger fires.

#include "story.h"
#include "test_plugin.h"

#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/EquipDesc.h"
#include "Common/IObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Missions/MissionAct.h"
#include "Missions/MissionScript.h"
#include "RPC/IClient.h"
#include "Server/IServer.h"
#include "Server/PlayerDB.h"
#include "Server/Pub.h"

#include <windows.h>

#include <algorithm>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <stdio.h>
#include <string>
#include <vector>

#pragma comment(lib, "Common.lib")
#pragma comment(lib, "Server.lib")
#pragma comment(lib, "x86math.lib")

// Content.dll does not export these two.
CAct::CAct(CMissionScript* mission)
    : m_Mission(mission)
{
}

CAct::~CAct()
{
}

namespace
{
    // The start of LoadedController of Game/Server/Dlls.cpp.
    struct LoadedController
    {
        IDLL* Interface;
        HMODULE Module;
        float HeartbeatPeriod;
        float HeartbeatAccum;
        unsigned int ControllerID;
        pub::Controller::Priority Priority;
    };

    // Gives access to a protected member.
    struct MissionView : CMissionScript
    {
        using CMissionScript::m_TriggerMap;
    };

    typedef std::map<unsigned int, std::string> NameMap;

    // The names of the triggers of one file in DATA\MISSIONS\*.
    struct ScriptFile
    {
        std::string Name; // the file name without ".ini", in lower case
        NameMap Triggers;
    };

    struct TrackedMission
    {
        std::string Name;
        std::map<unsigned int, TriggerState> States;
        std::map<unsigned int, int> Fired; // how often each trigger has fired
        bool Seen = false;
    };

    // The first action of each trigger.
    class CActReport : public CAct
    {
    public:
        CActReport(CMissionScript* mission, unsigned int controllerID, const Trigger& trigger)
            : CAct(mission)
            , m_ControllerID(controllerID)
            , m_Trigger(trigger)
        {
        }

        void Parse(INIReader& /*reader*/) override
        {
        }

        void Execute() override;

    private:
        unsigned int m_ControllerID;
        const Trigger& m_Trigger;
    };

    struct ShootOrder
    {
        std::string Label;
        GameArchetypeID Munition = NO_ARCHETYPE_ID;
        int Ships = 0;
        int Hits = 0;
        int HitsPerFrame = 1;
        WorldObjectID Attacker = NO_OBJECT_ID; // the ship of the player when not set
        int DestroyedShips = 0;
        int DoneHits = 0;
        WorldObjectID Target = NO_OBJECT_ID;
    };

    // The arguments of pub::SpaceObj::SetInvincible2.
    struct Invincibility
    {
        bool FromPlayers = false;
        bool Protect = false;
        float MaxLoss = 0.0f;
    };

    const int MAX_TARGETS = 256;

    // A repeatable trigger can fire in every other frame of a mission.
    const int MAX_FIRED_REPORTS = 100;

    // The frames in which the server was not paused.
    int s_Tick = 0;

    typedef void(__fastcall* ShutdownFn)(void* server, void* unusedEdx);

    ShutdownFn s_Shutdown = nullptr;
    const std::list<LoadedController>* s_Controllers = nullptr;
    IObjDB* s_ClientObjects = nullptr;
    StoryEventFn s_Event = nullptr;
    std::vector<ScriptFile> s_ScriptFiles;
    std::map<unsigned int, TrackedMission> s_Missions;
    ShootOrder s_Shoot;
    std::vector<std::string> s_ProtectedLabels;
    // With the protection that the mission gives them.
    std::map<WorldObjectID, Invincibility> s_ProtectedObjects;

    std::string LowerCase(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character) { return (char)tolower(character); });
        return text;
    }

    void Report(const char* kind, const std::string& counter, const std::string& fields)
    {
        if (s_Event != nullptr)
            s_Event(kind, counter.c_str(), fields.c_str());
    }

    void ReadScriptFile(const std::string& path, const std::string& fileName)
    {
        INIReader reader;
        if (!reader.Open(path.c_str(), false))
            return;
        ScriptFile file;
        file.Name = LowerCase(fileName.substr(0, fileName.rfind('.')));
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Trigger"))
                continue;
            while (reader.ReadValue())
            {
                if (!reader.IsValue("nickname"))
                    continue;
                const std::string nickname = LowerCase(reader.GetValueString(0));
                file.Triggers[CreateID(nickname.c_str())] = nickname;
            }
        }
        if (!file.Triggers.empty())
            s_ScriptFiles.push_back(file);
    }

    void ReadScriptFiles()
    {
        char folder[MAX_PATH] = "";
        GetModuleFileNameA(nullptr, folder, MAX_PATH);
        std::string root = folder;
        root = root.substr(0, root.rfind('\\')) + "\\..\\DATA\\MISSIONS\\";

        WIN32_FIND_DATAA missionFolder;
        const HANDLE folders = FindFirstFileA((root + "*").c_str(), &missionFolder);
        if (folders == INVALID_HANDLE_VALUE)
            return;
        do
        {
            if ((missionFolder.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || missionFolder.cFileName[0] == '.')
                continue;
            const std::string path = root + missionFolder.cFileName + "\\";
            WIN32_FIND_DATAA script;
            const HANDLE scripts = FindFirstFileA((path + "*.ini").c_str(), &script);
            if (scripts == INVALID_HANDLE_VALUE)
                continue;
            do
            {
                ReadScriptFile(path + script.cFileName, script.cFileName);
            } while (FindNextFileA(scripts, &script));
            FindClose(scripts);
        } while (FindNextFileA(folders, &missionFolder));
        FindClose(folders);
    }

    // The largest file whose triggers are all in the mission, or null. The mission can have more:
    // Content.dll adds triggers (MissionCorrections.cpp).
    const ScriptFile* FindScriptFile(const TriggerMap& triggers)
    {
        const ScriptFile* largest = nullptr;
        for (const ScriptFile& file : s_ScriptFiles)
        {
            if (largest != nullptr && file.Triggers.size() <= largest->Triggers.size())
                continue;
            const bool contained = std::all_of(file.Triggers.begin(), file.Triggers.end(),
                                               [&triggers](const NameMap::value_type& entry)
                                               { return triggers.count(entry.first) != 0; });
            if (contained)
                largest = &file;
        }
        return largest;
    }

    std::string TriggerName(unsigned int triggerID)
    {
        for (const ScriptFile& file : s_ScriptFiles)
        {
            const NameMap::const_iterator found = file.Triggers.find(triggerID);
            if (found != file.Triggers.end())
                return found->second;
        }
        char number[16];
        snprintf(number, sizeof(number), "0x%08x", triggerID);
        return number;
    }

    void ReportTrigger(const TrackedMission& mission, unsigned int triggerID, const char* change,
                       const char* fields = "")
    {
        const std::string name = TriggerName(triggerID);
        Report("trigger", std::string("trigger_") + change + "." + name,
               "\"mission\":\"" + mission.Name + "\",\"change\":\"" + change + "\",\"name\":\"" + name +
                   "\",\"tick\":" + std::to_string(s_Tick) + fields);
    }

    // A trigger that is activated and fires in the same frame is reported as on first. The last
    // report of a trigger that fires too often has the field "last".
    void ReportFired(TrackedMission& mission, const Trigger& trigger)
    {
        TriggerState& known = mission.States[trigger.ID];
        const int count = ++mission.Fired[trigger.ID];
        if (known != TRIGGER_STATE_ACTIVE)
            ReportTrigger(mission, trigger.ID, "on");
        known = trigger.Repeatable ? TRIGGER_STATE_ACTIVE : TRIGGER_STATE_COMPLETE;
        if (count <= MAX_FIRED_REPORTS)
            ReportTrigger(mission, trigger.ID, "fired", count == MAX_FIRED_REPORTS ? ",\"last\":true" : "");
    }

    void CActReport::Execute()
    {
        const std::map<unsigned int, TrackedMission>::iterator mission = s_Missions.find(m_ControllerID);
        if (mission != s_Missions.end())
            ReportFired(mission->second, m_Trigger);
    }

    std::string ActiveTriggerList(const TrackedMission& mission)
    {
        std::string text;
        for (const std::pair<const unsigned int, TriggerState>& entry : mission.States)
        {
            if (entry.second != TRIGGER_STATE_ACTIVE)
                continue;
            text += (text.empty() ? "\"" : ",\"") + TriggerName(entry.first) + "\"";
        }
        return "[" + text + "]";
    }

    // The counts and the active triggers of the mission.
    std::string MissionSummary(const TrackedMission& mission)
    {
        return "\"mission\":\"" + mission.Name + "\",\"triggers\":" + std::to_string(mission.States.size()) +
               ",\"fired\":" + std::to_string(mission.Fired.size()) + ",\"active\":" + ActiveTriggerList(mission);
    }

    void ReadMission(unsigned int controllerID, MissionView& script)
    {
        // The triggers are gone once the mission ends.
        if (script.m_TriggerMap.empty() && s_Missions.count(controllerID) == 0)
            return;
        const bool isNew = s_Missions.count(controllerID) == 0;
        TrackedMission& mission = s_Missions[controllerID];
        mission.Seen = true;
        if (isNew)
        {
            const ScriptFile* const file = FindScriptFile(script.m_TriggerMap);
            mission.Name = file != nullptr ? file->Name : "unknown";
            for (TriggerMap::value_type& entry : script.m_TriggerMap)
            {
                mission.States[entry.first] = TRIGGER_STATE_INACTIVE;
                entry.second.Actions.push_front(std::make_unique<CActReport>(&script, controllerID, entry.second));
            }
            Report("story_mission", "story_mission." + mission.Name,
                   "\"mission\":\"" + mission.Name + "\",\"controller\":" + std::to_string(controllerID) +
                       ",\"triggers\":" + std::to_string(mission.States.size()));
        }

        for (const TriggerMap::value_type& entry : script.m_TriggerMap)
        {
            TriggerState& known = mission.States[entry.first];
            const TriggerState now = entry.second.State;
            if (now == known)
                continue;
            if (now == TRIGGER_STATE_COMPLETE)
            {
                ReportFired(mission, entry.second);
                continue;
            }
            known = now;
            ReportTrigger(mission, entry.first, now == TRIGGER_STATE_ACTIVE ? "on" : "off");
        }
    }

    void ReadMissions()
    {
        for (std::pair<const unsigned int, TrackedMission>& entry : s_Missions)
            entry.second.Seen = false;
        for (const LoadedController& controller : *s_Controllers)
        {
            CMissionScript* const script = dynamic_cast<CMissionScript*>(controller.Interface);
            if (script != nullptr)
                ReadMission(controller.ControllerID, *static_cast<MissionView*>(script));
        }
        for (std::map<unsigned int, TrackedMission>::iterator entry = s_Missions.begin(); entry != s_Missions.end();)
        {
            if (entry->second.Seen)
            {
                ++entry;
                continue;
            }
            Report("story_mission_end", "story_mission_end." + entry->second.Name, MissionSummary(entry->second));
            entry = s_Missions.erase(entry);
        }
    }

    // The player with a ship in space, or null.
    const PlayerData* PlayerInSpace()
    {
        for (const PlayerData& player : g_Players.ActivePlayers())
        {
            if (!IsSetID(player.CurrentBase) && IsSetID(player.ShipObjectID))
                return &player;
        }
        return nullptr;
    }

    int __cdecl FindObjects(const char* label, unsigned int* objects, int capacity)
    {
        if (s_Controllers == nullptr)
            return 0;
        const unsigned int labelID = CreateID(label);
        int count = 0;
        const auto add = [&](WorldObjectID objectID)
        {
            const bool known = std::find(objects, objects + count, (unsigned int)objectID) != objects + count;
            if (objectID != NO_OBJECT_ID && !known && count < capacity && pub::SpaceObj::ExistsAndAlive(objectID) == 0)
                objects[count++] = (unsigned int)objectID;
        };
        for (const LoadedController& controller : *s_Controllers)
        {
            const CMissionScript* const script = dynamic_cast<const CMissionScript*>(controller.Interface);
            if (script == nullptr)
                continue;
            typedef std::multimap<unsigned int, WorldObjectID>::const_iterator LabelIterator;
            const std::pair<LabelIterator, LabelIterator> range = script->LabelObjects.equal_range(labelID);
            for (LabelIterator entry = range.first; entry != range.second; ++entry)
                add(entry->second);
            for (const MissionSolar& solar : script->MissionSolars)
            {
                const bool labelled = std::find(solar.LabelIDs.begin(), solar.LabelIDs.end(), labelID) != solar.LabelIDs.end();
                if (labelled)
                    add(solar.SpaceObjID);
            }
            for (const MissionLoot& loot : script->MissionLoots)
            {
                const bool labelled = std::find(loot.LabelIDs.begin(), loot.LabelIDs.end(), labelID) != loot.LabelIDs.end();
                if (labelled)
                    add(loot.SpaceObjID);
            }
        }
        return count;
    }

    // The client gets LAUNCH without a launch object, as for the chat command /teleport.
    int __cdecl MovePlayer(const float position[3], const float orientation[9])
    {
        typedef IClient*(__cdecl * GetClientInterfaceFn)();
        const GetClientInterfaceFn getClient = reinterpret_cast<GetClientInterfaceFn>(
            GetProcAddress(GetModuleHandleA("rpclocal.dll"), "GetClientInterface"));
        const PlayerData* const player = PlayerInSpace();
        if (player == nullptr || getClient == nullptr || pub::SpaceObj::ExistsAndAlive(player->ShipObjectID) != 0)
            return 0;
        Matrix rotation;
        static_assert(sizeof(rotation) == 9 * sizeof(float), "Matrix has nine numbers");
        memcpy(&rotation, orientation, sizeof(rotation));
        ServerLaunchInfo launch;
        launch.ShipID = player->ShipObjectID;
        launch.LaunchObjID = NO_OBJECT_ID;
        launch.LaunchPosIndex = (unsigned int)pub::AI::NO_DOCK_PORT;
        launch.Orientation = MatrixToQuaternion(rotation);
        launch.Position = {position[0], position[1], position[2]};
        getClient()->SendServerLaunch(player->ClientID, launch);
        pub::SpaceObj::Relocate(player->ShipObjectID, player->SystemID, launch.Position, rotation);
        return 1;
    }

    int __cdecl FlyPlayer(const float position[3], unsigned int object, float range)
    {
        const PlayerData* const player = PlayerInSpace();
        if (player == nullptr)
            return 0;
        pub::AI::CDirectiveGotoOp order;
        if (object != 0)
        {
            order.GotoKind = GOTO_KIND_OBJECT;
            order.TargetID = (WorldObjectID)object;
        }
        else
        {
            order.GotoKind = GOTO_KIND_POINT;
            order.Destination.x = position[0];
            order.Destination.y = position[1];
            order.Destination.z = position[2];
        }
        order.ArrivalRange = range;
        // A ship with an order does not take another one.
        pub::AI::CDirectiveCancelOp cancel;
        pub::AI::SubmitDirective(player->ShipObjectID, &cancel);
        return pub::AI::SubmitDirective(player->ShipObjectID, &order) == pub::AI::OP_R_TYPE_ACCEPTED ? 1 : 0;
    }

    int __cdecl SetTarget(unsigned int object)
    {
        const PlayerData* const player = PlayerInSpace();
        if (player == nullptr || s_ClientObjects == nullptr)
            return 0;
        const WorldObjectID shipID = player->ShipObjectID;
        const WorldObjectID targetID = (WorldObjectID)object;
        IObjRW* const ship = s_ClientObjects->FindByID(&shipID);
        IObjRW* const target = s_ClientObjects->FindByID(&targetID);
        if (ship == nullptr || target == nullptr)
            return 0;
        static_cast<IObjAffect*>(ship)->SetTarget(target, SUBOBJ_ID_NONE, player->ClientID);
        return 1;
    }

    // The munition of the first gun that the player's ship carries on a hardpoint, or 0.
    GameArchetypeID FirstGunMunition(const PlayerData& player)
    {
        for (const EquipDesc& item : player.GetEquipment())
        {
            if (item.IsEquipped() == 0)
                continue;
            const Archetype::CEquipmentArchetype* const archetype = Archetype::GetEquipment(item.GetArchID());
            if (archetype != nullptr && archetype->GetClassType() == Archetype::A_CLASS_GUN)
                return (GameArchetypeID)static_cast<const Archetype::CGunArchetype*>(archetype)->ProjectileArchetype.ID;
        }
        return NO_ARCHETYPE_ID;
    }

    int __cdecl Shoot(const char* label, const char* munition, int ships, int hits, int hitsPerFrame,
                      unsigned int attacker)
    {
        s_Shoot = ShootOrder();
        if (label[0] == '\0')
            return 1;
        const PlayerData* const player = PlayerInSpace();
        GameArchetypeID munitionID = NO_ARCHETYPE_ID;
        if (munition[0] != '\0')
            munitionID = (GameArchetypeID)CreateID(munition);
        else if (player != nullptr)
            munitionID = FirstGunMunition(*player);
        if (munitionID == NO_ARCHETYPE_ID || Archetype::GetEquipment(munitionID) == nullptr)
            return 0;
        s_Shoot.Label = label;
        s_Shoot.Munition = munitionID;
        s_Shoot.Ships = ships;
        s_Shoot.Hits = hits;
        s_Shoot.HitsPerFrame = hitsPerFrame;
        s_Shoot.Attacker = (WorldObjectID)attacker;
        return 1;
    }

    void EndShooting()
    {
        Report("player_shoot_done", "player_shoot_done",
               "\"label\":\"" + s_Shoot.Label + "\",\"destroyed\":" + std::to_string(s_Shoot.DestroyedShips) +
                   ",\"hits\":" + std::to_string(s_Shoot.DoneHits));
        s_Shoot = ShootOrder();
    }

    // The hits of this frame, sent as the client sends them.
    void RunShooting()
    {
        if (s_Shoot.Label.empty())
            return;
        const PlayerData* const player = PlayerInSpace();
        if (player == nullptr)
            return;
        for (int hit = 0; hit < s_Shoot.HitsPerFrame; ++hit)
        {
            if (s_Shoot.Target != NO_OBJECT_ID && pub::SpaceObj::ExistsAndAlive(s_Shoot.Target) != 0)
            {
                ++s_Shoot.DestroyedShips;
                s_Shoot.Target = NO_OBJECT_ID;
                if (s_Shoot.DestroyedShips == s_Shoot.Ships)
                {
                    EndShooting();
                    return;
                }
            }
            if (s_Shoot.Target == NO_OBJECT_ID)
            {
                unsigned int objects[MAX_TARGETS];
                if (FindObjects(s_Shoot.Label.c_str(), objects, MAX_TARGETS) == 0)
                    return;
                s_Shoot.Target = (WorldObjectID)objects[0];
            }
            SPMunitionCollisionInfo info;
            info.ProjectileArchID = s_Shoot.Munition;
            info.AttackerID = s_Shoot.Attacker != NO_OBJECT_ID ? s_Shoot.Attacker : player->ShipObjectID;
            info.ObjectID = s_Shoot.Target;
            info.SubObjID = SUBOBJ_ID_ROOT;
            Matrix orientation;
            pub::SpaceObj::GetLocation(s_Shoot.Target, info.HitPos, orientation);
            GetServerInterface()->SPMunitionCollision(info, player->ClientID);
            ++s_Shoot.DoneHits;
            if (s_Shoot.DoneHits == s_Shoot.Hits)
            {
                EndShooting();
                return;
            }
        }
    }

    void __cdecl Protect(const char* label)
    {
        if (label[0] == '\0')
            s_ProtectedLabels.clear();
        else
            s_ProtectedLabels.push_back(label);
    }

    int __cdecl DestroyObjects(const char* label)
    {
        unsigned int objects[MAX_TARGETS];
        const int count = FindObjects(label, objects, MAX_TARGETS);
        for (int index = 0; index < count; ++index)
            pub::SpaceObj::Destroy((WorldObjectID)objects[index], DESTROY_FUSE);
        return count;
    }

    int __cdecl DestroyTarget()
    {
        const PlayerData* const player = PlayerInSpace();
        WorldObjectID target = NO_OBJECT_ID;
        if (player == nullptr || pub::SpaceObj::GetTarget(player->ShipObjectID, target) != 0)
            return 0;
        if (target == NO_OBJECT_ID || pub::SpaceObj::ExistsAndAlive(target) != 0)
            return 0;
        pub::SpaceObj::Destroy(target, DESTROY_FUSE);
        return 1;
    }

    // The save of Act_Save has only one trigger and no ships. This one has all of them.
    int __cdecl SaveGame()
    {
        const PlayerData* const player = PlayerInSpace();
        if (player == nullptr)
            return 0;
        constexpr unsigned int AUTO_SAVE_TEXT = 1;
        GetServerInterface()->MissionSaveB(player->ClientID, AUTO_SAVE_TEXT);
        return 1;
    }

    // Makes the objects with the labels invincible, again in every frame because the mission can
    // change it. An object whose label has been removed gets back what the mission has set.
    void ProtectObjects()
    {
        std::set<WorldObjectID> wanted;
        for (const std::string& label : s_ProtectedLabels)
        {
            unsigned int objects[MAX_TARGETS];
            const int count = FindObjects(label.c_str(), objects, MAX_TARGETS);
            for (int index = 0; index < count; ++index)
                wanted.insert((WorldObjectID)objects[index]);
        }
        for (const WorldObjectID object : wanted)
        {
            Invincibility now;
            if (pub::SpaceObj::GetInvincible(object, now.FromPlayers, now.Protect, now.MaxLoss) != 0)
                continue;
            const bool isOurs = now.FromPlayers && now.Protect && now.MaxLoss == 0.0f;
            if (!isOurs || s_ProtectedObjects.count(object) == 0)
                s_ProtectedObjects[object] = now;
            if (!isOurs)
                pub::SpaceObj::SetInvincible(object, true, false, 0.0f);
        }
        for (std::map<WorldObjectID, Invincibility>::iterator entry = s_ProtectedObjects.begin();
             entry != s_ProtectedObjects.end();)
        {
            if (wanted.count(entry->first) != 0)
            {
                ++entry;
                continue;
            }
            const Invincibility& mission = entry->second;
            if (pub::SpaceObj::ExistsAndAlive(entry->first) == 0)
                pub::SpaceObj::SetInvincible2(entry->first, mission.Protect, mission.FromPlayers, mission.MaxLoss);
            entry = s_ProtectedObjects.erase(entry);
        }
    }

    void __cdecl Connect(const void* activeControllers, void* clientObjects, StoryEventFn event)
    {
        s_Event = event;
        s_ClientObjects = static_cast<IObjDB*>(clientObjects);
        const std::list<LoadedController>* const controllers =
            static_cast<const std::list<LoadedController>*>(activeControllers);
        // Another layout gives a wrong module here.
        for (const LoadedController& controller : *controllers)
        {
            char path[MAX_PATH];
            if (controller.Interface == nullptr || GetModuleFileNameA(controller.Module, path, MAX_PATH) == 0)
            {
                Report("story_error", "story_error", "\"error\":\"unknown layout of the controllers\"");
                return;
            }
        }
        if (s_ScriptFiles.empty())
            ReadScriptFiles();
        s_Controllers = controllers;
        Report("story_connected", "story_connected", "\"scripts\":" + std::to_string(s_ScriptFiles.size()));
    }

    int __cdecl IsConnected()
    {
        return s_Controllers != nullptr ? 1 : 0;
    }

    void __cdecl Tick(int paused)
    {
        if (paused == 0)
            ++s_Tick;
        ReadMissions();
        ProtectObjects();
        if (paused == 0)
            RunShooting();
    }

    // IServer::Shutdown(). It deletes the missions and their objects.
    void __fastcall OnShutdown(void* server, void* unusedEdx)
    {
        s_Controllers = nullptr;
        s_Missions.clear();
        s_ProtectedObjects.clear();
        s_Shutdown(server, unusedEdx);
    }

    const StoryPluginApi s_Api = {sizeof(StoryPluginApi), IsConnected, Connect, Tick, FindObjects, MovePlayer, FlyPlayer, SetTarget, Shoot, Protect, DestroyObjects, DestroyTarget, SaveGame};
} // namespace

extern "C" __declspec(dllexport) const StoryPluginApi* __cdecl StoryPluginGetApi()
{
    return &s_Api;
}

int __cdecl TestPluginStart()
{
    // The actions in the missions are code of this DLL.
    HMODULE module = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<const char*>(&s_Api), &module);
    s_Shutdown = reinterpret_cast<ShutdownFn>(TestPlugin::ReplaceServerFunction(
        "GetServerInterface", TestPlugin::SLOT_SHUTDOWN, reinterpret_cast<void*>(&OnShutdown)));
    return s_Shutdown != nullptr ? 1 : 0;
}

// The probe calls Tick of the interface instead.
void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
}
