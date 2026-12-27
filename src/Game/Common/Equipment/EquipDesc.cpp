// EquipDesc and its lists.
//
// CARGO_BAY_HP_NAME needs the string cache, so StringCache.cpp is initialised before this file.
// Constants.cpp, Loadout.cpp and GoodList.cpp come after it.
//
// Retail: Common.dll.

#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/CallDacomStricmp.h"
#include "DACOM/DACOM.h"
#include "Objects/ObjectInternal.h"

#include <cstddef>
#include <list>
#include <set>
#include <vector>

// Constants local to this file.
namespace
{
    // More than any difference of two healths.
    constexpr float NO_MATCH_HEALTH_DIFF = 2.0f;
} // namespace

// Variables local to this file.
namespace
{
    // Each unknown id is logged once.
    std::set<GameArchetypeID> s_ReportedMissingCargoArchIDs;
} // namespace

CacheString const EquipDesc::CARGO_BAY_HP_NAME = { StringAlloc("BAY", false) };

// Retail: 0x06309ae0
EquipDesc::EquipDesc()
    : Cached(0)
    , ID(SUBOBJ_ID_NONE)
    , ArchID(NO_ARCHETYPE_ID)
    , Hardpoint(CARGO_BAY_HP_NAME)
    , Equipped(false)
    , Health(1.0f)
    , Count(1)
    , Mission(false)
    , Owner(0)
{
}

// Retail: 0x06263b70
unsigned short EquipDesc::GetID() const
{
    return ID;
}

// Retail: 0x06263b80
CacheString const& EquipDesc::GetHardpoint() const
{
    return Hardpoint;
}

// Retail: 0x06263ba0
float EquipDesc::GetStatus() const
{
    return Health;
}

// Retail: 0x06309b20
void EquipDesc::SetID(unsigned short newID)
{
    ID = newID;
}

void EquipDesc::SetArchID(GameArchetypeID arch)
{
    ArchID = arch;
}

// Retail: 0x0633bad0
void EquipDesc::SetCount(int newCount)
{
    Count = newCount;
}

// Retail: 0x06309b40
void EquipDesc::SetHardpoint(CacheString const& hp)
{
    Hardpoint = hp;
}

void EquipDesc::SetEquipped(unsigned char on)
{
    Equipped = on;
}

void EquipDesc::SetStatus(float healthValue)
{
    Health = healthValue;
}

// Retail: 0x06309b80
void EquipDesc::MakeInternal()
{
    Hardpoint = CARGO_BAY_HP_NAME;
}

// Retail: 0x06309b60
bool EquipDesc::IsInternal() const
{
    return Hardpoint.Value == CARGO_BAY_HP_NAME.Value;
}

bool EquipDesc::GetTemporary() const
{
    return Mission;
}

// Retail: 0x06309ad0
GameArchetypeID EquipDesc::GetArchID() const
{
    return ArchID;
}

// Retail: 0x06263b90
unsigned char EquipDesc::IsEquipped() const
{
    return Equipped;
}

// Retail: 0x06263bb0
int EquipDesc::GetCount() const
{
    return Count;
}

// Retail: 0x06263bd0
void EquipDesc::SetTemporary(bool on)
{
    Mission = on;
}

// Retail: 0x062629e0
int EquipDesc::GetOwner() const
{
    return (int)Owner;
}

void EquipDesc::SetOwner(int newOwner)
{
    Owner = (unsigned)newOwner;
}

// An archetype that does not exist, from a save file or the network, takes no space.
// Retail: 0x06309b90
double EquipDesc::GetCargoSpaceOccupied() const
{
    if (ArchID == NO_ARCHETYPE_ID)
        return 0.0;
    if (Hardpoint.Value != CARGO_BAY_HP_NAME.Value && !CmnCobject::g_ExternalEquipmentUsesHold)
        return 0.0;
    Archetype::CEquipmentArchetype const* arch = Archetype::g_EquipmentDB.Find(ArchID);
    if (arch == nullptr)
    {
        if (s_ReportedMissingCargoArchIDs.insert(ArchID).second)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Equipment 0x%08x of a cargo item does not exist; the "
                  "item occupies no cargo space\n",
                  __FILE__, __LINE__, (unsigned int)ArchID);
        }
        return 0.0;
    }
    return (double)Count * arch->Volume;
}

// The hardpoint names are compared without case.
bool EquipDesc::IsSameStack(EquipDesc const& other) const
{
    return ArchID == other.ArchID && Mission == other.Mission && Owner == other.Owner &&
           CallDacomStricmp(Hardpoint.Value, other.Hardpoint.Value) == 0;
}

// The healths of two damaged items are added. Below 1 the two become one item, from 1 on one item
// is full and the other keeps the rest.
void EquipDesc::AddToStack(EquipDesc const& added)
{
    // A health of NaN counts as full.
    if (!(Health < 1.0f))
    {
        Count += added.Count;
        Health = added.Health;
    }
    else if (!(added.Health < 1.0f))
    {
        Count += added.Count;
    }
    else
    {
        double const sum = (double)Health + added.Health;
        int const total = added.Count + Count;
        if (sum >= 1.0)
        {
            Count = total;
            Health = (float)(sum - 1.0);
        }
        else
        {
            Health = (float)sum;
            Count = total - 1;
        }
    }
}

// Retail: 0x06309e40
EquipDescVector::EquipDescVector(EquipDescList const& other)
    : m_Items(other.begin(), other.end())
{
}

// Retail: 0x06309be0
void EquipDescVector::Append(EquipDescVector const& other)
{
    m_Items.insert(m_Items.end(), other.m_Items.begin(), other.m_Items.end());
}

