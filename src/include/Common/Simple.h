// CSimple, an object with an id, hit points and an owner: the base of projectiles, loot, asteroids,
// ships and solars.
//
// Retail: Common.dll, class CSimple.

#pragma once

#include "Common/Object.h"
#include "Common/Universe.h"
#include "Common/Watchable.h"

// A CreateParms::HitPts that means the maximum of the archetype.
constexpr float HIT_PTS_USE_MAX = -1.0f;

struct COMMON_API CSimple : public CObject, protected CWatchable
{
    friend struct Watcher<CSimple>;

public:
    struct CreateParms
    {
        WorldObjectID ID = NO_OBJECT_ID;
        IObjDB* ObjDB = nullptr;
        GameClientID OwnerPlayer = NO_CLIENT_ID;
        float HitPts = HIT_PTS_USE_MAX;
        Vector Pos{0.0f, 0.0f, 0.0f};
        Matrix Orient{1.0f, 0.0f, 0.0f,
                       0.0f, 1.0f, 0.0f,
                       0.0f, 0.0f, 1.0f};
        Vector Velocity{0.0f, 0.0f, 0.0f};
        Vector AngularVelocity{0.0f, 0.0f, 0.0f};
    };

    explicit CSimple(Class objectClass = CLASS_SIMPLE);
    CSimple(CSimple const& other);
    virtual ~CSimple();

    CSimple& operator=(CSimple const&) = delete;

    virtual void Init(CreateParms const& parms);  // retail: init
    virtual void CachePhysicalProps();  // retail: cache_physical_props
    virtual unsigned GetName() const;  // retail: get_name
    virtual bool IsTargetable() const;  // retail: is_targetable
    virtual void Connect(IObjDB* objDB);  // retail: connect
    virtual void Disconnect(IObjDB const* objDB);  // retail: disconnect
    virtual void Open(Archetype::CRootArchetype* arch);  // retail: open
    virtual float GetPhysicalRadiusR(Vector& outCenter) const;  // retail: get_physical_radius_r
    float GetMaxHitPts() const;  // retail: get_max_hit_pts
    float GetHitPts() const;  // retail: get_hit_pts
    // Without limits.
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    virtual void InitPhysics(Vector const& velocity, Vector const& angularVelocity) = 0;
    // 0 to 1.
    double GetRelativeHealth() const;  // retail: get_relative_health
    // 0 to 1: the interference of the zone times the immersion.
    float GetScannerInterference() const;  // retail: get_scanner_interference
    // Also refreshes the centre of mass and the radius.
    // retail: beam_object
    virtual void BeamObject(Vector const& pos, Matrix const& orient, bool attach) override;
    virtual void UnmakePhysical();  // retail: unmake_physical
    WorldObjectID const& GetID() const;  // retail: get_id
    unsigned int GetType() const;  // retail: get_type
    IObjDB* GetObjectDatabase() const;  // retail: get_object_database
    GameClientID GetOwnerPlayer() const;
    void SetOwnerPlayer(GameClientID playerID);

protected:
    // Once for every Update.
    void UpdateZones();  // retail: update_zones

public:
    enum
    {
        SIMPLE_FLAG_TARGETABLE = 0x01,
    };

    CWatchable const& GetSelfWatchable() const { return *this; }
    // Null for null.
    static CSimple* FromSelfWatchable(CWatchable const* watchable)
    {
        return static_cast<CSimple*>(const_cast<CWatchable*>(watchable));
    }
    unsigned char GetSimpleFlags() const { return m_SimpleFlags; }
    Universe::IZone* GetCurrentZone() const { return m_CurrentZone; }
    float GetZoneImmersion() const { return m_ZoneImmersion; }

protected:
    unsigned char m_SimpleFlags;  // a SIMPLE_FLAG
    // The smallest physical zone at the position of the object, and the immersion in it.
    Universe::IZone* m_CurrentZone;
    float m_ZoneImmersion;

    IObjDB* m_ObjectDB;
    WorldObjectID m_ID;
    GameClientID m_OwnerPlayer;
    float m_HitPts;

    // The hardpoints that already have a damage object. Compared by the pointers of the names.
    struct CacheStringLess
    {
        bool operator()(CacheString const& left, CacheString const& right) const
        {
            return left.Value < right.Value;
        }
    };
    std::set<CacheString, CacheStringLess> m_AttachedDamageObjs;
    unsigned char m_PadBcSet[0x14 - sizeof(std::set<CacheString, CacheStringLess>)];

    // CachePhysicalProps fills these.
    Vector m_CachedCenterOfMass;
    float m_CachedRadius;                 // -1 while it is not known
    unsigned m_TypeBits;          // bits of ObjectType
};
