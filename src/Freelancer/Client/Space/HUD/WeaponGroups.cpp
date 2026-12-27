// The weapon groups of the player, and their text for the server.
//
// Retail: freelancer.exe, the weapon groups object.

#include "WeaponGroups.h"
#include "HUDTargetBase.h"

#include "HUD.h"
#include "Network/LoginMgr.h"
#include "Space/PlayerSpawn.h"

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Space/Cameras/SpaceCamera.h"

#include <algorithm>
#include <string.h>
#include <string_view>

WeaponGroups g_WeaponGroups;

namespace
{
    // The server refuses a text with a longer line, '\n' included.
    const size_t MAX_WEAPON_GROUP_LINE_LENGTH = 0x1ef;

    const int WEAPON_EQUIP_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN;

    std::string WeaponGroupLine(int id, const std::string& hardpoint)
    {
        return "wg = " + std::to_string(id) + ", " + hardpoint + "\n";
    }

    bool IsDigit(char character)
    {
        return character >= '0' && character <= '9';
    }

    bool IsComma(char character)
    {
        return character == ',';
    }

    bool IsControl(char character)
    {
        return (unsigned char)character < ' ';
    }

    // Moves text to the first character for which isWanted is true, or to its end. False when a
    // control character comes first.
    bool SkipTo(std::string_view& text, bool (*isWanted)(char))
    {
        while (!text.empty() && !isWanted(text.front()))
        {
            if (IsControl(text.front()))
                return false;
            text.remove_prefix(1);
        }
        return true;
    }

    int ReadGroupID(std::string_view& text)
    {
        int id = 0;
        for (; !text.empty() && IsDigit(text.front()); text.remove_prefix(1))
            id = id * 10 + (text.front() - '0');
        return id;
    }

    // Without the spaces. Moves text to the start of the next line.
    std::string ReadGroupName(std::string_view& text)
    {
        std::string name;
        for (; !text.empty() && !IsControl(text.front()); text.remove_prefix(1))
        {
            if (text.front() != ' ')
                name += text.front();
        }
        while (!text.empty() && IsControl(text.front()))
            text.remove_prefix(1);
        return name;
    }

    // The names are compared without case.
    bool HasHardpoint(const WeaponGroup& group, const char* hardpoint)
    {
        return std::any_of(group.Hardpoints.begin(), group.Hardpoints.end(),
                           [hardpoint](const std::string& name) { return _stricmp(name.c_str(), hardpoint) == 0; });
    }

    CacheString HardpointOf(const CEquip* weapon)
    {
        return static_cast<const CExternalEquip*>(weapon)->GetParentHPName();
    }
} // namespace

// Retail: 0x004f53b0
WeaponGroups::WeaponGroups()
    : m_Current(0)
{
}

// Retail: 0x004f5410
WeaponGroups::~WeaponGroups()
{
}

CObject* WeaponGroups::GetShipObject() const
{
    return CObjectOfObjRW(WatchedObject(m_Ship));
}

// Retail: 0x004f5520
void WeaponGroups::SetShip(const IObjRW* newShip)
{
    m_Ship.Set(newShip);
}

// Retail: 0x004f5540
int WeaponGroups::FindGroupIndex(int id) const
{
    const int count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        if (m_Groups[index].ID == id)
        {
            return index;
        }
    }
    return NO_WEAPON_GROUP_INDEX;
}

unsigned WeaponGroups::GetGroupMask(const char* hardpoint) const
{
    unsigned mask = 0;
    for (const WeaponGroup& group : m_Groups)
    {
        if (group.ID >= 0 && group.ID < WEAPON_GROUP_COUNT && HasHardpoint(group, hardpoint))
            mask |= 1u << group.ID;
    }
    return mask;
}

// Retail: 0x004f5580
void WeaponGroups::StoreActive(int id)
{
    WeaponGroup& group = FindOrAddGroup(id);
    group.Hardpoints.clear();

    CEqObj* const ship = ObjectCast<CEqObj>(GetShipObject(), CObject::CLASS_EQ_OBJ);
    if (ship != nullptr)
    {
        EquipTraverser walk(WEAPON_EQUIP_MASK);
        while (const CEquip* weapon = ship->GetEquipManager().Traverse(walk))
        {
            if (weapon->IsActive())
                group.Hardpoints.push_back(HardpointOf(weapon).Value);
        }
    }

    SendToServer();
}

// In the order of the equipment, not of the names in the group.
// Retail: 0x004f5790
int WeaponGroups::GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs)
{
    const int index = FindGroupIndex(id);
    CEqObj* const ship = ObjectCast<CEqObj>(GetShipObject(), CObject::CLASS_EQ_OBJ);
    if (index == NO_WEAPON_GROUP_INDEX || ship == nullptr)
        return 0;

    int found = 0;
    EquipTraverser walk(WEAPON_EQUIP_MASK);
    while (const CEquip* weapon = ship->GetEquipManager().Traverse(walk))
    {
        if (found < maxIDs && HasHardpoint(m_Groups[index], HardpointOf(weapon).Value))
        {
            outIDs[found] = weapon->GetID();
            ++found;
        }
    }
    return found;
}

