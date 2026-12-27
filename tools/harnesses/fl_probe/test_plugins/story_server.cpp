// fl_probe_story_server.dll: a plugin of the single player server for scenarios that play the
// original missions (tier story). It reports the triggers of every script mission and helps the
// player: it moves the ship, selects a target, reports hits of the player's gun and protects
// objects. probe/story.cpp calls it through story.h.
//
// It includes the headers of Content.dll and reads its objects, so it must be built from the same
// tree as the game. The runner builds it with cl (build_test_plugin) and stages it beside the EXE
// (test_plugin). It changes one thing in a mission: each trigger gets a further action that reports
// that the trigger fires.

#include "story.h"

#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/EquipDesc.h"
#include "Common/IObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Decomp/Plugin.h"
#include "Decomp/PluginServer.h"
#include "Missions/MissionAct.h"
#include "Missions/MissionScript.h"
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

// The plugin does not use the build stamp: Connect tests the layout of the list instead.
DECOMP_PLUGIN_DECLARE("fl_probe_story", "");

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
        CActReport(CMissionScript* mission, unsigned int controllerID, Trigger const& trigger)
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
        Trigger const& m_Trigger;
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

    int const MAX_TARGETS = 256;

    // A repeatable trigger can fire in every other frame of a mission.
    int const MAX_FIRED_REPORTS = 100;

    // The frames in which the server was not paused.
    int s_Tick = 0;

    DecompPluginHost const* s_Host = nullptr;
    std::list<LoadedController> const* s_Controllers = nullptr;
    IObjDB* s_ClientObjects = nullptr;
    StoryEventFn s_Event = nullptr;
    std::vector<ScriptFile> s_ScriptFiles;
    std::map<unsigned int, TrackedMission> s_Missions;
    ShootOrder s_Shoot;
    std::vector<std::string> s_ProtectedLabels;
    std::set<WorldObjectID> s_ProtectedObjects;

    std::string LowerCase(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character) { return (char)tolower(character); });
        return text;
    }

    void Report(char const* kind, std::string const& counter, std::string const& fields)
    {
        if (s_Event != nullptr)
            s_Event(kind, counter.c_str(), fields.c_str());
    }

    void ReadScriptFile(std::string const& path, std::string const& fileName)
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
                std::string const nickname = LowerCase(reader.GetValueString(0));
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
        HANDLE const folders = FindFirstFileA((root + "*").c_str(), &missionFolder);
        if (folders == INVALID_HANDLE_VALUE)
            return;
        do
        {
            if ((missionFolder.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || missionFolder.cFileName[0] == '.')
                continue;
            std::string const path = root + missionFolder.cFileName + "\\";
            WIN32_FIND_DATAA script;
            HANDLE const scripts = FindFirstFileA((path + "*.ini").c_str(), &script);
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
    ScriptFile const* FindScriptFile(TriggerMap const& triggers)
    {
        ScriptFile const* largest = nullptr;
        for (ScriptFile const& file : s_ScriptFiles)
        {
            if (largest != nullptr && file.Triggers.size() <= largest->Triggers.size())
                continue;
            bool const contained = std::all_of(file.Triggers.begin(), file.Triggers.end(),
                                               [&triggers](NameMap::value_type const& entry)
                                               { return triggers.count(entry.first) != 0; });
            if (contained)
                largest = &file;
        }
        return largest;
    }

    std::string TriggerName(unsigned int triggerID)
    {
        for (ScriptFile const& file : s_ScriptFiles)
        {
            NameMap::const_iterator const found = file.Triggers.find(triggerID);
            if (found != file.Triggers.end())
                return found->second;
        }
        char number[16];
        snprintf(number, sizeof(number), "0x%08x", triggerID);
        return number;
    }

    void ReportTrigger(TrackedMission const& mission, unsigned int triggerID, char const* change,
                       char const* fields = "")
    {
        std::string const name = TriggerName(triggerID);
        Report("trigger", std::string("trigger_") + change + "." + name,
               "\"mission\":\"" + mission.Name + "\",\"change\":\"" + change + "\",\"name\":\"" + name +
                   "\",\"tick\":" + std::to_string(s_Tick) + fields);
    }

    // A trigger that is activated and fires in the same frame is reported as on first. The last
    // report of a trigger that fires too often has the field "last".
    void ReportFired(TrackedMission& mission, Trigger const& trigger)
    {
        TriggerState& known = mission.States[trigger.ID];
        int const count = ++mission.Fired[trigger.ID];
        if (known != TRIGGER_STATE_ACTIVE)
            ReportTrigger(mission, trigger.ID, "on");
        known = trigger.Repeatable ? TRIGGER_STATE_ACTIVE : TRIGGER_STATE_COMPLETE;
        if (count <= MAX_FIRED_REPORTS)
            ReportTrigger(mission, trigger.ID, "fired", count == MAX_FIRED_REPORTS ? ",\"last\":true" : "");
    }

    void CActReport::Execute()
    {
        std::map<unsigned int, TrackedMission>::iterator const mission = s_Missions.find(m_ControllerID);
        if (mission != s_Missions.end())
            ReportFired(mission->second, m_Trigger);
    }

    std::string ActiveTriggerList(TrackedMission const& mission)
    {
        std::string text;
        for (std::pair<unsigned int const, TriggerState> const& entry : mission.States)
        {
            if (entry.second != TRIGGER_STATE_ACTIVE)
                continue;
            text += (text.empty() ? "\"" : ",\"") + TriggerName(entry.first) + "\"";
        }
        return "[" + text + "]";
    }

    // The counts and the active triggers of the mission.
    std::string MissionSummary(TrackedMission const& mission)
    {
        return "\"mission\":\"" + mission.Name + "\",\"triggers\":" + std::to_string(mission.States.size()) +
               ",\"fired\":" + std::to_string(mission.Fired.size()) + ",\"active\":" + ActiveTriggerList(mission);
    }

    void ReadMission(unsigned int controllerID, MissionView& script)
    {
        // The triggers are gone once the mission ends.
        if (script.m_TriggerMap.empty() && s_Missions.count(controllerID) == 0)
            return;
        bool const isNew = s_Missions.count(controllerID) == 0;
        TrackedMission& mission = s_Missions[controllerID];
        mission.Seen = true;
        if (isNew)
        {
            ScriptFile const* const file = FindScriptFile(script.m_TriggerMap);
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

        for (TriggerMap::value_type const& entry : script.m_TriggerMap)
        {
            TriggerState& known = mission.States[entry.first];
            TriggerState const now = entry.second.State;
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
        for (std::pair<unsigned int const, TrackedMission>& entry : s_Missions)
            entry.second.Seen = false;
        for (LoadedController const& controller : *s_Controllers)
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

    GameClientID FirstPlayer(DecompPlayerInfo& info)
    {
        info = {};
        info.Size = sizeof(info);
        unsigned int const clientID = s_Host->Server->NextPlayer(0);
        if (clientID == 0 || s_Host->Server->GetPlayer(clientID, &info) == 0)
            return NO_CLIENT_ID;
        return (GameClientID)clientID;
    }

    int __cdecl FindObjects(char const* label, unsigned int* objects, int capacity)
    {
        if (s_Controllers == nullptr)
            return 0;
        unsigned int const labelID = CreateID(label);
        int count = 0;
        auto const add = [&](WorldObjectID objectID)
        {
            bool const known = std::find(objects, objects + count, (unsigned int)objectID) != objects + count;
            if (objectID != NO_OBJECT_ID && !known && count < capacity && pub::SpaceObj::ExistsAndAlive(objectID) == 0)
                objects[count++] = (unsigned int)objectID;
        };
        for (LoadedController const& controller : *s_Controllers)
        {
            CMissionScript const* const script = dynamic_cast<CMissionScript const*>(controller.Interface);
            if (script == nullptr)
                continue;
            typedef std::multimap<unsigned int, WorldObjectID>::const_iterator LabelIterator;
            std::pair<LabelIterator, LabelIterator> const range = script->LabelObjects.equal_range(labelID);
            for (LabelIterator entry = range.first; entry != range.second; ++entry)
                add(entry->second);
            for (MissionSolar const& solar : script->MissionSolars)
            {
                bool const labelled = std::find(solar.LabelIDs.begin(), solar.LabelIDs.end(), labelID) != solar.LabelIDs.end();
                if (labelled)
                    add(solar.SpaceObjID);
            }
            for (MissionLoot const& loot : script->MissionLoots)
            {
                bool const labelled = std::find(loot.LabelIDs.begin(), loot.LabelIDs.end(), labelID) != loot.LabelIDs.end();
                if (labelled)
                    add(loot.SpaceObjID);
            }
        }
        return count;
    }

    int __cdecl MovePlayer(float const position[3], float const orientation[9])
    {
        DecompPlayerInfo player;
        GameClientID const clientID = FirstPlayer(player);
        if (clientID == NO_CLIENT_ID || player.ShipID == 0)
            return 0;
        return s_Host->Server->MovePlayer((unsigned int)clientID, player.SystemID, position, orientation);
    }

    int __cdecl FlyPlayer(float const position[3], unsigned int object, float range)
    {
        DecompPlayerInfo player;
        if (FirstPlayer(player) == NO_CLIENT_ID || player.ShipID == 0)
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
        pub::AI::SubmitDirective((WorldObjectID)player.ShipID, &cancel);
        return pub::AI::SubmitDirective((WorldObjectID)player.ShipID, &order) == pub::AI::OP_R_TYPE_ACCEPTED ? 1 : 0;
    }

    int __cdecl SetTarget(unsigned int object)
    {
        DecompPlayerInfo player;
        GameClientID const clientID = FirstPlayer(player);
        if (clientID == NO_CLIENT_ID || player.ShipID == 0 || s_ClientObjects == nullptr)
            return 0;
        WorldObjectID const shipID = (WorldObjectID)player.ShipID;
        WorldObjectID const targetID = (WorldObjectID)object;
        IObjRW* const ship = s_ClientObjects->FindByID(&shipID);
        IObjRW* const target = s_ClientObjects->FindByID(&targetID);
        if (ship == nullptr || target == nullptr)
            return 0;
        static_cast<IObjAffect*>(ship)->SetTarget(target, SUBOBJ_ID_NONE, clientID);
        return 1;
    }

    // The munition of the first gun that the player's ship carries on a hardpoint, or 0.
    GameArchetypeID FirstGunMunition(GameClientID clientID)
    {
        for (EquipDesc const& item : g_Players[clientID].GetEquipment())
        {
            if (item.IsEquipped() == 0)
                continue;
            Archetype::CEquipmentArchetype const* const archetype = Archetype::GetEquipment(item.GetArchID());
            if (archetype != nullptr && archetype->GetClassType() == Archetype::A_CLASS_GUN)
                return (GameArchetypeID)static_cast<Archetype::CGunArchetype const*>(archetype)->ProjectileArchetype.ID;
        }
        return NO_ARCHETYPE_ID;
    }

    int __cdecl Shoot(char const* label, char const* munition, int ships, int hits, int hitsPerFrame,
                      unsigned int attacker)
    {
        s_Shoot = ShootOrder();
        if (label[0] == '\0')
            return 1;
        DecompPlayerInfo player;
        GameClientID const clientID = FirstPlayer(player);
        GameArchetypeID munitionID = NO_ARCHETYPE_ID;
        if (munition[0] != '\0')
            munitionID = (GameArchetypeID)CreateID(munition);
        else if (clientID != NO_CLIENT_ID)
            munitionID = FirstGunMunition(clientID);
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
        DecompPlayerInfo player;
        GameClientID const clientID = FirstPlayer(player);
        if (clientID == NO_CLIENT_ID || player.ShipID == 0)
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
            info.AttackerID = s_Shoot.Attacker != NO_OBJECT_ID ? s_Shoot.Attacker : (WorldObjectID)player.ShipID;
            info.ObjectID = s_Shoot.Target;
            info.SubObjID = SUBOBJ_ID_ROOT;
            Matrix orientation;
            pub::SpaceObj::GetLocation(s_Shoot.Target, info.HitPos, orientation);
            GetServerInterface()->SPMunitionCollision(info, clientID);
            ++s_Shoot.DoneHits;
            if (s_Shoot.DoneHits == s_Shoot.Hits)
            {
                EndShooting();
                return;
            }
        }
    }

    void __cdecl Protect(char const* label)
    {
        if (label[0] == '\0')
            s_ProtectedLabels.clear();
        else
            s_ProtectedLabels.push_back(label);
    }

    int __cdecl DestroyObjects(char const* label)
    {
        unsigned int objects[MAX_TARGETS];
        int const count = FindObjects(label, objects, MAX_TARGETS);
        for (int index = 0; index < count; ++index)
            pub::SpaceObj::Destroy((WorldObjectID)objects[index], DESTROY_FUSE);
        return count;
    }

    void FindProtectedObjects()
    {
        s_ProtectedObjects.clear();
        for (std::string const& label : s_ProtectedLabels)
        {
            unsigned int objects[MAX_TARGETS];
            int const count = FindObjects(label.c_str(), objects, MAX_TARGETS);
            for (int index = 0; index < count; ++index)
                s_ProtectedObjects.insert((WorldObjectID)objects[index]);
        }
    }

    void __cdecl Connect(void const* activeControllers, void* clientObjects, StoryEventFn event)
    {
        s_Event = event;
        s_ClientObjects = static_cast<IObjDB*>(clientObjects);
        std::list<LoadedController> const* const controllers =
            static_cast<std::list<LoadedController> const*>(activeControllers);
        // Another layout gives a wrong module here.
        for (LoadedController const& controller : *controllers)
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
        FindProtectedObjects();
        if (paused == 0)
            RunShooting();
    }

    int __cdecl BeforeDamage(void*, void* args)
    {
        DecompServerDamageArgs const* const damage = static_cast<DecompServerDamageArgs const*>(args);
        return s_ProtectedObjects.count((WorldObjectID)damage->ObjectID) != 0 ? DECOMP_SKIP : DECOMP_CONTINUE;
    }

    StoryPluginApi const s_Api = {sizeof(StoryPluginApi), IsConnected, Connect, Tick, FindObjects, MovePlayer, FlyPlayer, SetTarget, Shoot, Protect, DestroyObjects};
} // namespace

extern "C" __declspec(dllexport) StoryPluginApi const* __cdecl StoryPluginGetApi()
{
    return &s_Api;
}

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
{
    if (host->Host != DECOMP_HOST_LOCAL_SERVER)
        return 0;
    // The missions are deleted after the plugin is detached, and with them its actions.
    HMODULE module = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<char const*>(&s_Api), &module);
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_DAMAGE_ENTRY, DECOMP_HOOK_BEFORE, 0, BeforeDamage, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach()
{
    s_Controllers = nullptr;
    s_Host = nullptr;
    s_Missions.clear();
}
