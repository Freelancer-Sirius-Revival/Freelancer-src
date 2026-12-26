// The game object of things with equipment: effects of the equipment, fuses, gun targets, weapons
// and tractor.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#pragma once

#include "GameObj.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"

#include <list>
#include <map>

class CClientFuse;
struct CCliLauncherFX;
struct FiredLaunchers;
struct SetTargetInfo;

// What a gun aims at. TargetID 0 is no target.
struct EquipSubTarget
{
    EquipSubTarget() : TargetID(NO_OBJECT_ID), TargetSubObj(SUBOBJ_ID_NONE) {}

    WorldObjectID TargetID;
    unsigned short TargetSubObj;
};

class CClientEquippedObj : public CClientSimpleGameobj, public INotify
{
public:
    explicit CClientEquippedObj(ClientGameobjKind kind);
    ~CClientEquippedObj() override;

    void Notify(Event code, void* param) override;

    bool IsDying() const override;
    // A scan by the player also goes to the server.
    int ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const override;

    void Create(Archetype::CRootArchetype* arch) override = 0;
    void PostCreateInit() override;
    void Update(float dt) override;
    LodResult PickLOD(CSpaceCamera* camera, LodResult cached) override;
    void PreSubmitDraw() override;
    LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, const Transform* xform, void* extra) override;
    void ApplyDamageList(const DamageList& damage) override;
    void OnSurfaceCollisionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                               const CClientGameobj* other, unsigned short otherSubObjID) override;
    void OnMunitionHit(const ClientCollisionRecord* contact, unsigned short subObjID,
                       const CClientGameobj* munition) override;
    void SetSubTarget(unsigned short subObj, WorldObjectID targetID, unsigned short targetSubObj) override;

    // Aims the gun subObj at the target stored in m_SubTargets.
    void ApplySubTarget(unsigned short subObj);
    void Explode(const Vector* pos) override;

    // Lights a fuse at subObjID. When the same fuse burns already, it gets one more ignition,
    // otherwise a copy of the archetype is added. lifetime -1 keeps the lifetime of the
    // archetype. False for an unknown fuse.
    virtual bool LightFuse(WorldObjectID sourceID, const IDString* fuseID, unsigned short subObjID,
                         float atT, float lifetime);
    // False when no such fuse burns.
    virtual bool UnLightFuse(const IDString* fuseID, unsigned short subObjID, float atT);
    // True while a fuse burns that kills the object at its end.
    virtual bool IsDeathFuseBurning() const;
    virtual bool HandleEquipMsg(const SpaceCommand* command);

    // Turns a part that came off into debris. Its effects move to the debris, and the explosion
    // (null for none) starts on it.
    void SpawnPartDebris(CObject* partObject, const IDString* debrisType,
                         const IDString* explosion);

    int FireWeapons(const unsigned short* equipIDs, unsigned count, const Vector* targetPos,
                GameClientID sourceClient) override;
    int TractorAll(const unsigned short* equipID, const std::vector<IObjRW*>& targets,
                GameClientID sourceClient) override;
    int TractorSingle(const unsigned short* equipID, const IObjRW* target, GameClientID sourceClient) override;
    int SetGunTarget(const unsigned short* equipID, IObjRW* target, unsigned short subTarget,
                GameClientID sourceClient) override;
    int ToggleItem(const unsigned short* equipID, bool activate, GameClientID sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, GameClientID sourceClient) override;

    // Null when the equipment is gone or has no effect.
    CClientEquip* FindEquipFX(unsigned short equipID);

    void ClearEquipFX();

    void CreateEquipFX(unsigned short equipID);

private:
    CCliLauncherFX* FindLauncherFX(unsigned short equipID);

    // The steps of FireWeapons.
    void FireLocalWeapons(const unsigned short* equipIDs, unsigned count, const Vector* targetPos,
                          FiredLaunchers& outFired);
    void FireRemoteWeapons(const unsigned short* equipIDs, unsigned count, const Vector& targetPos,
                           FiredLaunchers& outFired);

public:
    std::list<CClientEquip*> EquipFX;
    std::list<CClientFuse> Fuses;
private:
    // The target of each gun as the server sent it last.
    std::map<unsigned short, EquipSubTarget> m_SubTargets;
    bool m_CloakOverrideActive;
};

// Null for an object that cannot have equipment.
inline CClientEquippedObj* AsEquippedObj(CClientGameobj* go)
{
    return go->GetEqObject() != nullptr ? static_cast<CClientEquippedObj*>(go) : nullptr;
}
