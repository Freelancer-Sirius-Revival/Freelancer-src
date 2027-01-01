// The C interface between fl_probe.dll (probe/story.cpp) and the test DLL fl_probe_story_server.dll
// (test_plugins/story_server.cpp). Both run in the process and on the thread of the game in
// single player. The runner builds both from the same tree.

#pragma once

// kind: the name of the log line; counter: the name that `wait_event` counts, "" for none;
// fields: more JSON fields of the line, "" for none.
typedef void(__cdecl* StoryEventFn)(const char* kind, const char* counter, const char* fields);

struct StoryPluginApi
{
    unsigned int Size;

    // 0 before Connect and after the server has ended.
    int(__cdecl* IsConnected)();
    // activeControllers: s_ActiveControllers of Server.dll. clientObjects: s_ClientObjDB of
    // freelancer.exe.
    void(__cdecl* Connect)(const void* activeControllers, void* clientObjects, StoryEventFn event);

    // Once per frame after Connect: reports what has changed in the missions and sends the hits of
    // Shoot. paused: the server stands still, so there are no hits.
    void(__cdecl* Tick)(int paused);

    // The live objects of the running missions with this label or nickname, in the order of their
    // creation. Returns their number, at most capacity.
    int(__cdecl* FindObjects)(const char* label, unsigned int* objects, int capacity);

    // Places the player's ship in its system. 0 when it is not in space.
    int(__cdecl* MovePlayer)(const float position[3], const float orientation[9]);

    // Gives the player's ship the game's order to fly to a place, or to an object when object is
    // not 0, and to stop range metres before it. 0 when it is not in space.
    int(__cdecl* FlyPlayer)(const float position[3], unsigned int object, float range);

    // Selects the target of the player's ship as a click does. 0 while the client does not know
    // the object.
    int(__cdecl* SetTarget)(unsigned int object);

    // Reports hits of the player's gun on the objects with this label, one object after the other,
    // hitsPerFrame in each frame. Ends after `ships` destroyed objects or after `hits` hits;
    // 0 for no limit. munition: the nickname of the munition, "" for the first gun of the ship. A
    // new call replaces the last one; an empty label ends it. 0 for an unknown munition. attacker:
    // the ship whose hits they are, 0 for the player's.
    int(__cdecl* Shoot)(const char* label, const char* munition, int ships, int hits, int hitsPerFrame,
                        unsigned int attacker);

    // The objects with this label take no damage. An empty label removes all of them.
    void(__cdecl* Protect)(const char* label);

    // Destroys the objects with this label, as an explosion does, also when the mission has made
    // them invulnerable. Returns their number.
    int(__cdecl* DestroyObjects)(const char* label);

    // The same for the target of the player's ship. 0 when it has none.
    int(__cdecl* DestroyTarget)();

    // Saves the game as an automatic save, with the state of all missions. 0 when the player's ship
    // is not in space.
    int(__cdecl* SaveGame)();
};

#define STORY_PLUGIN_MODULE "fl_probe_story_server.dll"
#define STORY_PLUGIN_API_EXPORT "StoryPluginGetApi"
typedef const StoryPluginApi*(__cdecl* StoryPluginGetApiFn)();
