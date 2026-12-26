// CLoot, a container with cargo in space.
//
// Retail: Common.dll, class CLoot.

#pragma once

#include "Common/EquipmentArchetype.h"
#include "Common/Simple.h"

struct COMMON_API CLoot : public CSimple
{
public:
    struct CreateParms : CSimple::CreateParms
    {
        WorldObjectID OwnerID = NO_OBJECT_ID;
        int NameID = 0;  // 0 for the name of the contents
        const Archetype::CEquipmentArchetype* ContentsArch = nullptr;
        unsigned Units = 0;
        float ContentsHitPts = 0.0f;
        bool CanAITractor = false;
        bool Temporary = false;
    };

    explicit CLoot(Class objectClass = CLASS_LOOT);
    virtual ~CLoot();

    CLoot& operator=(const CLoot&) = delete;

    virtual void Init(const CreateParms& parms);  // retail: init
    virtual int Update(float dt, unsigned flags);  // retail: update
    // Also changes the contents if they are the container itself.
    virtual void SetHitPts(float newHitPts);  // retail: set_hit_pts
    virtual unsigned GetName() const;  // retail: get_name

protected:
    // retail: init_physics
    virtual void InitPhysics(const Vector& velocity, const Vector& angularVelocity);

public:
    WorldObjectID GetOwner() const;  // retail: get_owner
    unsigned GetUnits() const;  // retail: get_units
    float GetVolume() const;  // retail: get_volume
    float GetContentsHitPts() const;  // retail: get_contents_hit_pts
    void SetUnits(unsigned count);  // retail: set_units
    void SetContentsHitPts(float pts);  // retail: set_contents_hit_pts
    bool IsLootTemporary() const;  // retail: is_loot_temporary
    bool CanAITractor() const;  // retail: can_ai_tractor
    Archetype::CEquipmentArchetype* ContentsArch() const;  // retail: contents_arch
    Archetype::CEquipmentArchetype* ContainerArch() const;  // retail: container_arch
    void RemoveUnits(unsigned count) { m_Units = m_Units - count; }

private:
    WorldObjectID m_OwnerID;
    int m_NameID;                   // 0 for the name of the contents
    const Archetype::CEquipmentArchetype* m_ContentsArch;
    unsigned m_Units;
    float m_ContentsHitPts;
    float m_OwnerSafeTime;          // seconds until others may take it
    bool m_CanAITractor;
    bool m_Temporary;
};
