// The ids of the parts of an object: collision groups, equipment and shields.
//
// Retail: Common.dll.

#include "Common/Object.h"

namespace SubObjectID
{
    // Constants local to this file.
    namespace
    {
        // The first id is one higher than the base.
        const int GROUP_ID_BASE = 3;
        const int EQUIP_ID_BASE = 0x21;
        const int EQUIP_ID_END = 0xffff;
    } // namespace

    // Retail: 0x06334550
    CollGroupIDMaker::CollGroupIDMaker()
        : m_NextID(GROUP_ID_BASE)
    {
    }

    // Retail: 0x06334560
    unsigned short CollGroupIDMaker::CreateGroupID()
    {
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x06334570
    void CollGroupIDMaker::Reset()
    {
        m_NextID = GROUP_ID_BASE;
    }

    // Retail: 0x06334580
    EquipIDMaker::EquipIDMaker()
        : m_NextID(EQUIP_ID_BASE)
    {
    }

    // Retail: 0x06334560
    unsigned short EquipIDMaker::CreateEquipID()
    {
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x06334590
    void EquipIDMaker::Reset()
    {
        m_NextID = EQUIP_ID_BASE;
    }

    // Retail: 0x063345a0
    ShieldIDMaker::ShieldIDMaker()
        : m_NextID(SHIELD_ID_BASE)
    {
    }

    // Retail: 0x06334560
    unsigned short ShieldIDMaker::CreateShieldID()
    {
        ++m_NextID;
        return m_NextID;
    }

    // Retail: 0x063345b0
    void ShieldIDMaker::Reset()
    {
        m_NextID = SHIELD_ID_BASE;
    }

    // Retail: 0x063344f0
    bool IsArchGroupID(unsigned short id)
    {
        return id >= GROUP_ID_BASE && id < EQUIP_ID_BASE;
    }

    // Retail: 0x06334510
    bool IsEquipID(unsigned short id)
    {
        // Also true for the ids of shields.
        return id >= EQUIP_ID_BASE && id < EQUIP_ID_END;
    }

    // Retail: 0x06334530
    bool IsShieldEquipID(unsigned short id)
    {
        return id >= SHIELD_ID_BASE && id < EQUIP_ID_END;
    }
}