// Retail: 0x0630a0b0
int EquipDescVector::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        for (EquipDesc& item : m_Items)
        {
            if (!item.IsSameStack(desc))
                continue;
            item.AddToStack(desc);
            return 1;
        }
    }

    m_Items.push_back(desc);
    return 0;
}

// Retail: 0x0630a350
EquipDesc* EquipDescVector::TraverseEquipmentType(GameArchetypeID type, EquipDesc const* prev)
{
    for (EquipDesc& item : m_Items)
    {
        if (item.ArchID != type)
            continue;

        if (prev == nullptr)
            return &item;
        if (prev == &item)
            prev = nullptr;
    }
    return nullptr;
}

// The probe in tools/harnesses/fl_probe has a copy of the record.
static_assert(offsetof(EquipDesc, ID) == 2, "EquipDesc+2 id");
static_assert(offsetof(EquipDesc, ArchID) == 4, "EquipDesc+4 arch");
static_assert(offsetof(EquipDesc, Hardpoint) == 8, "EquipDesc+8 hp");
static_assert(offsetof(EquipDesc, Equipped) == 0x0C, "EquipDesc+0xC equipped");
static_assert(offsetof(EquipDesc, Health) == 0x10, "EquipDesc+0x10 health");
static_assert(offsetof(EquipDesc, Count) == 0x14, "EquipDesc+0x14 count");
static_assert(offsetof(EquipDesc, Mission) == 0x18, "EquipDesc+0x18 mission");
static_assert(offsetof(EquipDesc, Owner) == 0x1C, "EquipDesc+0x1C owner");

EquipDescList::EquipDescList()
    : m_Items()
{
}

EquipDescList::~EquipDescList()
{
}

// Retail: 0x0630a4d0
int EquipDescList::AddEquipmentItem(EquipDesc const& desc, bool combinable)
{
    if (combinable)
    {
        for (EquipDesc& item : m_Items)
        {
            if (!item.IsSameStack(desc))
                continue;
            item.AddToStack(desc);
            return 1;
        }
    }

    m_Items.push_back(desc);
    return 0;
}

// Retail: 0x0630a460
void EquipDescList::Append(EquipDescList const& other)
{
    for (EquipDesc const& item : other.m_Items)
        m_Items.push_back(item);
}

// Retail: 0x0630a380
EquipDescList::EquipDescList(EquipDescVector const& other)
    : m_Items(other.begin(), other.end())
{
}

// Retail: 0x0630a660
int EquipDescList::RemoveEquipmentItem(unsigned short id, int countToRemove)
{
    for (std::list<EquipDesc>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        EquipDesc& item = *it;
        if (item.ID != id)
            continue;

        if (countToRemove == REMOVE_WHOLE_STACK)
        {
            item.Count = 0;
        }
        else
        {
            item.Count -= countToRemove;
            item.Health = 1.0f;
        }

        if (item.Count == 0)
        {
            m_Items.erase(it);
            return 0;
        }
        return 1;
    }
    return -1;
}

EquipDesc* EquipDescList::FindEquipmentItem(unsigned short id)
{
    for (EquipDesc& item : m_Items)
    {
        if (item.ID == id)
            return &item;
    }
    return nullptr;
}

EquipDesc const* EquipDescList::FindEquipmentItem(unsigned short id) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(id);
}

// Retail: 0x0630a6e0
EquipDesc* EquipDescList::FindEquipmentItem(CacheString const& hp)
{
    for (EquipDesc& item : m_Items)
    {
        if (item.Hardpoint.Value == hp.Value)
            return &item;
    }
    return nullptr;
}

// Retail: 0x0630a6e0
EquipDesc const* EquipDescList::FindEquipmentItem(CacheString const& hp) const
{
    return const_cast<EquipDescList*>(this)->FindEquipmentItem(hp);
}

// Retail: 0x0630a710
EquipDesc* EquipDescList::TraverseEquipmentType(GameArchetypeID type, EquipDesc const* prev)
{
    for (EquipDesc& item : m_Items)
    {
        if (item.ArchID != type)
            continue;

        if (prev == nullptr)
            return &item;
        if (prev == &item)
            prev = nullptr;
    }
    return nullptr;
}

// Retail: 0x0630a750
EquipDesc const* EquipDescList::TraverseEquipmentType(GameArchetypeID type, EquipDesc const* prev) const
{
    return const_cast<EquipDescList*>(this)->TraverseEquipmentType(type, prev);
}

// The difference has a sign: a healthier item wins over one that is closer to targetHealth.
// Retail: 0x0630a790
EquipDesc const* EquipDescList::FindMatchingCargo(GameArchetypeID type, int needCount, float targetHealth) const
{
    if (ArchIsCombinable(type))
    {
        for (EquipDesc const& item : m_Items)
        {
            if (item.ArchID == type && !item.Mission && item.Count >= needCount)
                return &item;
        }
        return nullptr;
    }

    EquipDesc const* best = nullptr;
    float bestDiff = NO_MATCH_HEALTH_DIFF;
    for (EquipDesc const& item : m_Items)
    {
        if (item.ArchID != type || item.Mission || item.Equipped)
            continue;

        double const diff = (double)targetHealth - item.Health;
        if (diff < bestDiff)
        {
            bestDiff = (float)diff;
            best = &item;
        }
    }
    return best;
}

// The sum is rounded to float after each item.
// Retail: 0x0630a8e0
float EquipDescList::GetCargoSpaceOccupied() const
{
    float total = 0.0f;
    for (EquipDesc const& item : m_Items)
        total = (float)(item.GetCargoSpaceOccupied() + total);
    return total;
}

// For the other modules, see EquipDesc.h.
template class COMMON_API std::list<EquipDesc>;
template class COMMON_API std::vector<EquipDesc>;

// Exported for the other modules.
template class COMMON_API WeightedVector<ReputationGroupID>;
