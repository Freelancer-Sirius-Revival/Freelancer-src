// CSimple, the object with hit points, owner and archetype under every projectile, loot,
// asteroid and equipped object.
//
// Retail: Common.dll, class CSimple.

#pragma once

#include "Common/Object.h"
#include "Common/Universe.h"
#include "Common/Watchable.h"

// CreateParms::HitPts sentinel meaning the archetype's maximum hit points.
constexpr float HIT_PTS_USE_MAX = -1.0f;

struct COMMON_API CSimple : public CObject, protected CWatchable
{
    friend struct Watcher<CSimple>;

public:
    // The default member initializers set every field.
    struct CreateParms
    {
        unsigned ID = 0;                  // -> m_ID
        IObjDB* ObjDB = nullptr;          // Connect() -> m_ObjectDB
        unsigned OwnerPlayer = 0;         // -> m_OwnerPlayer
        float HitPts = HIT_PTS_USE_MAX;   // archetype max
        Vector Pos{0.0f, 0.0f, 0.0f};     // -> m_Transform.translation
        Matrix Orient{1.0f, 0.0f, 0.0f,
                       0.0f, 1.0f, 0.0f,
                       0.0f, 0.0f, 1.0f}; // -> m_Transform.rotation
        Vector Velocity{0.0f, 0.0f, 0.0f};        // InitPhysics
        Vector AngularVelocity{0.0f, 0.0f, 0.0f}; // InitPhysics
        // The client's CREATESHIP stores its own connection id here when the record is marked
        // by it; every other creator leaves the constructor's 0. No Init reads it.
        unsigned MarkedByPlayerID = 0;
    };

    explicit CSimple(Class objectClass = CLASS_SIMPLE);
    // CObject(other), then CSimple's own fields including m_AttachedDamageObjs; see
    // Simple.cpp.
    CSimple(CSimple const& other);
    virtual ~CSimple();

    CSimple& operator=(CSimple const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual void CachePhysicalProps();  // retail: cache_physical_props
    // The archetype's name id.
    virtual unsigned GetName() const;  // retail: get_name
    virtual bool IsTargetable() const;  // retail: is_targetable
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB* objDB);  // retail: disconnect
    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    // The archetype's HitPts. Not virtual; nothing overrides it.
    float GetMaxHitPts() const;  // retail: get_max_hit_pts
    // Current hit points.
    float GetHitPts() const;  // retail: get_hit_pts
    // Stores the hit points as given, without clamping.
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    // Pure: every subclass builds its own physics.
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) = 0;
    // m_HitPts / the archetype's HitPts. A double because the callers compare the quotient
    // unrounded.
    double GetRelativeHealth() const;  // retail: get_relative_health
    // Not virtual. Re-samples the current zone's interference modifier and scales the cached
    // m_ZoneImmersion (set by UpdateZones) with it, clamped to [0,1].
    float GetScannerInterference() const;  // retail: get_scanner_interference
    // CObject::BeamObject, then a refresh of the cached center of mass and radius
    // (CachePhysicalProps).
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach) override;
    virtual void UnmakePhysical();  // retail: unmake_physical
    unsigned int const& GetID() const;  // retail: get_id
    unsigned int GetType() const;  // retail: get_type
    IObjDB* GetObjectDatabase() const;  // retail: get_object_database
    unsigned int GetOwnerPlayer() const;
    void SetOwnerPlayer(unsigned int playerID);

protected:
    // Protected; called from the derived classes' Update().
    void UpdateZones(float dt, unsigned int flags);  // retail: update_zones

public:
    // m_SimpleFlags's bits.
    enum
    {
        SIMPLE_FLAG_TARGETABLE = 0x01,
    };

    CWatchable const& GetSelfWatchable() const { return *this; }
    // The CSimple whose CWatchable base is watchable; null stays null.
    static CSimple* FromSelfWatchable(CWatchable const* watchable)
    {
        return static_cast<CSimple*>(const_cast<CWatchable*>(watchable));
    }
    unsigned char GetSimpleFlags() const { return m_SimpleFlags; }
    Universe::IZone* GetCurrentZone() const { return m_CurrentZone; }
    float GetZoneImmersion() const { return m_ZoneImmersion; }

protected:
    unsigned char m_SimpleFlags;  // SIMPLE_FLAG_TARGETABLE
    // Set by UpdateZones, the smallest physical zone at the object's position
    // and that zone's GetImmersion there.
    Universe::IZone* m_CurrentZone;
    float m_ZoneImmersion;

    IObjDB* m_ObjectDB;
    unsigned m_ID;
    unsigned m_OwnerPlayer;
    float m_HitPts;

    // The hardpoint names of the damaged objects already attached to this object.
    // CEqObj::IsDamagedObjAttached looks a name up, CEqObj::AttachingDamagedObj inserts one.
    // The key is compared as the raw CacheString::Value pointer (interned strings), so the
    // ordering is pointer order, not string order (CacheStringLess below). The copy
    // constructor deep-copies it.
    struct CacheStringLess
    {
        bool operator()(CacheString const& left, CacheString const& right) const
        {
            // An unsigned pointer compare.
            return left.Value < right.Value;
        }
    };
    std::set<CacheString, CacheStringLess> m_AttachedDamageObjs; // +0xbc
    unsigned char m_PadBcSet[0x14 - sizeof(std::set<CacheString, CacheStringLess>)]; // keeps +0xd0

    // The lazily-cached center of mass and radius. CachePhysicalProps writes
    // both; GetPhysicalRadiusR reads them and recomputes while m_CachedRadius is the
    // constructor's -1.0f sentinel.
    Vector m_CachedCenterOfMass;
    float m_CachedRadius;                 // -1.0f = not yet cached
    unsigned m_TypeBits;          // the archetype's ObjectType, set by Open
};
