// SubObjectID: the id makers for collision groups, equipment and shields, and the range tests on
// sub-object ids.
//
// Retail: Common.dll.

#include "Common/Object.h"

// ============================================================================
// SubObjectID implementation
// ============================================================================

namespace SubObjectID
{
    // Constants local to this file.
    namespace
    {
        // Each maker increments before returning an ID. The range tests include the seed itself.
        const int GROUP_ID_BASE = 3;
        const int EQUIP_ID_BASE = 0x21;
        const int SHIELD_ID_BASE = 0xfff0;
        const int EQUIP_ID_END = 0xffff;
    } // namespace

    // The first generated group ID is 4.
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
        // Range checks, not bit tests.
        return id >= GROUP_ID_BASE && id < EQUIP_ID_BASE;
    }

    // Retail: 0x06334510
    bool IsEquipID(unsigned short id)
    {
        // Also covers the shield sub-range; callers test IsShieldEquipID first
        // to tell shields apart.
        return id >= EQUIP_ID_BASE && id < EQUIP_ID_END;
    }

    // Retail: 0x06334530
    bool IsShieldEquipID(unsigned short id)
    {
        return id >= SHIELD_ID_BASE && id < EQUIP_ID_END;
    }
}
