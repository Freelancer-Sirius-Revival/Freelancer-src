// The weapon groups of the player, and their text for the server.
//
// Retail: freelancer.exe, the weapon groups object.

#include "WeaponGroups.h"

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

#include <cstdio>
#include <cstring>
#include <string.h>

WeaponGroups g_WeaponGroups;

// Helpers local to this file.
namespace
{
    const size_t WEAPON_GROUP_LINE_SIZE = 0x1f0;

    bool WeaponGroupLineFits(int id, size_t nameLength)
    {
        char number[16];
        int const numberLength = sprintf(number, "%d", id);
        size_t const fixedChars = sizeof("wg = , \n");
        return fixedChars + (size_t)numberLength + nameLength <= WEAPON_GROUP_LINE_SIZE;
    }

    // Without the spaces. Moves cursor and left to the start of the next line.
    std::string ReadGroupName(unsigned char const*& cursor, int& left)
    {
        std::string name;
        while (left > 0 && *cursor >= ' ')
        {
            if (*cursor != ' ')
            {
                name.append(1, (char)*cursor);
            }
            ++cursor;
            --left;
        }
        while (left > 0 && *cursor < ' ')
        {
            ++cursor;
            --left;
        }
        return name;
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
    DeleteGroups();
}

void WeaponGroups::DeleteGroups()
{
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        WeaponGroup* const group = m_Groups[index];
        delete group;
    }
    m_Groups.erase(m_Groups.begin(), m_Groups.end());
}

CObject* WeaponGroups::GetShipObject() const
{
    CWatchable const* const watched = m_Ship.Target();
    if (watched == nullptr)
    {
        return nullptr;
    }
    IObjRW* const rw = ObjRwFromWatchable(watched);
    if (rw == nullptr)
    {
        return nullptr;
    }
    CBase* const base = static_cast<IObjInspectImpl*>(rw);
    if (base == nullptr)
    {
        return nullptr;
    }
    return base->Cobject();
}

// Retail: 0x004f5520
void WeaponGroups::SetShip(IObjRW* newShip)
{
    m_Ship.Set(newShip);
}

// Retail: 0x004f5540
int WeaponGroups::FindGroupIndex(int id) const
{
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        if (m_Groups[index]->ID == id)
        {
            return index;
        }
    }
    return NO_WEAPON_GROUP_INDEX;
}

// The names are compared without case, as in Activate.
unsigned WeaponGroups::GetGroupMask(char const* hardpoint) const
{
    unsigned mask = 0;
    for (WeaponGroup const* group : m_Groups)
    {
        if (group->ID < 0 || group->ID >= WEAPON_GROUP_COUNT)
            continue;
        for (std::string const& name : group->Hardpoints)
        {
            if (_stricmp(name.c_str(), hardpoint) == 0)
            {
                mask |= 1u << group->ID;
                break;
            }
        }
    }
    return mask;
}

// Retail: 0x004f5580
void WeaponGroups::StoreActive(int id)
{
    WeaponGroup* const group = FindOrAddGroup(id);
    group->Hardpoints.clear();

    CObject* const object = GetShipObject();
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        CEqObj* const eqObj = static_cast<CEqObj*>(object);
        EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
        CEquip* equip = eqObj->GetEquipManager().Traverse(walk);
        while (equip != nullptr)
        {
            char const* const hardpoint =
                static_cast<CExternalEquip*>(equip)->GetParentHPName().Value;
            if (equip->IsActive())
            {
                group->Hardpoints.push_back(std::string(hardpoint, std::strlen(hardpoint)));
            }
            equip = eqObj->GetEquipManager().Traverse(walk);
        }
    }

    SendToServer();
}

// In the order of the equipment, not of the names in the group.
// Retail: 0x004f5790
int WeaponGroups::GetGroupEquipIDs(int id, unsigned short* outIDs, int maxIDs)
{
    int const index = FindGroupIndex(id);
    if (index == NO_WEAPON_GROUP_INDEX)
    {
        return 0;
    }
    WeaponGroup const* const group = m_Groups[index];
    int const nameCount = (int)group->Hardpoints.size();

    int found = 0;
    CObject* const object = GetShipObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return found;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);
    CEquip* equip = eqObj->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        char const* const hardpoint =
            static_cast<CExternalEquip*>(equip)->GetParentHPName().Value;
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0)
            {
                if (found < maxIDs)
                {
                    outIDs[found] = equip->GetID();
                    ++found;
                }
                break;
            }
            if (found >= maxIDs)
            {
                break;
            }
        }
        equip = eqObj->GetEquipManager().Traverse(walk);
    }
    return found;
}

