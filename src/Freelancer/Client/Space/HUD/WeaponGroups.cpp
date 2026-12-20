// The player's weapon groups: group and hardpoint bookkeeping, and the text exchange with the
// server.
//
// The class is declared in WeaponGroups.h.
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
    // The size of SendToServer's line buffer.
    const size_t WEAPON_GROUP_LINE_SIZE = 0x1f0;

    // True when SendToServer's line "wg = %d, %s\n" for id and a name of nameLength characters,
    // with its terminator, fits that buffer.
    bool WeaponGroupLineFits(int id, size_t nameLength)
    {
        char number[16];
        int const numberLength = sprintf(number, "%d", id);
        // The format's own characters and the terminator.
        size_t const fixedChars = sizeof("wg = , \n");
        return fixedChars + (size_t)numberLength + nameLength <= WEAPON_GROUP_LINE_SIZE;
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
    // Then the member destructors.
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
    // Watches the ship's CWatchable (null stays null).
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

// Use the same case-insensitive hardpoint names as Activate. A save can list groups
// out of order or omit empty slots.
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

// Replace the group's hardpoint list and send all groups even if no ship is watched.
// Retail: 0x004f5580
void WeaponGroups::StoreActive(int id)
{
    // The group, or a new one appended.
    WeaponGroup* group = nullptr;
    int const count = (int)m_Groups.size();
    for (int index = 0; index < count; ++index)
    {
        if (m_Groups[index]->ID == id)
        {
            group = m_Groups[index];
            break;
        }
    }
    if (group != nullptr)
    {
        group->Hardpoints.erase(group->Hardpoints.begin(), group->Hardpoints.end());
    }
    else
    {
        group = new WeaponGroup;
        group->ID = id;
        m_Groups.insert(m_Groups.end(), group);
    }

    // The watched CEqObj's launchers; the hardpoint is read before IsActive; an
    // active one's name is appended.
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

    // Every exit sends.
    SendToServer();
}

// Resolve hardpoint names against the current ship in equipment traversal order.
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
        // The first matching name stores the id; a mismatch with the output already full moves
        // on to the next launcher.
        for (int nameIndex = 0; nameIndex < nameCount; ++nameIndex)
        {
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
            {
                // At most maxIDs are stored. The original tests found against maxIDs only on a
                // mismatch.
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

// Toggle launchers to match the group and retarget newly active guns. A missing group
// switches all active launchers off.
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
        // No such group -- toggle every active launcher off. The hardpoint is fetched and not
        // used.
        CEquip* equip = eqObj->GetEquipManager().Traverse(walk);
        while (equip != nullptr)
        {
            static_cast<CExternalEquip*>(equip)->GetParentHPName();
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
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
            {
                inGroup = true;
                break;
            }
        }
        if (wasActive != inGroup)
        {
            SpaceSendActivateItem(equip->GetID(), ACTIVATE_SUB_OP_TOGGLE);

            // The watched ship; a launcher that is active now and is a gun is aimed at the ship's
            // target.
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

// Send one line per hardpoint and a final blank line. The byte count excludes the terminator.
// Retail: 0x004f5c20
void WeaponGroups::SendToServer()
{
    m_Text.erase(0, std::string::npos);

    // One line per hardpoint, groups in list order.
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

    // IServer::SetWeaponGroup with the player connection and the text's strlen.
    char const* const data = m_Text.c_str();
    g_Server->SetWeaponGroup(GetPlayerConnectionID(),
                             reinterpret_cast<unsigned char*>(const_cast<char*>(data)),
                             (int)std::strlen(data));
}

// Discard the previous groups before reading the bounded text. A partial parse leaves
// the groups already read in place.
// Retail: 0x004f5e50
void WeaponGroups::ReadFromServer(char const* data, int size)
{
    DeleteGroups();

    // Lines "<digits> , <name>" -- every compare is unsigned; a control character (below ' ')
    // where a digit or a comma is expected ends the parse, and one inside a name ends that name
    // (the control run after it is skipped).
    unsigned char const* cursor = reinterpret_cast<unsigned char const*>(data);
    int left = size;
    while (left > 0)
    {
        // To the first digit.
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
            // To the comma.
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
                // Past the commas and spaces.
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

        // The name, spaces dropped, up to a control character; then past the control run.
        std::string name;
        while (left > 0)
        {
            unsigned char const charValue = *cursor;
            if (charValue < ' ')
            {
                // The first loop stops at once here (the character is below ' '); the second
                // skips while below ' '.
                while (left > 0 && *cursor > ' ')
                {
                    ++cursor;
                    --left;
                }
                while (left > 0 && *cursor < ' ')
                {
                    ++cursor;
                    --left;
                }
                break;
            }
            if (charValue != ' ')
            {
                name.append(1, (char)charValue);
            }
            ++cursor;
            --left;
        }

        // The group with this id (appended when missing) gets the name. A name whose line would
        // not fit SendToServer's fixed-size line buffer is not stored. The original stores it
        // and overruns that buffer.
        WeaponGroup* group = nullptr;
        int const count = (int)m_Groups.size();
        for (int index = 0; index < count; ++index)
        {
            if (m_Groups[index]->ID == id)
            {
                group = m_Groups[index];
                break;
            }
        }
        if (group == nullptr)
        {
            group = new WeaponGroup;
            group->ID = id;
            m_Groups.insert(m_Groups.end(), group);
        }
        if (WeaponGroupLineFits(id, name.size()))
        {
            char const* const nameText = name.c_str();
            group->Hardpoints.push_back(std::string(nameText, std::strlen(nameText)));
        }
    }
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

// Send the empty list to the server without changing the current group ID.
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
        if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) == 0) // DACOM stricmp
        {
            return;
        }
    }
    group->Hardpoints.push_back(std::string(hardpoint, std::strlen(hardpoint)));
    SendToServer();
}

// Search IDs from zero up to the group count. Sparse higher IDs are skipped, and the
// list is sent even if no name matched.
// Retail: 0x004f6380
void WeaponGroups::RemoveHardpoint(char const* hardpoint)
{
    // The group count is read once; ids 0 .. count - 1 are looked up afresh.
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
            if (_stricmp(group->Hardpoints[nameIndex].c_str(), hardpoint) != 0) // DACOM stricmp
                continue;

            // The same index is looked at again.
            group->Hardpoints.erase(group->Hardpoints.begin() + nameIndex);
            --nameCount;
            --nameIndex;
        }
    }
    SendToServer();
}
