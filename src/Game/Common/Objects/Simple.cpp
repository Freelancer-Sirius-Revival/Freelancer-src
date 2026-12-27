// CSimple, the base of all objects with an id, and CEquipmentObj.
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
    const float HIT_PTS_NEGATIVE_FALLBACK = 0.5f;
    // 0 is a valid radius.
    constexpr float RADIUS_NOT_CACHED = -1.0f;
} // namespace

// Retail: 0x062940a0
CEquipmentObj::CEquipmentObj(Class objectClass)
    : CObject(objectClass)
{
}

// Retail: 0x06292f30
CEquipmentObj::~CEquipmentObj()
{
}

// Retail: 0x062b5850
CSimple::CSimple(Class objectClass)
    : CObject(objectClass)
{
    m_SimpleFlags = SIMPLE_FLAG_TARGETABLE;
    m_CurrentZone = nullptr;
    m_ZoneImmersion = 0.0f;
    m_ObjectDB = nullptr;
    m_ID = NO_OBJECT_ID;
    m_OwnerPlayer = NO_CLIENT_ID;
    m_HitPts = 0.0f;
    m_CachedCenterOfMass = Vector{0.0f, 0.0f, 0.0f};
    m_CachedRadius = RADIUS_NOT_CACHED;
    m_TypeBits = 0;
}

// Retail: 0x062811b0
CSimple::CSimple(CSimple const& other)
    : CObject(other)
    , CWatchable()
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
    // The copy has no watchers.
}

// Retail: 0x062b5980
CSimple::~CSimple()
{
    PhySys::SetCollisionState(this, false);
}

// Retail: 0x062b5f80
void CSimple::Connect(IObjDB* objDB)
{
    m_ObjectDB = objDB;
}

// Retail: 0x062b5f90
void CSimple::Disconnect(IObjDB const* objDB)
{
    if (m_ObjectDB == objDB)
        m_ObjectDB = nullptr;
}

// A type that is already set stays.
// Retail: 0x062b5cd0
void CSimple::Open(Archetype::CRootArchetype* arch)
{
    CObject::Open(arch);
    if (m_TypeBits == 0)
        m_TypeBits = GetArchetype()->ObjectType;
}

// The centre is in world space.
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
    m_CachedCenterOfMass = TransformPoint(GetTransform(), m_CachedCenterOfMass);
}

// Retail: 0x062b5fb0
float CSimple::GetMaxHitPts() const
{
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
    m_HitPts = newHitPts;
}

// An object with 0 hit points in the archetype counts as undamaged (GA-252).
// Retail: 0x062b5fe0
double CSimple::GetRelativeHealth() const
{
    float const maxHitPts = GetMaxHitPts();
    if (maxHitPts == 0.0f)
        return 1.0;
    return (double)m_HitPts / maxHitPts;
}

// Retail: 0x062b5f60
void CSimple::UnmakePhysical()
{
    // DisableControllers must run, else the controllers are not registered for the new body and the
    // ship cannot move after a change of system.
    CObject::UnmakePhysical();
}

// Retail: 0x062b5e00
float CSimple::GetScannerInterference() const
{
    float result = 0.0f;
    if (m_CurrentZone != nullptr)
    {
        float modifier = m_CurrentZone->GetInterference();
        if (modifier > 0.0f)
            result = modifier * m_ZoneImmersion;
    }
    if (result >= 1.0f)
        return 1.0f;
    return result;
}

// Retail: 0x06281160
WorldObjectID const& CSimple::GetID() const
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
GameClientID CSimple::GetOwnerPlayer() const
{
    return m_OwnerPlayer;
}

// Retail: 0x062d8920
void CSimple::SetOwnerPlayer(GameClientID playerID)
{
    m_OwnerPlayer = playerID;
}

// Retail: 0x062b5f70
unsigned CSimple::GetName() const
{
    return (unsigned)GetArchetype()->IDsName;
}

// Retail: 0x06281190
bool CSimple::IsTargetable() const
{
    return (m_SimpleFlags & SIMPLE_FLAG_TARGETABLE) != 0;
}

// Retail: 0x062b5b60
void CSimple::Init(CreateParms const& parms)
{
    m_ID = parms.ID;
    Connect(parms.ObjDB);
    m_OwnerPlayer = parms.OwnerPlayer;

    if (parms.HitPts == HIT_PTS_USE_MAX)
    {
        m_HitPts = GetArchetype()->HitPts;
    }
    else if (parms.HitPts >= 0.0f)
    {
        float const archMax = GetArchetype()->HitPts;
        if (archMax >= parms.HitPts)
        {
            m_HitPts = parms.HitPts;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
                  "init_hit_pts (%f) greater than max (%f)",
                  __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(), (unsigned int)m_ID,
                  (double)parms.HitPts, (double)archMax);
            m_HitPts = archMax;
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ARCH(%s) ID(0x%X) CSimple::init(): "
              "Negative init_hit_pts (%f)",
              __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(), (unsigned int)m_ID,
              (double)parms.HitPts);
        m_HitPts = HIT_PTS_NEGATIVE_FALLBACK;
    }

    m_Transform.translation = parms.Pos;
    CopyMatrix9(m_Transform.rotation, parms.Orient);

    // The creator of the object has made the engine instance.
    DALib::g_Engine->UpdateInstance(m_EngineInstanceID, 0, 0.0f);

    InitPhysics(parms.Velocity, parms.AngularVelocity);
}

// Retail: 0x062b5d00
void CSimple::UpdateZones()
{
    if (m_ObjectDB == nullptr)
    {
        m_ZoneImmersion = 0.0f;
        m_CurrentZone = nullptr;
        return;
    }

    // The server takes the last position that the client of a player's ship has sent.
    Vector pos;
    if (IsMPServer() && m_OwnerPlayer != NO_CLIENT_ID)
    {
        CRemotePhysicsController const* const remote =
            dynamic_cast<CRemotePhysicsController*>(GolemController);
        if (remote != nullptr)
        {
            // Nothing received yet. The immersion stays as it is.
            if (remote->GetSampleCount() == 0)
            {
                m_CurrentZone = nullptr;
                return;
            }
            pos = remote->GetLatestUpdate();
        }
        else
        {
            pos = m_Transform.translation;
        }
    }
    else
    {
        pos = m_Transform.translation;
    }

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

// Retail: 0x062b5e60
float CSimple::GetPhysicalRadiusR(Vector& outCenter) const
{
    if (m_CachedRadius == RADIUS_NOT_CACHED)
        const_cast<CSimple*>(this)->CachePhysicalProps();
    outCenter = m_CachedCenterOfMass;
    return m_CachedRadius;
}

// Retail: 0x062b5ea0
void CSimple::BeamObject(Vector const& pos, Matrix const& orient, bool attach)
{
    CObject::BeamObject(pos, orient, attach);
    CachePhysicalProps();
}
