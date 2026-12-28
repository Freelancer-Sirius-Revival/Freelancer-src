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
    LodResult SubmitDraw(CSpaceCamera* camera, LodResult cached, Transform const* xform, void* extra) override;
    void ApplyDamageList(DamageList const& damage) override;
    void OnSurfaceCollisionHit(ClientCollisionRecord const* contact, void const* subObjID,
                               CClientGameobj const* other, void const* otherSubObjID) override;
    void OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                       CClientGameobj const* munition) override;
    void SetSubTarget(unsigned short subObj, WorldObjectID targetID, unsigned short targetSubObj) override;

    // Aims the gun subObj (SUBOBJ_ID_NONE: the object itself) at the target stored in
    // m_SubTargets.
    void ApplySubTarget(unsigned short subObj);
    void Explode(Vector const* pos) override;

    // Lights a fuse at subObjID. When the same fuse burns already, it gets one more ignition,
    // otherwise a copy of the archetype is added. lifetime -1 keeps the lifetime of the
    // archetype. False for an unknown fuse.
    virtual bool LightFuse(WorldObjectID sourceID, IDString const* fuseID, unsigned short subObjID,
                         float atT, float lifetime);
    // False when no such fuse burns.
    virtual bool UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT);
    // True while a fuse burns that kills the object at its end.
    virtual bool IsDeathFuseBurning() const;
    virtual bool HandleEquipMsg(SpaceCommand const* command);

    // Turns a part that came off into debris. Its effects move to the debris, and the explosion
    // (null for none) starts on it.
    void SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                         IDString const* explosion);

    int FireWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                GameClientID sourceClient) override;
    int TractorAll(unsigned short const* equipID, std::vector<IObjRW*> const& targets,
                GameClientID sourceClient) override;
    int TractorSingle(unsigned short const* equipID, IObjRW const* target, GameClientID sourceClient) override;
    int SetGunTarget(unsigned short const* equipID, IObjRW* target, unsigned short subTarget,
                GameClientID sourceClient) override;
    int ToggleItem(unsigned short const* equipID, bool activate, GameClientID sourceClient) override;
    int UseItem(unsigned short equipID, unsigned count, GameClientID sourceClient) override;

    // Null when the equipment is gone or has no effect.
    CClientEquip* FindEquipFX(unsigned short equipID);

    void ClearEquipFX();

    void CreateEquipFX(unsigned short equipID);

    // Makes the effects of all equipment again and lights the fuses that the damage calls for.
    void RebuildEquipFX();

private:
    CCliLauncherFX* FindLauncherFX(unsigned short equipID);

    // The steps of FireWeapons.
    void FireLocalWeapons(unsigned short const* equipIDs, unsigned count, Vector const* targetPos,
                          FiredLaunchers& outFired);
    void FireRemoteWeapons(unsigned short const* equipIDs, unsigned count, Vector const& targetPos,
                           FiredLaunchers& outFired);

public:
    std::list<CClientEquip*> EquipFX;
    std::list<CClientFuse> Fuses;
private:
    // The target of each gun as the server sent it last.
    std::map<unsigned short, EquipSubTarget> m_SubTargets;
    bool m_CloakOverrideActive;

public:
    // USER_NEXT_ITEM and USER_PREV_ITEM become USER_ACTIVATE_ITEM with the next or previous
    // launcher.
    void ShipPreprocessEquipUpdate(SpaceCommand* command);

    // Fires all weapons straight ahead, as far as the lead point of the target.
    void ShipLeadAimFire();

    // Handles the equipment commands, USER_SET_TARGET and USER_FIRE_FORWARD.
    bool ShipHandleEquipUpdate(SpaceCommand const* command);

protected:
    static WorldObjectID HostObjectID(CClientEquippedObj const* host);
    static WorldObjectID TargetObjectID(IObjRW const* target);
    static void InvokeServerSetTarget(SetTargetInfo const& info);
};

// Null for an object that cannot have equipment.
inline CClientEquippedObj* AsEquippedObj(CClientGameobj* go)
{
    return go->GetEqObject() != nullptr ? static_cast<CClientEquippedObj*>(go) : nullptr;
}
