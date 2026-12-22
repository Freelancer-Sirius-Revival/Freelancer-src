// The player's weapon groups: a group is an id and a list of launcher hardpoint names.
//
// The server keeps the groups as text, one "wg = %d, %s\n" line per hardpoint and then "\n"
// (SendToServer, IServer::SetWeaponGroup), and hands the text back through a client callback
// (ReadFromServer).
//
// Retail: freelancer.exe, a static weapon groups object.

#pragma once

#include "Common/Watchable.h"

#include <string>
#include <vector>

struct CObject;
struct IObjRW;

// Six slots have select, assign and fire commands. The save uses zero-based ids.
int const WEAPON_GROUP_COUNT = 6;
// FindGroupIndex() for an id without a group.
int const NO_WEAPON_GROUP_INDEX = -1;
// The current group while weapons are chosen one by one, outside any group.
int const NO_CURRENT_WEAPON_GROUP = -1;

// One group.
struct WeaponGroup
{
    std::vector<std::string> Hardpoints;
    int ID;
};

class WeaponGroups
{
public:
    // Everything zero / empty.
    WeaponGroups();
    // Delete every group, then the members (text, list, watcher).
    ~WeaponGroups();

    // Watch newShip's CWatchable (null stays null).
    void SetShip(IObjRW* newShip);

    // The index in m_Groups of the group with this id, NO_WEAPON_GROUP_INDEX if none.
    int FindGroupIndex(int id) const;

    // One bit per group containing this hardpoint, for the HUD.
    unsigned GetGroupMask(char const* hardpoint) const;

    // Make group id (created when missing, emptied otherwise) hold the
    // hardpoints of the watched ship's active launchers, then SendToServer.
    void StoreActive(int id);

    // The equipment ids of the watched ship's launchers named in group id into
    // outIDs; returns how many. At most maxIDs are stored.
    int GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs);

    // Toggle every launcher whose active state differs from its
    // membership in group id, re-aiming the guns that end up active; with no such group every
    // active launcher is toggled off.
    void Activate(int id);

    // Rebuild m_Text and send it with IServer::SetWeaponGroup.
    void SendToServer();

    // Replace the groups with the ones parsed out of the server's text.
    void ReadFromServer(char const* data, int size);

    int GetCurrent() const;
    void SetCurrent(int group);

    // Delete every group, then SendToServer.
    void Clear();

    // Append hardpoint to group id unless the group is missing or already
    // names it (DACOM stricmp); SendToServer only when appended.
    void AddHardpoint(int id, char const* hardpoint);

    // Drop hardpoint from the groups whose ids are 0 .. m_Groups.size()-1, then
    // SendToServer.
    void RemoveHardpoint(char const* hardpoint);

private:
    BaseWatcher m_Ship;                  // the ship whose launchers are grouped
    std::vector<WeaponGroup*> m_Groups;
    std::string m_Text;                  // the last text sent
    int m_Current;                       // NO_CURRENT_WEAPON_GROUP during a temporary selection

    // The watched ship's CObject: watched, IObjRW, IObjInspectImpl's CBase,
    // CBase::Cobject() -- a null anywhere gives null.
    CObject* GetShipObject() const;

    // Delete every group and empty m_Groups.
    void DeleteGroups();

    // The group with this id, appended when missing.
    WeaponGroup* FindOrAddGroup(int id);

    WeaponGroups(WeaponGroups const&) = delete;
    WeaponGroups& operator=(WeaponGroups const&) = delete;
};

extern WeaponGroups g_WeaponGroups;
