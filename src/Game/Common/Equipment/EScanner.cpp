// ScanList and CEScanner.
//
// Retail: Common.dll, class CEScanner.

#include "Common/Equip.h"
#include "Common/Geometry.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Solar.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Helpers local to this file.
namespace
{
    const float SCANNER_ONE = 1.0f;

    // A scanner on a solar that does not move leaves out the solars and the asteroids.
    constexpr unsigned SCAN_TYPES = OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_GUIDED |
                                    OBJ_MINE | OBJ_LOOT | OBJ_ASTEROID;
    constexpr unsigned STATIC_SOLAR_SCAN_TYPES = OBJ_SHIP_MASK | OBJ_GUIDED | OBJ_MINE | OBJ_LOOT;

    bool s_AlwaysScan = false;

    const DecompExtended::Key SCANNER_KEYS[] = {
        DecompExtended::Bool("Scanner", "always_scan", &s_AlwaysScan, false, DecompExtended::SIDE_BOTH,
                           "On: every ship's scanner refreshes its contact list each tick, also "
                           "on NPC ships in the server and on the ships a process updates in "
                           "reduced form; NPC countermeasure droppers then see incoming "
                           "missiles. Costs one range query per ship per tick."),
    };

    DecompExtended::Registration s_ScannerKeysRegistration(SCANNER_KEYS);

    CWatchable const* ScannerWatchableOf(IObjRW* obj)
    {
        return obj;
    }
} // namespace

// Retail: 0x062c2610
ScanList::ScanList()
    : m_Count(0)
    , m_Capacity(ENTRY_CAPACITY)
{
}

// The entries keep watching their objects until they are overwritten.
// Retail: 0x062c2660
void ScanList::Reset()
{
    m_Count = 0;
    m_Capacity = ENTRY_CAPACITY;
}

// Retail: 0x062c2680
bool ScanList::Add(IObjRW* obj)
{
    if (m_Count >= m_Capacity)
        return false;
    int index = m_Count;
    ++m_Count;
    m_Entries[index].Set(ScannerWatchableOf(obj));
    return true;
}

// Retail: 0x062c26c0
void ScanList::Remove(IObjRW* obj)
{
    int writeIndex = 0;
    for (int readIndex = 0; readIndex < m_Count; ++readIndex)
    {
        CWatchable const* watched = m_Entries[readIndex].Target();
        IObjRW* watchedOwner = (watched != nullptr)
            ? const_cast<IObjRW*>(static_cast<IObjRW const*>(watched))
            : nullptr;
        if (watchedOwner != obj)
        {
            m_Entries[writeIndex].Set(ScannerWatchableOf(watchedOwner));
            ++writeIndex;
        }
    }
    m_Count = writeIndex;
}

// Solars come from the spatial partition, the other types from a walk over all objects. The filter
// decides about each object. Returns the number of new entries.
// Retail: 0x062c2720
int ScanList::AddInRange(Vector const& pos, float range, IObjDB* db, unsigned typeMask,
                           CFilter* filt)
{
    float rangeSq = range * range;
    int added = 0;

    if (typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK)
    {
        ISpatialPartition* bucket = db->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        if (bucket != nullptr)
        {
            Geometry::Sphere sphere;
            sphere.center = pos;
            sphere.radius = range;
            SpatialQueryResult query;
            query.Capacity = sizeof(query.Items) / sizeof(query.Items[0]);
            query.Count = 0;

            if (bucket->QuerySphere(&sphere, &query) != 0)
            {
                for (unsigned index = 0; index < query.Count; ++index)
                {
                    if (m_Count >= m_Capacity)
                        break;
                    IObjRW* candidate = static_cast<IObjRW*>(query.Items[index]);
                    if (!filt->AddObj(candidate))
                        continue;
                    Add(candidate);
                    ++added;
                }
            }
        }
    }

    ObjDBCursor iterState(typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK);

    IObjRW* candidate = db->GetNext(&iterState);
    while (candidate != nullptr)
    {
        Vector const* candPos = &candidate->GetPosition();

        double dx = (double)candPos->x - pos.x;
        double dy = (double)candPos->y - pos.y;
        double dz = (double)candPos->z - pos.z;
        double distSq = (dx * dx + dy * dy) + dz * dz;
        if (distSq < rangeSq)
        {
            if (m_Count >= m_Capacity)
                return added;
            if (filt->AddObj(candidate))
            {
                Add(candidate);
                ++added;
            }
        }

        candidate = db->GetNext(&iterState);
    }

    return added;
}

// Helpers local to this file.
namespace
{
    bool OwnerIsStaticSolar(CEqObj const* owner)
    {
        if (owner == nullptr)
            return false;
        if (!IsObjectClass(owner, CObject::CLASS_SOLAR))
            return false;
        return !static_cast<CSolar const*>(owner)->IsDynamic();
    }
} // namespace

// Retail: 0x0629f4e0
CEScanner::CEScanner(CEqObj* ownerObj, unsigned short equipID, Archetype::CScannerArchetype const* archObj,
                     bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_SCANNER, ownerObj, equipID, archObj, missionFlag)
{
    CachedTypeMask = 0;
    CEquip::Activate(true);
}

// Retail: 0x0629f590
CEScanner::~CEScanner()
{
    CEquip::Destroy();
}

