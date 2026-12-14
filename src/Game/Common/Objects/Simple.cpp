// CSimple, the base of the simple physical objects (owner player, physics creation), and
// CEquipmentObj.
//
// Retail: Common.dll, Common\CSimple.cpp.

#include "Common/Object.h"
#include "Common/Simple.h"
#include "ObjectInternal.h"
#include "X86Math/X86Math.h"

#include "Common/CmnMisc.h"
#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Common/RemotePhysics.h"
#include "Common/Universe.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

using CmnCobject::CopyMatrix9;

// Constants local to this file.
namespace
{
    const char CSIMPLE_SOURCE[] = "E:\\FL\\Scratch\\Source\\Common\\CSimple.cpp";
    const float HIT_PTS_USE_MAX = -1.0f;
    const float HIT_PTS_NEGATIVE_FALLBACK = 0.5f;
} // namespace

// Retail: 0x062940a0
CEquipmentObj::CEquipmentObj(Class objectClass)
    : CObject(objectClass)
{
}

// Retail: 0x06292d40
CEquipmentObj::CEquipmentObj(CEquipmentObj const& other)
    : CObject(other)
{
    // No fields of its own.
}

// Retail: 0x06292f30
CEquipmentObj::~CEquipmentObj()
{
}

// Retail: 0x062b5850
CSimple::CSimple(Class objectClass)
    : CObject(objectClass)
{
    // m_AttachedDamageObjs and m_SelfWatchable default-construct.
    m_SimpleFlags = SIMPLE_FLAG_TARGETABLE;
    m_CurrentZone = nullptr;
    m_ZoneImmersion = 0.0f;
    m_ObjectDB = nullptr;
    m_ID = 0;
    m_OwnerPlayer = 0;
    m_HitPts = 0.0f;
    m_CachedCenterOfMass = Vector{0.0f, 0.0f, 0.0f};
    // -1.0f is the "not yet cached" sentinel; 0 is a valid radius.
    m_CachedRadius = -1.0f;
    m_TypeBits = 0;
}

// In the original's copy order; the CObject half is CObject's copy constructor.
// Retail: 0x062811b0
CSimple::CSimple(CSimple const& other)
    : CObject(other)
    // Only bit 0 (targetable) is copied, as in the original.
    , m_SimpleFlags((unsigned char)(other.m_SimpleFlags & SIMPLE_FLAG_TARGETABLE))
    , m_CurrentZone(other.m_CurrentZone)
    , m_ZoneImmersion(other.m_ZoneImmersion)
    , m_ObjectDB(other.m_ObjectDB)
    , m_ID(other.m_ID)
    , m_OwnerPlayer(other.m_OwnerPlayer)
    , m_HitPts(other.m_HitPts)
    , m_AttachedDamageObjs(other.m_AttachedDamageObjs)
    , m_CachedCenterOfMass(other.m_CachedCenterOfMass)
    , m_CachedRadius(other.m_CachedRadius)
    , m_TypeBits(other.m_TypeBits)
{
    // As in the original, m_SelfWatchable copies only the raw Head, sharing the source's
    // watcher chain.
    m_SelfWatchable.Head = other.m_SelfWatchable.Head;
}

// Retail: 0x062b5980
CSimple::~CSimple()
{
    // m_AttachedDamageObjs and m_SelfWatchable are torn down by their member destructors.
    PhySys::SetCollisionState(this, false);
}

// Retail: 0x062b5f80
void CSimple::Connect(IObjDB* objDB)
{
    m_ObjectDB = objDB;
}

// Retail: 0x062b5f90
void CSimple::Disconnect(IObjDB* objDB)
{
    if (m_ObjectDB == objDB)
        m_ObjectDB = nullptr;
}

// Use the archetype type only if the object has none yet. The caller creates the instance.
// Retail: 0x062b5cd0
void CSimple::Open(Archetype::CRootArchetype* arch)
{
    CObject::Open(arch);
    if (m_TypeBits == 0)
        m_TypeBits = GetArchetype()->ObjectType;
}

// Cache a world-space centre and radius from physics or the engine extent.
// Retail: 0x062b5ed0
void CSimple::CachePhysicalProps()
{
    if (BodyPtr != nullptr)
    {
        m_CachedRadius = PhySys::GetRadiusR(this, false, m_CachedCenterOfMass);
        return;
    }

    DALib::g_Engine->GetInstanceExtent(m_EngineInstanceID, INSTANCE_EXTENT_SUBTREE, &m_CachedRadius,
                                     &m_CachedCenterOfMass);
    Vector world;
    Acquire3DMathEngine()->TransformXform(world, GetTransform(), m_CachedCenterOfMass);
    m_CachedCenterOfMass = world;
}

// Retail: 0x062b5fb0
float CSimple::GetMaxHitPts() const
{
    // No null test.
    return GetArchetype()->HitPts;
}

// Retail: 0x062b5fc0
float CSimple::GetHitPts() const
{
    return m_HitPts;
}

// Retail: 0x062b5fd0
void CSimple::SetHitPts(float newHitPts)
{
    // No clamping.
    m_HitPts = newHitPts;
}

// Retail: 0x062b5fe0
double CSimple::GetRelativeHealth() const
{
    // Unrounded, as on the original's x87 stack; no null or zero test on the archetype.
    return (double)m_HitPts / GetArchetype()->HitPts;
}

// Disable controllers through the base implementation so a system switch can reattach them.
// Retail: 0x062b5f60
void CSimple::UnmakePhysical()
{
    // The virtual DisableControllers must run, or the controllers stay "enabled" on the dead
    // core and are never registered on the new one (ship frozen after a system switch).
    CObject::UnmakePhysical();
}

