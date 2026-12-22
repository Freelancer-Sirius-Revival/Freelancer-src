// DamageEntry and DamageList: the record of damage dealt to the sub-objects of an object.
//
// A DamageList holds the hit points left per sub-object id with the fate of each, the cause of
// the damage, the inflictor and its owning player, and whether the object was destroyed.
//
// Retail: Common.dll.

#include "Common/CmnMisc.h"
#include "Common/DamageList.h"

// Constants local to this file.
namespace
{
    // The hit points of a default DamageEntry and of a sub-object with no entry.
    constexpr float NO_ENTRY_HIT_POINTS = -1.0f;
} // namespace

// ============================================================================
// DamageEntry
// ============================================================================

// Retail: 0x06280f00
DamageEntry::DamageEntry()
    : SubObjID(SUBOBJ_ID_NONE)
    , HitPts(NO_ENTRY_HIT_POINTS)
    , Fate(SubObjFate::NONE)
{
}

// Retail: 0x062bbb20
bool DamageEntry::operator==(DamageEntry const& other) const
{
    return SubObjID == other.SubObjID
        && HitPts == other.HitPts
        && Fate == other.Fate;
}

// Retail: 0x062bbb50
bool DamageEntry::operator!=(DamageEntry const& other) const
{
    return !(*this == other);
}

// Retail: 0x062bbb90
bool DamageEntry::operator<(DamageEntry const& other) const
{
    // operator< and operator> are swapped (this one is "greater than").
    return other.SubObjID < SubObjID;
}

// Retail: 0x062bbbb0
bool DamageEntry::operator>(DamageEntry const& other) const
{
    // Swapped with operator<, see above.
    return SubObjID < other.SubObjID;
}

// ============================================================================
// DamageList
// ============================================================================

// Retail: 0x06280f70
DamageList::DamageList()
    : Count(0)
    , Destroyed(false)
    , Cause(DamageCause::UNKNOWN)
    , InflictorID(0)
    , InflictorOwner(0)
{
}

DamageList::~DamageList()
{
    // std::list's own destructor frees the nodes.
}

// Keep the lowest hit points and highest fate per sub-object. Hull loss marks the object destroyed.
// Retail: 0x062bbc00
void DamageList::AddDamageEntry(unsigned short subObjID, float hitPts, DamageEntry::SubObjFate fate)
{
    bool found = false;
    for (DamageEntry& entry : Entries)
    {
        if (entry.SubObjID != subObjID)
            continue;

        // The old value is kept only when strictly less; equal or unordered stores the new.
        entry.HitPts = (entry.HitPts < hitPts) ? entry.HitPts : hitPts;
        if ((int)fate > (int)entry.Fate)
            entry.Fate = fate;
        found = true;
        break;
    }
    if (!found)
    {
        DamageEntry newEntry;
        newEntry.SubObjID = subObjID;
        newEntry.HitPts = hitPts;
        newEntry.Fate = fate;
        Entries.push_back(newEntry);
        ++Count;
    }

    if (subObjID == SUBOBJ_ID_ROOT && hitPts <= 0.0f)
        Destroyed = true;
}

// Retail: 0x062bbbd0
float DamageList::GetHitPtsLeft(unsigned short subObjID) const
{
    // NO_ENTRY_HIT_POINTS (DamageEntry's default) when there is no entry.
    for (DamageEntry const& entry : Entries)
    {
        if (entry.SubObjID == subObjID)
            return entry.HitPts;
    }
    return NO_ENTRY_HIT_POINTS;
}

// Retail: 0x06263a70
DamageCause DamageList::GetCause() const
{
    return Cause;
}

// Retail: 0x06332f50
void DamageList::SetCause(DamageCause newCause)
{
    Cause = newCause;
}

unsigned int DamageList::GetInflictorID() const
{
    return InflictorID;
}

// Retail: 0x0633bad0
void DamageList::SetInflictorID(unsigned int id)
{
    InflictorID = id;
}

unsigned int DamageList::GetInflictorOwnerPlayer() const
{
    return InflictorOwner;
}

// Retail: 0x0629afd0
void DamageList::SetInflictorOwnerPlayer(unsigned int player)
{
    InflictorOwner = player;
}

bool DamageList::IsDestroyed() const
{
    return Destroyed;
}

// Retail: 0x06309b50
void DamageList::SetDestroyed(bool value)
{
    Destroyed = value;
}

// Retail: 0x06280fb0
bool DamageList::IsInflictorAPlayer() const
{
    return InflictorOwner != 0;
}

// Retail: 0x062bbce0
char const* DamageList::DmgCauseToString(DamageCause value)
{
    switch (value)
    {
    case DamageCause::UNKNOWN: return "unknown";
    case DamageCause::COLLISION: return "collision";
    case DamageCause::GUN: return "gun";
    case DamageCause::GUIDED_HIT: return "guided hit";
    case DamageCause::EXPLOSION: return "explosion";
    case DamageCause::MISSILE_TORPEDO: return "missile or torpedo";
    case DamageCause::CRUISE_DISRUPTER: return "cruise disrupter";
    case DamageCause::MINE: return "mine";
    case DamageCause::ZONE_DAMAGE: return "zone damage";
    case DamageCause::REPAIR_DROID: return "repair droid";
    case DamageCause::REPAIR_KIT: return "repair kit";
    case DamageCause::SHIELD_BATTERY: return "shield battery";
    case DamageCause::LOOT_DECAY: return "loot decay";
    case DamageCause::FUSE: return "fuse";
    case DamageCause::CARGO_POD_JETTISON: return "cargo pod jettison";
    case DamageCause::DRAIN_SHIELDS: return "drain shields";
    case DamageCause::PENDING: return "pending";
    case DamageCause::INITIAL_SYNC: return "initial sync";
    case DamageCause::WEAPON_RECOVERY: return "weapon recovery";
    case DamageCause::DUMMY_DISRUPTER: return "dummy disrupter";
    }
    return "???";
}

// ===========================================================================
// Common.dll exports its std::list<DamageEntry> instantiation. The importing declaration is in
// DamageList.h.
// ===========================================================================
template class COMMON_API std::list<DamageEntry>;