// A type without a hit counts as scanned, too.
// Retail: 0x0629f630
void CEScanner::ScanForTypes(unsigned typeMask)
{
    if (!IsFunctioning())
        return;
    if (m_Owner->GetObjectDatabase() == nullptr)
        return;

    unsigned effectiveMask = typeMask;
    if (OwnerIsStaticSolar(m_Owner))
        effectiveMask = typeMask & ~OBJ_SOLAR_NO_WAYPOINT_MASK & ~OBJ_ASTEROID;

    unsigned const newTypes = effectiveMask & ~CachedTypeMask;

    double const interference = m_Owner->GetScannerInterference();
    float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);

    Vector const& ownerPos = m_Owner->GetPosition();

    Scans.AddInRange(ownerPos, range, m_Owner->GetObjectDatabase(), newTypes, this);

    CachedTypeMask |= newTypes;
}

// Retail: 0x0629f6d0
void CEScanner::ClearCache()
{
    Scans.Reset();
    CachedTypeMask = 0;
}

// The list is made new in every tick. The volatile read takes the value from memory, not the
// compile-time constant.
// Retail: 0x0629f6f0
bool CEScanner::Update(float dt, unsigned flags)
{
    Scans.Reset();
    CachedTypeMask = 0;

    if (!IsFunctioning())
        goto Done;

    if (!s_AlwaysScan &&
        (flags & *reinterpret_cast<unsigned int const volatile*>(&CObject::NO_SCANNER)) != 0)
        goto Done;

    if (m_Owner->GetObjectDatabase() == nullptr)
        goto Done;

    {
        unsigned effectiveMask = SCAN_TYPES;
        if (OwnerIsStaticSolar(m_Owner))
            effectiveMask = STATIC_SOLAR_SCAN_TYPES;

        unsigned newTypes = effectiveMask & ~CachedTypeMask;

        double const interference = m_Owner->GetScannerInterference();
        float const range = (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);

        Vector const& ownerPos = m_Owner->GetPosition();

        Scans.AddInRange(ownerPos, range, m_Owner->GetObjectDatabase(), newTypes, this);

        CachedTypeMask |= newTypes;
    }

Done:
    return CEquip::Update(dt, flags);
}

// The range of the owner has been tested already. Interference at the object can make it shorter.
// Retail: 0x0629f7c0
bool CEScanner::AddObj(IObjRW* obj)
{
    if (obj->GetID() == m_Owner->GetID())
        return false;
    if (!obj->IsTargetable())
        return false;

    float const targetInterference = obj->GetScannerInterference();
    double const ownerInterference = m_Owner->GetScannerInterference();
    if (!(ownerInterference < targetInterference))
        return true;

    float const range = (float)(((double)SCANNER_ONE - targetInterference) *
                                          ScannerArch()->RadarRange);
    Vector const& objPos = obj->GetPosition();
    Vector const& ownerPos = m_Owner->GetPosition();
    double const dx = (double)objPos.x - ownerPos.x;
    double const dy = (double)objPos.y - ownerPos.y;
    double const dz = (double)objPos.z - ownerPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    return !((double)range * range < distSq);
}

// Retail: 0x0629f880
float CEScanner::GetRadarRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->RadarRange);
}

// Retail: 0x0629f8a0
float CEScanner::GetCargoScanRange() const
{
    double const interference = m_Owner->GetScannerInterference();
    return (float)((SCANNER_ONE - interference) * ScannerArch()->CargoScanRange);
}

// Retail: 0x0629f8c0
CEScanner::ScanResult CEScanner::ScanCargo(CEqObj* target)
{
    ScannedCargo.Clear();
    if (target == nullptr)
        return SCAN_NO_TARGET;

    // The stronger interference counts.
    float const targetInterference = target->GetScannerInterference();
    double interference = (double)(m_Owner->GetScannerInterference());
    if (targetInterference > interference)
        interference = targetInterference;

    Archetype::CScannerArchetype const* const scanner = ScannerArch();
    double const range = (SCANNER_ONE - interference) * scanner->CargoScanRange;
    Vector const& targetPos = target->GetPosition();
    Vector const& ownerPos = m_Owner->GetPosition();
    double const dx = (double)targetPos.x - ownerPos.x;
    double const dy = (double)targetPos.y - ownerPos.y;
    double const dz = (double)targetPos.z - ownerPos.z;
    double const distSq = (dy * dy + dz * dz) + dx * dx;
    if (range * range < distSq)
        return SCAN_TOO_FAR;

    float const threshold = scanner->PowerThreshold;
    if (!(threshold <= m_Owner->GetPower()))
        return SCAN_NOT_ENOUGH_POWER;
    m_Owner->SetPower((float)((double)(m_Owner->GetPower()) - threshold));

    EquipTraverser walk((int)ALL_EQUIP_TYPES);
    CEquip* equip = target->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        EquipDesc desc;
        if (equip->GetEquipDesc(desc))
            ScannedCargo.Add(desc);
        equip = target->GetEquipManager().Traverse(walk);
    }

    return SCAN_COMPLETE;
}

Archetype::CScannerArchetype const* CEScanner::ScannerArch() const
{
    return static_cast<Archetype::CScannerArchetype const*>(m_Arch);
}

// Retail: 0x0629fba0
CEScanner* __cdecl CEScanner::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner*>(equip);
}

// Retail: 0x0629fba0
CEScanner const* __cdecl CEScanner::Cast(CEquip const* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SCANNER)
        return nullptr;
    return static_cast<CEScanner const*>(equip);
}
