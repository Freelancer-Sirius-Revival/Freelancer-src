// The weapon groups of the player. The server stores them as text with one line "wg = <id>,
// <hardpoint>" per weapon and an empty line at the end.
//
// Retail: freelancer.exe, a static weapon groups object.

#pragma once

#include "Common/Watchable.h"

#include <string>
#include <vector>

class CEquip;
struct CObject;
struct IObjRW;

// Ids are 0 to 5.
int const WEAPON_GROUP_COUNT = 6;
int const NO_WEAPON_GROUP_INDEX = -1;
// Weapons are chosen one by one.
int const NO_CURRENT_WEAPON_GROUP = -1;

struct WeaponGroup
{
    std::vector<std::string> Hardpoints;
    int ID = 0;
};

class WeaponGroups
{
public:
    WeaponGroups();
    ~WeaponGroups();

    void SetShip(IObjRW const* newShip);

    // NO_WEAPON_GROUP_INDEX when there is none.
    int FindGroupIndex(int id) const;

    // A bit for each group with this hardpoint.
    unsigned GetGroupMask(char const* hardpoint) const;

    // The group gets the active weapons of the ship. Also sent to the server.
    void StoreActive(int id);

    // Returns the number of ids, at most maxIDs.
    int GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs);

    // Switches on the weapons of the group and all others off.
    void Activate(int id);

    void SendToServer();

    void ReadFromServer(char const* data, int size);

    int GetCurrent() const;
    void SetCurrent(int group);

    void Clear();

    // Nothing happens when the group does not exist or already has the hardpoint. Also sent to
    // the server.
    void AddHardpoint(int id, char const* hardpoint);

    // Also sent to the server.
    void RemoveHardpoint(char const* hardpoint);

private:
    BaseWatcher m_Ship;
    std::vector<WeaponGroup> m_Groups;
    std::string m_Text;                  // for SetWeaponGroup, which borrows the bytes in single player
    int m_Current;                       // NO_CURRENT_WEAPON_GROUP when weapons are chosen one by one

    // Null without a ship.
    CObject* GetShipObject() const;

    // The reference is valid until the next new group.
    WeaponGroup& FindOrAddGroup(int id);

    // gun is on m_Ship.
    void AimAtShipTarget(CEquip const* gun);

    WeaponGroups(WeaponGroups const&) = delete;
    WeaponGroups& operator=(WeaponGroups const&) = delete;
};

extern WeaponGroups g_WeaponGroups;