// Scale zone interference by the last sampled immersion and cap it at one.
// Retail: 0x062b5e00
float CSimple::GetScannerInterference() const
{
    // The zone's own interference scales the immersion cached by UpdateZones; the result is
    // clamped to 1.0 (NaN gives 1.0).
    float result = 0.0f;
    if (m_CurrentZone != nullptr)
    {
        float modifier = m_CurrentZone->GetInterference();
        if (modifier > 0.0f)
            result = modifier * m_ZoneImmersion;
    }
    if (!(result < 1.0f))
        return 1.0f;
    return result;
}

// Retail: 0x06281160
unsigned int const& CSimple::GetID() const
{
    return m_ID;
}

// Retail: 0x06281170
unsigned int CSimple::GetType() const
{
    return m_TypeBits;
}

// Retail: 0x062811a0
IObjDB* CSimple::GetObjectDatabase() const
{
    return m_ObjectDB;
}

// Retail: 0x06281180
unsigned int CSimple::GetOwnerPlayer() const
{
    return m_OwnerPlayer;
}

// Retail: 0x062d8920
void CSimple::SetOwnerPlayer(unsigned int playerID)
{
    m_OwnerPlayer = playerID;
}

// Retail: 0x062b5f70
unsigned CSimple::GetName() const
{
    // No null test.
    return (unsigned)GetArchetype()->IDsName;
}

// Retail: 0x06281190
bool CSimple::IsTargetable() const
{
    return (m_SimpleFlags & SIMPLE_FLAG_TARGETABLE) != 0;
}

// Apply initial health and update the existing engine instance before creating physics.
// Retail: 0x062b5b60
void CSimple::Init(CreateParms const& parms)
{
    // No null tests on Archetype or DALib::g_Engine.
    m_ID = parms.ID;
    Connect(parms.ObjDB);
    m_OwnerPlayer = parms.OwnerPlayer;

    // -1.0f (exact bit compare) means "archetype max".
    if (parms.HitPts == HIT_PTS_USE_MAX)
    {
        m_HitPts = GetArchetype()->HitPts;
    }
    // NaN goes on to the max check, and is kept.
    else if (!(parms.HitPts < 0.0f))
    {
        float const archMax = GetArchetype()->HitPts;
        if (!(archMax < parms.HitPts))
        {
            m_HitPts = parms.HitPts;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
                  "init_hit_pts (%f) greater than max (%f)",
                  CSIMPLE_SOURCE, 0x45, GetArchetype()->Nickname.GetString(), m_ID,
                  (double)parms.HitPts, (double)archMax);
            m_HitPts = archMax;
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
              "Negative init_hit_pts (%f)",
              CSIMPLE_SOURCE, 0x3b, GetArchetype()->Nickname.GetString(), m_ID,
              (double)parms.HitPts);
        m_HitPts = HIT_PTS_NEGATIVE_FALLBACK;
    }

    m_WorldPosition = parms.Pos;
    CopyMatrix9(m_Orientation, parms.Orient);

    // The engine instance was made by whoever created this object (see CSimple::Open).
    DALib::g_Engine->UpdateInstance(m_EngineInstanceID, 0, nullptr);

    InitPhysics(parms.Velocity, parms.AngularVelocity);
}

// Find the smallest physical zone at the local or last reported position.
// Retail: 0x062b5d00
void CSimple::UpdateZones(float dt, unsigned int flags)
{
    // Neither argument is read.
    (void)dt;
    (void)flags;

    if (m_ObjectDB == nullptr)
    {
        m_ZoneImmersion = 0.0f;
        m_CurrentZone = nullptr;
        return;
    }

    // A multiplayer server samples a player-owned object at the latest position its client
    // reported (the CRemotePhysicsController in GolemController); otherwise, a failed cast
    // included, the local position.
    Vector pos;
    if (IsMPServer() && m_OwnerPlayer != 0)
    {
        CRemotePhysicsController* const remote =
            dynamic_cast<CRemotePhysicsController*>(GolemController);
        if (remote != nullptr)
        {
            // No client sample yet: clear the zone but retain the cached immersion.
            if (remote->GetSampleCount() == 0)
            {
                m_CurrentZone = nullptr;
                return;
            }
            pos = remote->GetLatestUpdate();
        }
        else
        {
            pos = m_WorldPosition;
        }
    }
    else
    {
        pos = m_WorldPosition;
    }

    // The system is used without a null check.
    Universe::ISystem const* const zoneDB = m_ObjectDB->GetZoneDB();
    Universe::IZone const* const zone = zoneDB->GetSmallestPhysicalZoneAt(&pos);
    m_CurrentZone = const_cast<Universe::IZone*>(zone);
    if (zone == nullptr)
    {
        m_ZoneImmersion = 0.0f;
        return;
    }
    m_ZoneImmersion = zone->GetImmersion(pos);
}

// Populate the cached bounds on first use. Zero is a valid radius.
// Retail: 0x062b5e60
float CSimple::GetPhysicalRadiusR(Vector& outCenter) const
{
    if (m_CachedRadius == -1.0f)
        const_cast<CSimple*>(this)->CachePhysicalProps();
    outCenter = m_CachedCenterOfMass;
    return m_CachedRadius;
}

// Refresh cached bounds after moving the hierarchy.
// Retail: 0x062b5ea0
void CSimple::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    CObject::BeamObject(pos, orient, attach);
    CachePhysicalProps();
}