void WeaponGroups::AimAtShipTarget(const CEquip* gun)
{
    IObjRW* const shipRW = WatchedObject(m_Ship);
    const CShip* const ship = ObjectCast<CShip>(GetShipObject(), CObject::CLASS_SHIP);
    if (ship == nullptr)
        return;
    const unsigned short gunID = gun->GetID();
    static_cast<IObjAffect*>(shipRW)->SetGunTarget(&gunID, ship->GetTarget(), ship->GetSubTarget(),
                                                   GetPlayerConnectionID());
}

// The guns of the group also aim at the target of the ship. Without this group all weapons are
// switched off.
// Retail: 0x004f5920
void WeaponGroups::Activate(int id)
{
    CEqObj* const ship = ObjectCast<CEqObj>(GetShipObject(), CObject::CLASS_EQ_OBJ);
    if (ship == nullptr)
        return;

    const int index = FindGroupIndex(id);
    EquipTraverser walk(WEAPON_EQUIP_MASK);
    while (CEquip* weapon = ship->GetEquipManager().Traverse(walk))
    {
        const bool inGroup =
            index != NO_WEAPON_GROUP_INDEX && HasHardpoint(m_Groups[index], HardpointOf(weapon).Value);
        if (weapon->IsActive() == inGroup)
            continue;
        SpaceSendActivateItem(weapon->GetID(), ACTIVATE_SUB_OP_TOGGLE);
        if (weapon->IsActive() && CEGun::Cast(weapon) != nullptr)
            AimAtShipTarget(weapon);
    }
}

// One line per hardpoint and an empty line at the end. The length does not count the terminator.
// Retail: 0x004f5c20
void WeaponGroups::SendToServer()
{
    std::string text;
    for (const WeaponGroup& group : m_Groups)
    {
        for (const std::string& hardpoint : group.Hardpoints)
            text += WeaponGroupLine(group.ID, hardpoint);
    }
    text += '\n';

    g_Server->SetWeaponGroup(GetPlayerConnectionID(), reinterpret_cast<unsigned char*>(text.data()),
                             (int)text.size());
}

// Each line has the form "wg = <id>, <hardpoint>". Stops at the first line it does not understand
// and keeps the groups read so far.
// Retail: 0x004f5e50
void WeaponGroups::ReadFromServer(const char* data, int size)
{
    m_Groups.clear();

    std::string_view text(data, (size_t)(std::max)(size, 0));
    while (!text.empty())
    {
        if (!SkipTo(text, IsDigit))
            return;
        const int id = ReadGroupID(text);
        if (!SkipTo(text, IsComma))
            return;
        text.remove_prefix((std::min)(text.find_first_not_of(", "), text.size()));
        const std::string hardpoint = ReadGroupName(text);

        WeaponGroup& group = FindOrAddGroup(id);
        if (WeaponGroupLine(id, hardpoint).size() <= MAX_WEAPON_GROUP_LINE_LENGTH)
            group.Hardpoints.push_back(hardpoint);
    }
}

WeaponGroup& WeaponGroups::FindOrAddGroup(int id)
{
    const int index = FindGroupIndex(id);
    if (index != NO_WEAPON_GROUP_INDEX)
        return m_Groups[index];
    WeaponGroup& group = m_Groups.emplace_back();
    group.ID = id;
    return group;
}

// Retail: 0x004f6170
int WeaponGroups::GetCurrent() const
{
    return m_Current;
}

// Retail: 0x004f6180
void WeaponGroups::SetCurrent(int group)
{
    m_Current = group;
}

// The number of the current group stays.
// Retail: 0x004f6190
void WeaponGroups::Clear()
{
    m_Groups.clear();
    SendToServer();
}

// Retail: 0x004f6200
void WeaponGroups::AddHardpoint(int id, const char* hardpoint)
{
    const int index = FindGroupIndex(id);
    if (index == NO_WEAPON_GROUP_INDEX || HasHardpoint(m_Groups[index], hardpoint))
        return;
    m_Groups[index].Hardpoints.push_back(hardpoint);
    SendToServer();
}

// Retail: 0x004f6380
void WeaponGroups::RemoveHardpoint(const char* hardpoint)
{
    // Mounted items of older savegames can have no hardpoint name.
    if (hardpoint == nullptr)
        return;
    for (WeaponGroup& group : m_Groups)
    {
        std::vector<std::string>& names = group.Hardpoints;
        names.erase(std::remove_if(names.begin(), names.end(),
                                   [hardpoint](const std::string& name)
                                   { return _stricmp(name.c_str(), hardpoint) == 0; }),
                    names.end());
    }
    SendToServer();
}