// The guns of the group also aim at the target of the ship. Without this group all weapons are
// switched off.
// Retail: 0x004f5920
void WeaponGroups::Activate(int id)
{
    int const index = FindGroupIndex(id);
    CObject* const object = GetShipObject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    EquipTraverser walk(EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN);

    if (index == NO_WEAPON_GROUP_INDEX)
    {
        CEquip* equip = eqObj->GetEquipManager().Traverse(walk);
        while (equip != nullptr)
        {
            if (equip->IsActive())
            {
                SpaceSendActivateItem(equip->GetID(), ACTIVATE_SUB_OP_TOGGLE);
            }
            equip = eqObj->GetEquipManager().Traverse(walk);
        }
        return;
    }

    WeaponGroup const* const group = m_Groups[index];
    int const nameCount = (int)group->Hardpoints.size();
    CEquip* equip = eqObj->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        char const* const hardpoint =
            static_cast<CExternalEquip*>(equip)->GetParentHPName().Value;
        bool const wasActive = equip->IsActive();
        bool inGroup = false;
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0)
            {
                inGroup = true;
                break;
            }
        }
        if (wasActive != inGroup)
        {
            SpaceSendActivateItem(equip->GetID(), ACTIVATE_SUB_OP_TOGGLE);

            CObject* const watched = GetShipObject();
            CShip* const shipObject = ObjectCast<CShip>(watched, CObject::CLASS_SHIP);
            if (equip->IsActive() && CEGun::Cast(equip) != nullptr && m_Ship.Target() != nullptr)
            {
                IObjRW* const rw = WatchedObject(m_Ship);
                if (rw != nullptr)
                {
                    unsigned short const equipID = equip->GetID();
                    IObjAffect* const affect = static_cast<IObjAffect*>(rw);
                    unsigned short const subTarget = shipObject->GetSubTarget();
                    IObjRW* const target = shipObject->GetTarget();
                    affect->SetGunTarget(&equipID, target,
                                    subTarget, (int)GetPlayerConnectionID());
                }
            }
        }
        equip = eqObj->GetEquipManager().Traverse(walk);
    }
}

// One line per hardpoint and an empty line at the end. The length does not count the terminator.
// Retail: 0x004f5c20
void WeaponGroups::SendToServer()
{
    m_Text.erase(0, std::string::npos);

    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        WeaponGroup const* const group = m_Groups[index];
        int const nameCount = (int)group->Hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            char line[WEAPON_GROUP_LINE_SIZE];
            sprintf(line, "wg = %d, %s\n", group->ID, group->Hardpoints[nameIndex].c_str());
            m_Text.append(line, std::strlen(line));
        }
    }
    m_Text.append("\n", 1);

    char const* const data = m_Text.c_str();
    g_Server->SetWeaponGroup(GetPlayerConnectionID(),
                             reinterpret_cast<unsigned char*>(const_cast<char*>(data)),
                             (int)std::strlen(data));
}

// Stops at the first line it does not understand and keeps the groups read so far.
// Retail: 0x004f5e50
void WeaponGroups::ReadFromServer(char const* data, int size)
{
    DeleteGroups();

    // Each line has the form "wg = <id>, <hardpoint>".
    unsigned char const* cursor = reinterpret_cast<unsigned char const*>(data);
    int left = size;
    while (left > 0)
    {
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue >= '0' && charValue <= '9')
            {
                break;
            }
            if (charValue < ' ')
            {
                return;
            }
            ++cursor;
            --left;
        }

        int id = 0;
        bool stoppedOnDigitEnd = false;
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue < '0' || charValue > '9')
            {
                stoppedOnDigitEnd = true;
                break;
            }
            id = id * 10 + (charValue - '0');
            ++cursor;
            --left;
        }

        if (stoppedOnDigitEnd)
        {
            bool atComma = false;
            while (left > 0)
            {
                unsigned char const charValue = *cursor;
                if (charValue == ',')
                {
                    atComma = true;
                    break;
                }
                if (charValue < ' ')
                {
                    return;
                }
                ++cursor;
                --left;
            }
            if (atComma)
            {
                while (left > 0)
                {
                    unsigned char const charValue = *cursor;
                    if (charValue != ',' && charValue != ' ')
                    {
                        break;
                    }
                    ++cursor;
                    --left;
                }
            }
        }

        std::string const name = ReadGroupName(cursor, left);

        // A name that is too long for the line buffer of SendToServer is left out.
        WeaponGroup* const group = FindOrAddGroup(id);
        if (WeaponGroupLineFits(id, name.size()))
        {
            char const* const nameText = name.c_str();
            group->Hardpoints.push_back(std::string(nameText, std::strlen(nameText)));
        }
    }
}

WeaponGroup* WeaponGroups::FindOrAddGroup(int id)
{
    int const index = FindGroupIndex(id);
    if (index != NO_WEAPON_GROUP_INDEX)
    {
        return m_Groups[index];
    }
    WeaponGroup* const group = new WeaponGroup;
    group->ID = id;
    m_Groups.insert(m_Groups.end(), group);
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
    DeleteGroups();
    SendToServer();
}

// Retail: 0x004f6200
void WeaponGroups::AddHardpoint(int id, char const* hardpoint)
{
    int const index = FindGroupIndex(id);
    if (index == NO_WEAPON_GROUP_INDEX)
    {
        return;
    }
    WeaponGroup* const group = m_Groups[index];
    int const nameCount = (int)group->Hardpoints.size();
    for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
    {
        if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0)
        {
            return;
        }
    }
    group->Hardpoints.push_back(std::string(hardpoint, std::strlen(hardpoint)));
    SendToServer();
}

// Looks only at the ids below the number of groups.
// Retail: 0x004f6380
void WeaponGroups::RemoveHardpoint(char const* hardpoint)
{
    int const count = (int)m_Groups.size();
    for (int groupID = 0; groupID < count; ++groupID)
    {
        int const index = FindGroupIndex(groupID);
        if (index == NO_WEAPON_GROUP_INDEX)
        {
            continue;
        }
        WeaponGroup* const group = m_Groups[index];
        int nameCount = (int)group->Hardpoints.size();
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) != 0)
                continue;

            group->Hardpoints.erase(group->Hardpoints.begin() + nameIndex);
            --nameCount;
            --nameIndex;
        }
    }
    SendToServer();
}
