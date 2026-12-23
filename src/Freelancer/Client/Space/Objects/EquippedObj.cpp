// The game object of things with equipment: effects of the equipment, fuses, damage, explosion,
// weapons and tractor.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#include "EquippedObj.h"

// This include must come before any use of std::vector<unsigned short>. Common.dll exports that
// vector, and a second copy here gives LNK2005.
#include "Common/Fuse.h"

#include "Common/EShield.h"
#include "Common/Loot.h"
#include "Server/IServer.h"
#include "Space/Effects/CliLauncher.h"
#include "Interface/EventHandler.h"
#include "Debris.h"
#include "Space/Effects/CliEngineEquipFX.h"
#include "Space/Effects/CliLightEquipFX.h"
#include "Space/Effects/CliShieldEquipFX.h"
#include "Space/Effects/CliThrusterEquipFX.h"
#include "Space/Effects/CliTractorEquipFX.h"
#include "Space/Effects/CliTradeLaneEquipFX.h"
#include "Space/Effects/Action_Explode.h"
#include "Space/Effects/ClientFuse.h"
#include "ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "EngBase/EngBase.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The fire command also drops countermeasures.
    bool s_FireCountermeasuresWithWeapons = false;

    const DecompExtended::Key EQUIPPED_OBJ_KEYS[] = {
        DecompExtended::Bool("Countermeasure", "fire_with_weapons", &s_FireCountermeasuresWithWeapons,
                           false, DecompExtended::SIDE_CLIENT,
                           "The fire weapons command also drops countermeasures from every "
                           "active countermeasure dropper; false leaves them to the "
                           "countermeasure command."),
    };

    DecompExtended::Registration s_EquippedObjKeysRegistration(EQUIPPED_OBJ_KEYS);

    // A launcher with several barrels counts once for the sound.
    int OneShotSoundShare(CELauncher* launch)
    {
        return launch->GetProjectilesPerFire() != 0 ? 1 : 0;
    }

    // Fires at the target, or along the barrels when there is no target or the projectile has
    // force_gun_ori. A shot at the target goes into info for the server.
    bool FireLauncher(CCliLauncherFX* launcher, Vector const* targetPos, FireWeaponInfo& info)
    {
        CELauncher* const launch = launcher->LaunchEquip();
        if (targetPos == nullptr || launch->ProjectileArch()->ForceGunOri)
            return launcher->FireBarrelAim();
        if (!launcher->TryFire(targetPos))
            return false;
        info.Hardpoints.insert(info.Hardpoints.end(), 1u, launch->GetID());
        return true;
    }

    // Launchers with the same sound play it once, in the middle of their first barrels.
    void PlaySharedFireSounds(CCliLauncherFX** fired, unsigned firedCount)
    {
        for (unsigned i = 0; i < firedCount; ++i)
        {
            CCliLauncherFX* const launcher = fired[i];
            if (launcher == nullptr)
                continue;
            CELauncher* const launch = launcher->LaunchEquip();
            int shotCount = OneShotSoundShare(launch);
            Vector pos = launch->GetBarrelPosWS(0);
            IDString const soundID = launcher->OneShotSoundID();
            for (unsigned j = i + 1; j < firedCount; ++j)
            {
                CCliLauncherFX* const other = fired[j];
                if (other == nullptr || other->OneShotSoundID().ID != soundID.ID)
                    continue;
                CELauncher* const otherLaunch = other->LaunchEquip();
                shotCount = shotCount + OneShotSoundShare(otherLaunch);
                pos += otherLaunch->GetBarrelPosWS(0);
                fired[j] = nullptr;
            }
            pos /= (float)shotCount;
            launcher->PlayFireSound(&pos, shotCount);
        }
    }
} // namespace

// Retail: 0x00532bc0
CClientEquippedObj::CClientEquippedObj(ClientGameobjKind kind)
    : CClientSimpleGameobj(kind)
{
    m_CloakOverrideActive = false;
}

// The effects go before the fuses are unloaded.
// Retail: 0x00532d40
CClientEquippedObj::~CClientEquippedObj()
{
    ClearEquipFX();

    // Without an object there are no fuses to unload, for example when the server created an
    // object with an archetype that the client does not have.
    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
    {
        m_SubTargets.clear();
        return;
    }
    Archetype::CEqObjArchetype const* const eqArch = static_cast<Archetype::CEqObjArchetype const*>(eqObj->GetArchetype());
    for (Archetype::GroupFuse const& fuse : eqArch->Fuses)
    {
        CClientFuse* const proto = ClientFuseDB::Find(fuse.Fuse.ID);
        if (proto != nullptr)
            proto->UnLoad();
    }
    ArchGrpTraverser groupCursor;
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupCursor);
    while (group != nullptr)
    {
        for (Archetype::GroupFuse const& fuse : group->FuseIgnitions())
        {
            CClientFuse* const proto = ClientFuseDB::Find(fuse.Fuse.ID);
            if (proto != nullptr)
                proto->UnLoad();
        }
        group = eqObj->GetArchGroups().Traverse(groupCursor);
    }

    m_SubTargets.clear();
}

// The effects of a part that comes off move to its debris. A part that is detached in place loses
// them.
// Retail: 0x00534730
void CClientEquippedObj::Notify(Event code, void* param)
{
    switch ((int)code)
    {
    case INotify::EQUIP_SEPARATED:
    {
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(param);
        CObject* const partObject = attached->RetrieveDebrisObject();
        if (IsExploding())
        {
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->DebrisType, nullptr);
        }
        else
        {
            IDString const* const explosion = &attached->AttachedEquipArch()->SeparationExplosion;
            SpawnPartDebris(partObject, &attached->AttachedEquipArch()->DebrisType, explosion);
        }
        break;
    }
    case INotify::EQUIP_DETACHED_IN_PLACE:
        m_EffectList.DetachPart(
                                static_cast<CAttachedEquip*>(param)->GetRootIndex(), nullptr);
        break;
    case INotify::ARCH_GROUP_SEPARATED:
    {
        ArchGroup* const group = static_cast<ArchGroup*>(param);
        CObject* const partObject = group->RetreiveDestroyedObj();
        if (IsExploding())
        {
            SpawnPartDebris(partObject, &group->DebrisTypeName(), nullptr);
        }
        else
        {
            IDString const* const explosion = &group->ExplosionTypeName();
            SpawnPartDebris(partObject, &group->DebrisTypeName(), explosion);
        }
        break;
    }
    case INotify::ARCH_GROUP_DETACHED_IN_PLACE:
        m_EffectList.DetachPart(static_cast<ArchGroup*>(param)->GetRootIndex(),
                                nullptr);
        break;
    default:
        break;
    }
}

// Without an archetype of its own the debris uses the default one. The explosion starts on the
// debris, at the place of this object.
// Retail: 0x00533d10
void CClientEquippedObj::SpawnPartDebris(CObject* partObject, IDString const* debrisType,
                                         IDString const* explosion)
{
    DebrisArch* debrisArch = FindDebrisArch(debrisType);
    if (debrisArch == nullptr)
    {
        char const* const archName = partObject->GetArchetype()->Nickname.GetLogString();
        char const* const typeName = debrisType->GetLogString();
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: ID(0x%X) Exploding: Couldn't find debris_type[%s] with "
              "archetype[%s], using default.",
              __FILE__, __LINE__, GetID(), typeName, archName);
        debrisArch = GetDefaultDebrisArch();
    }

    CClientDebrisGameobj* const debris = CreateDebrisGameobjForObject(partObject, debrisArch);
    m_EffectList.DetachPart(partObject->GetIndex(), debris);

    if (explosion == nullptr || explosion->IsEmpty())
        return;
    Archetype::Explosion* const expl = Archetype::GetExplosion(*explosion);
    if (expl != nullptr)
    {
        debris->AddAction(CAction_Explode::Create(expl, debris, &GetPosition()));
        return;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Couldn't find separation_explosion[%s], skipping.",
          __FILE__, __LINE__, explosion->GetLogString());
}


// Retail: 0x00533080
void CClientGameobj::ClearEquipFX()
{
    std::list<CClientEquip*>& wrappers = static_cast<CClientEquippedObj*>(this)->EquipFX;
    for (CClientEquip*& wrapper : wrappers)
    {
        delete wrapper;
        wrapper = nullptr;
    }
    wrappers.clear();
}

// Retail: 0x00533160
void CClientGameobj::CreateEquipFX(unsigned short equipID)
{
    CEqObj* eq = GetEqObject();
    if (eq == nullptr)
        return;
    CEquip* equip = eq->GetEquipManager().FindByID(equipID);
    if (equip == nullptr)
        return;
    unsigned const type = equip->GetType();
    CClientEquip* wrapper = nullptr;

    if (type == (unsigned)EQUIP_TYPE_LIGHT)
        wrapper = new CCliLightEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_GUN)
        wrapper = new CCliGunFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ATTACHED_FX)
        wrapper = new CCliAttachedFXEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ENGINE)
        wrapper = new CCliEngineEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD_GEN)
        wrapper = new CCliShieldGenEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_THRUSTER)
        wrapper = new CCliThrusterEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRACTOR)
        wrapper = new CCliTractorEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_MINE_DROPPER)
        wrapper = new CCliMineDropperFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CM_DROPPER)
        wrapper = new CCliCmDropperFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD)
        wrapper = new CCliShieldEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CLOAK)
        wrapper = new CCliCloakEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_REPAIR_DROID)
        wrapper = new CCliRepairDroidEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_INTERNAL_FX)
        wrapper = new CCliInternalFXEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRADE_LANE)
        wrapper = new CCliTradeLaneEquipFX(equip, this);
    else
    {
        return;
    }
    static_cast<CClientEquippedObj*>(this)->EquipFX.push_back(wrapper);
}

// Helpers local to this file.
namespace
{
    void EquippedObjResolveExplosion(CClientGameobj* host)
    {
        if (host == nullptr)
            return;
        CObject* obj = host->GetObject();
        if (obj == nullptr)
            return;
        Archetype::CRootArchetype* arch = obj->GetArchetype();
        if (arch == nullptr || arch->ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* expl = Archetype::GetExplosion(arch->ExplosionArch);
        host->SetExplosionArch(expl);
        ExplosionArchAddRef(expl);
    }

    void EquippedObjScanFuseIgnitions(CClientGameobj* host)
    {
        // Lights the fuses whose hit point limit is reached, and loads the archetypes of all fuses.
        CObject* const obj = host->GetEqObject();
        Archetype::CEqObjArchetype const* const eqArch =
            static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
        for (Archetype::GroupFuse const& node : eqArch->Fuses)
        {
            if (static_cast<CSimple*>(obj)->GetHitPts() <= node.HitPointThreshold)
            {
                static_cast<CClientEquippedObj*>(host)->LightFuse(0, &node.Fuse, SUBOBJ_ID_ROOT,
                                                               node.StartOffset, FUSE_KEEP_LIFETIME);
            }
            CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
            if (proto != nullptr)
                proto->Load();
        }

        CEqObj* eq = static_cast<CEqObj*>(obj);
        ArchGrpTraverser trav;
        ArchGroup* group = eq->GetArchGroups().Traverse(trav);
        while (group != nullptr)
        {
            for (Archetype::GroupFuse const& node : group->FuseIgnitions())
            {
                if (group->GetHitPoints() <= node.HitPointThreshold)
                {
                    static_cast<CClientEquippedObj*>(host)->LightFuse(
                        0, &node.Fuse, group->GetID(), node.StartOffset, FUSE_KEEP_LIFETIME);
                }
                CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
                if (proto != nullptr)
                    proto->Load();
            }
            group = eq->GetArchGroups().Traverse(trav);
        }
    }
} // namespace

// Retail: 0x00533e10
void CClientGameobj::RebuildEquipFX()
{
    ClearEquipFX();
    CEqObj* eq = GetEqObject();
    EquipTraverser walk;
    CEquip* equip = eq->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        CreateEquipFX(equip->GetID());
        equip = eq->GetEquipManager().Traverse(walk);
    }
    EquippedObjScanFuseIgnitions(this);
    EquippedObjResolveExplosion(this);
}

// Retail: 0x00533100
CClientEquip* CClientGameobj::FindEquipFX(unsigned short equipID)
{
    // Only ships and solars have equipment.
    CEqObj* const eq = GetEqObject();
    if (eq == nullptr)
        return nullptr;
    CEquip const* const equip = eq->GetEquipManager().FindByID(equipID);
    for (CClientEquip* const wrapper : static_cast<CClientEquippedObj*>(this)->EquipFX)
    {
        if (wrapper->GetEquip() == equip)
            return wrapper;
    }
    return nullptr;
}

// Retail: 0x00533e10
void CClientEquippedObj::PostCreateInit()
{
    RebuildEquipFX();
}

// A fuse that burns already is lit again. Only a new copy gets random actions and overrideLifetime.
// Retail: 0x00534240
bool CClientEquippedObj::LightFuse(unsigned sourceID, IDString const* fuseNickname,
                                   unsigned short subObjID, float atT, float overrideLifetime)
{
    IDString const& fuseID = *fuseNickname;

    for (CClientFuse& fuse : Fuses)
    {
        if (fuse.Name().ID == fuseID.ID)
        {
            fuse.IgniteAt(sourceID, subObjID, atT);
            return true;
        }
    }

    CClientFuse* proto = ClientFuseDB::Find(fuseID.ID);
    if (proto == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
              __FILE__, __LINE__,
              fuseID.GetLogString());
        return false;
    }

    CClientFuse& live = Fuses.emplace_back(*proto);
    live.BindHost(this);
    live.RandomizeActions();
    if (overrideLifetime != FUSE_KEEP_LIFETIME)
        live.OverrideLifetime(overrideLifetime);
    live.IgniteAt(sourceID, subObjID, atT);
    return true;
}

// Removes the effects that have ended, then burns the fuses.
// Retail: 0x00534010
void CClientEquippedObj::Update(float dt)
{
    CClientGameobj::Update(dt);

    std::list<CClientEquip*>::iterator it = EquipFX.begin();
    while (it != EquipFX.end())
    {
        if ((*it)->Update(dt))
        {
            ++it;
            continue;
        }
        delete *it;
        it = EquipFX.erase(it);
    }

    // A fuse that burns can light another one, which then burns in the same pass.
    for (CClientFuse& fuse : Fuses)
        fuse.Burn(dt);
}

// A fully cloaked object is not drawn.
// Retail: 0x00533710
unsigned* CClientEquippedObj::PickLOD(unsigned* outLOD, CSpaceCamera* camera, unsigned const* cachedLOD)
{
    CEqObj const* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    if (eqObj->GetCloakPercentage() >= 1.0f)
    {
        *outLOD = MakeLodWord(SPHERE_OUTSIDE, LOD_GROUP_NONE);
        return outLOD;
    }
    return CClientGameobj::PickLOD(outLOD, camera, cachedLOD);
}

// Helpers local to this file.
namespace
{
    CEqObj* EquippedObjEqObj(CClientEquippedObj* self)
    {
        CObject* const obj = self->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
            return nullptr;
        return static_cast<CEqObj*>(obj);
    }
} // namespace

// A cloaked object gets an opacity. It is removed when the cloak drops.
// Retail: 0x00533780
unsigned* CClientEquippedObj::SubmitDraw(unsigned* outLOD, CSpaceCamera* camera, unsigned cachedLOD,
                                      Transform const* xform, void* extra)
{
    CEqObj* const eqObj = EquippedObjEqObj(this);
    float const fade = eqObj->GetCloakPercentage();
    if (fade > 0.0f)
    {
        // The value is stored as the bits of the float.
        float const opacity = 1.0f - fade;
        m_CloakOverrideActive = true;
        long const inst = GetIndex();
        SetAppearanceInstanceValue((intptr_t)inst, AsOpaqueDword(opacity));

        CEqObj* const again = EquippedObjEqObj(this);
        if (again != nullptr)
        {
            Archetype::CEqObjArchetype* const arch = again->Eqobjarch();
            if (arch != nullptr && !arch->Nomad)
                GetAppearanceOverrideMaterial(3, &extra);
        }
    }
    else if (m_CloakOverrideActive)
    {
        m_CloakOverrideActive = false;
        long const inst = GetIndex();
        if (inst != INVALID_INSTANCE_INDEX)
            RemoveAppearanceInstanceValue((int)inst);
    }

    CClientGameobj::SubmitDraw(outLOD, camera, cachedLOD, xform, extra);
    return outLOD;
}

// Retail: 0x0051b480
void CClientEquippedObj::PreSubmitDraw()
{
}

// In single player only the destroyed parts are removed here.
// Retail: 0x005339e0
void CClientEquippedObj::ApplyDamageList(DamageList const& damage)
{
    if (!SinglePlayer())
    {
        for (DamageEntry const& entry : damage.Entries)
        {
            if (entry.SubObjID == SUBOBJ_ID_ROOT)
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetHitPts(entry.HitPts);
            }
            else if (entry.SubObjID == SUBOBJ_ID_POWER)
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->SetPower(entry.HitPts);
            }
            else if (SubObjectID::IsEquipID(entry.SubObjID))
            {
                CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
                CEquip* const equip = eqObj->GetEquipManager().FindByID(entry.SubObjID);
                if (equip == nullptr)
                    continue;
                if (damage.Cause == DamageCause::SHIELD_BATTERY)
                {
                    CEShield* const shield = CEShield::Cast(equip);
                    if (shield == nullptr)
                        continue;
                    shield->ShieldBatteryBoost(entry.HitPts);
                }
                else if (equip->GetType() == EQUIP_TYPE_CARGO &&
                         static_cast<CECargo*>(equip)->GetCount() > 1 && entry.HitPts == 0.0f)
                {
                    // A cargo stack with 0 hit points loses one unit.
                    static_cast<CECargo*>(equip)->RemoveFromStack(1);
                }
                else
                {
                    equip->SetHitPoints(entry.HitPts);
                }
            }
            else
            {
                ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)
                    ->SetSubObjHitPts(entry.SubObjID, entry.HitPts);
            }
        }
    }

    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->DestroySubObjs(damage, true);
    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetEquipManager().CleanUp();
}

// A hit on a shield is handled by the effect of the shield.
// Retail: 0x005340b0
void CClientEquippedObj::OnSurfaceCollisionHit(ClientCollisionRecord const* contact,
                                               void const* subObjID, CClientGameobj* other,
                                               void const* otherSubObjID)
{
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(subObjID);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        CClientEquip* const wrapper = FindEquipFX(subObj);
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
        {
            static_cast<CCliShieldEquipFX*>(wrapper)->OnCollisionHit(contact, other, otherSubObjID);
            return;
        }
    }
    CClientGameobj::OnSurfaceCollisionHit(contact, subObjID, other, otherSubObjID);
}

// A hit on a shield is handled by the effect of the shield.
// Retail: 0x00534190
void CClientEquippedObj::OnMunitionHit(ClientCollisionRecord const* contact, void const* subObjID,
                                       CClientGameobj* munition)
{
    unsigned short const subObj = (unsigned short)reinterpret_cast<uintptr_t>(subObjID);
    if (SubObjectID::IsShieldEquipID(subObj))
    {
        CClientEquip* const wrapper = FindEquipFX(subObj);
        if (wrapper != nullptr && wrapper->GetEquip()->GetType() == EQUIP_TYPE_SHIELD)
        {
            static_cast<CCliShieldEquipFX*>(wrapper)->OnMunitionHit(contact, munition);
            return;
        }
    }
    CClientGameobj::OnMunitionHit(contact, subObjID, munition);
}

// Retail: 0x005356c0
void CClientEquippedObj::SetSubTarget(unsigned short subObj, unsigned targetID, unsigned short targetSubObj)
{
    EquipSubTarget& entry = m_SubTargets[subObj];
    entry.TargetID = targetID;
    entry.TargetSubObj = targetSubObj;
}

// Aims the gun, or with SUBOBJ_ID_NONE the object, at the target that the server sent last.
// Retail: 0x005357f0
void CClientEquippedObj::ApplySubTarget(unsigned short subObj)
{
    std::pair<std::map<unsigned short, EquipSubTarget>::iterator, bool> const inserted =
        m_SubTargets.insert(std::make_pair(subObj, EquipSubTarget()));
    EquipSubTarget const& entry = inserted.first->second;

    if (entry.TargetID == 0)
        return;
    CClientGameobj* const target = ClientObjDB_FindObject(entry.TargetID, ANY_GAMEOBJ_KIND);
    if (target == nullptr)
        return;

    if (subObj == SUBOBJ_ID_NONE)
    {
        IObjRW* current = nullptr;
        unsigned short currentSub = SUBOBJ_ID_NONE;
        GetTarget(current);
        GetSubtarget(currentSub);
        if (current != nullptr)
        {
            unsigned const currentID = current->GetID();
            unsigned const targetGoID = target->GetID();
            if (currentID == targetGoID && currentSub == entry.TargetSubObj)
                return;
        }
    }
    else
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->GetEquipManager().FindByID(subObj);
        if (equip == nullptr)
            return;
        CEGun* const gun = CEGun::Cast(equip);
        if (gun == nullptr)
            return;
        CSimple* gunTarget = nullptr;
        unsigned short gunSub = SUBOBJ_ID_NONE;
        gun->GetTarget(gunTarget, gunSub);
        if (gunTarget != nullptr)
        {
            unsigned const targetGoID = target->GetID();
            if (gunTarget->GetID() == targetGoID && gunSub == entry.TargetSubObj)
                return;
        }
    }

    static_cast<IObjAffect*>(this)->SetGunTarget(&subObj, static_cast<IObjRW*>(target),
                                            entry.TargetSubObj, 0);
}

// Attached equipment except shields comes off, all other parts are destroyed.
// Retail: 0x00533be0
void CClientEquippedObj::Explode(Vector const* pos)
{
    EquipTraverser walk;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        CEquip* const equip = eqObj->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
        if (attached != nullptr && equip->GetType() != EQUIP_TYPE_SHIELD)
            attached->SetFate(DamageEntry::SubObjFate::SEPARATED);
        equip->Destroy();
    }

    ArchGrpTraverser groups;
    for (;;)
    {
        CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        ArchGroup* const group = eqObj->GetArchGroups().Traverse(groups);
        if (group == nullptr)
            break;
        if (group->GetState() == ArchGroup::STATE_DESTROYED)
            continue;
        group->Kill(DamageEntry::SubObjFate::DESTROYED);
    }

    ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ)->GetArchGroups().DestroyDeadGroups();
    CClientGameobj::Explode(pos);
}

// Retail: 0x005343d0
bool CClientEquippedObj::UnLightFuse(IDString const* fuseID, unsigned short subObjID, float atT)
{
    for (CClientFuse& fuse : Fuses)
    {
        if (fuse.Name().ID == fuseID->ID)
        {
            fuse.UnBurn(subObjID, atT);
            return true;
        }
    }
    return false;
}

// Retail: 0x00534420
bool CClientEquippedObj::IsDeathFuseBurning()
{
    for (CClientFuse& fuse : Fuses)
    {
        if (fuse.IsDeathFuse() && !fuse.IsSpent())
            return true;
    }
    return false;
}

// Retail: 0x00534860
bool CClientEquippedObj::IsDying() const
{
    return const_cast<CClientEquippedObj*>(this)->IsDeathFuseBurning();
}

// A scan by the player also goes to the server, even when the scan here fails.
// Retail: 0x00535650
int CClientEquippedObj::ScanCargo(IObjRW* scanned, EquipDescVector& outCargo) const
{
    int const result = IObjInspectImpl::ScanCargo(scanned, outCargo);
    if (IsPlayerShipID(GetID()))
    {
        unsigned const scannedID = scanned->GetID();
        unsigned const selfID = GetID();
        GetLocalServerInterface()->SPScanCargo(selfID, scannedID, GetPlayerConnectionID());
    }
    return result;
}

unsigned CClientEquippedObj::HostObjectID(CClientEquippedObj* host)
{
    IObjInspect* inspect = host;
    return inspect->GetID();
}

unsigned CClientEquippedObj::TargetObjectID(IObjRW* target)
{
    if (target == nullptr)
        return 0;
    return target->GetID();
}

void CClientEquippedObj::InvokeServerSetTarget(SetTargetInfo const& info)
{
    // Null after the connection has ended.
    IServer* const server = GetLocalServerInterface();
    if (server == nullptr)
        return;
    server->SetTarget(GetPlayerConnectionID(), info);
}

// True only for USER_USE_ITEM.
// Retail: 0x00534460
bool CClientEquippedObj::HandleEquipMsg(SpaceCommand const* command)
{
    if (command->ID == USER_USE_ITEM)
    {
        // Without an id all active weapons fire.
        unsigned short hp = command->EquipID;
        unsigned short const* ids = nullptr;
        unsigned count = 0;
        if (command->EquipID != 0 || command->EquipIDHigh != 0)
        {
            ids = &hp;
            count = 1;
        }
        Vector target = command->TargetPos;
        int const playerID = (int)GetPlayerConnectionID();
        FireWeapons(ids, count, &target, playerID);
        return true;
    }

    if (command->ID != USER_ACTIVATE_ITEM)
        return false;

    CEqObj* ship = GetEqObject();

    CEquip* equip = ship->GetEquipManager().FindByID(command->EquipID);
    if (equip == nullptr || equip->IsDestroyed())
        return false;

    int const playerID = (int)GetPlayerConnectionID();
    unsigned short hpID = equip->GetID();
    int const sub = command->ActivateSubOp;

    switch (sub)
    {
    case ACTIVATE_SUB_OP_DEACTIVATE:
        ToggleItem(&hpID, false, playerID);
        return false;
    case ACTIVATE_SUB_OP_ACTIVATE:
        ToggleItem(&hpID, true, playerID);
        return false;
    case ACTIVATE_SUB_OP_TOGGLE:
    {
        bool const active = equip->IsActive();
        ToggleItem(&hpID, !active, playerID);
        return false;
    }
    case ACTIVATE_SUB_OP_EXCLUSIVE:
    {
        EquipTraverser trav((int)equip->GetType());
        CEquip* walk = ship->GetEquipManager().Traverse(trav);
        while (walk != nullptr)
        {
            unsigned short walkID = walk->GetID();
            if (walk == equip)
            {
                if (!walk->IsActive())
                    ToggleItem(&walkID, true, playerID);
            }
            else if (walk->IsActive())
            {
                ToggleItem(&walkID, false, playerID);
            }
            walk = ship->GetEquipManager().Traverse(trav);
        }
        return false;
    }
    case ACTIVATE_SUB_OP_SYNC_TYPE:
    {
        bool const want = equip->IsActive();
        EquipTraverser trav((int)equip->GetType());
        CEquip* walk = ship->GetEquipManager().Traverse(trav);
        while (walk != nullptr)
        {
            bool const cur = walk->IsActive();
            if (cur != want)
            {
                unsigned short walkID = walk->GetID();
                ToggleItem(&walkID, want, playerID);
            }
            walk = ship->GetEquipManager().Traverse(trav);
        }
        return false;
    }
    default:
        return false;
    }
}

// Shots of this client are aimed here and sent to the server. Shots of other players are repeated
// from the data of the server.
// Retail: 0x00534870
int CClientEquippedObj::FireWeapons(unsigned short const* equipIDs, unsigned count,
                                    Vector const* targetPos, int sourceClient)
{
    // Only the first launchers play a sound.
    constexpr unsigned MAX_SOUND_LAUNCHERS = 10;
    CCliLauncherFX* fired[MAX_SOUND_LAUNCHERS];
    unsigned firedCount = 0;

    if (sourceClient == NO_SOURCE_CLIENT || sourceClient == (int)GetPlayerConnectionID())
    {
        FireWeaponInfo info;
        info.ObjectID = GetID();
        if (targetPos != nullptr)
            info.TargetPos = *targetPos;

        if (count != 0)
        {
            for (unsigned i = 0; i < count; ++i)
            {
                CCliLauncherFX* const launcher = FindLauncherFX(equipIDs[i]);
                if (launcher == nullptr)
                    continue;
                bool const firedFlag = FireLauncher(launcher, targetPos, info);
                if (firedFlag && firedCount < MAX_SOUND_LAUNCHERS)
                {
                    fired[firedCount] = launcher;
                    ++firedCount;
                }
            }
        }
        else
        {
            for (CClientEquip* const wrapper : EquipFX)
            {
                CELauncher* const launch = CELauncher::Cast(wrapper->GetEquip());
                if (launch == nullptr || !launch->IsActive())
                    continue;
                if (!s_FireCountermeasuresWithWeapons &&
                    launch->GetType() == (unsigned)EQUIP_TYPE_CM_DROPPER)
                    continue;
                CCliLauncherFX* const launcher = static_cast<CCliLauncherFX*>(wrapper);
                bool const firedFlag = FireLauncher(launcher, targetPos, info);
                if (firedFlag && firedCount < MAX_SOUND_LAUNCHERS)
                {
                    fired[firedCount] = launcher;
                    ++firedCount;
                }
            }
        }

        if (!info.Hardpoints.empty())
        {
            GetLocalServerInterface()
                ->FireWeapon(GetPlayerConnectionID(), info);
        }
    }
    else
    {
        Vector aim = *targetPos;
        bool leadAimed = false;
        for (unsigned i = 0; i < count; ++i)
        {
            CCliLauncherFX* const launcher = FindLauncherFX(equipIDs[i]);
            if (launcher == nullptr)
                continue;
            if (SinglePlayer())
            {
                launcher->FireDirect(leadAimed ? &aim : targetPos);
            }
            else
            {
                static_cast<CClientEquippedObj*>(launcher->GetHost())
                    ->ApplySubTarget(launcher->GetEquip()->GetID());
                if (leadAimed)
                {
                    launcher->FireDirect(&aim);
                }
                else
                {
                    // The target position of an unguided gun is relative to its target. The next
                    // launchers use the same world position.
                    CEGun* const gun = CEGun::Cast(launcher->GetEquip());
                    if (gun != nullptr && !gun->MunitionArch()->IsGuided())
                    {
                        CSimple* target = nullptr;
                        unsigned short targetSubObj = 0;
                        gun->GetTarget(target, targetSubObj);
                        if (target != nullptr)
                        {
                            Transform targetXform = target->GetTransform();
                            aim = TransformPoint(targetXform, *targetPos);
                        }
                        leadAimed = true;
                        launcher->FireDirect(&aim);
                    }
                    else
                    {
                        launcher->FireDirect(targetPos);
                    }
                }
            }
            if (firedCount < MAX_SOUND_LAUNCHERS)
            {
                fired[firedCount] = launcher;
                ++firedCount;
            }
        }
    }

    PlaySharedFireSounds(fired, firedCount);
    return 0;
}

// Null when the id is no launcher.
CCliLauncherFX* CClientEquippedObj::FindLauncherFX(unsigned short equipID)
{
    CEquip* const equip = static_cast<CEqObj*>(m_Object)->GetEquipManager().FindByID(equipID);
    if (CELauncher::Cast(equip) == nullptr)
        return nullptr;
    for (CClientEquip* const wrapper : EquipFX)
    {
        if (wrapper->GetEquip() == equip)
            return static_cast<CCliLauncherFX*>(wrapper);
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    // Null when the target is not loot.
    CLoot* TractorLootOf(IObjRW* target)
    {
        CObject* const obj = const_cast<CObject*>(target->Cobject());
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_LOOT))
            return nullptr;
        return static_cast<CLoot*>(obj);
    }

    // A request without a source client also counts as local.
    bool IsLocalRequest(int sourceClient)
    {
        return sourceClient == NO_SOURCE_CLIENT ||
               (unsigned)sourceClient == GetPlayerConnectionID();
    }
} // namespace

// Returns -4 when no target was accepted. The server gets all targets, also the refused ones.
// Retail: 0x00535010
int CClientEquippedObj::TractorAll(unsigned short const* equipID,
                                std::vector<IObjRW*> const& targets, int sourceClient)
{
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr)
        return OBJ_RESULT_NOT_FOUND;

    CETractor* const tractor = CETractor::Cast(equip);
    if (tractor == nullptr)
        return OBJ_RESULT_NOT_FOUND;
    int accepted = 0;
    for (IObjRW* const target : targets)
    {
        if (tractor->AddTarget(TractorLootOf(target)) == TRACTOR_OK)
            ++accepted;
    }
    if (accepted <= 0)
        return -4;

    if (!local)
        return 0;

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    for (IObjRW* const target : targets)
        info.TargetIDs.push_back(target->GetID());
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

// Returns -4 without a target.
// Retail: 0x00534e60
int CClientEquippedObj::TractorSingle(unsigned short const* equipID, IObjRW* target, int sourceClient)
{
    const bool local = IsLocalRequest(sourceClient);
    if (SinglePlayer() && !local)
        return OBJ_RESULT_REFUSED;

    if (target == nullptr)
        return -4;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr)
        return OBJ_RESULT_NOT_FOUND;

    if (static_cast<CETractor*>(equip)->AddTarget(TractorLootOf(target)) != TRACTOR_OK)
        return OBJ_RESULT_REFUSED;

    if (!local)
        return 0;

    TractorObjectsInfo info;
    info.ObjectID = GetID();
    info.TractorEquipID = *equipID;
    info.TargetIDs.push_back(target->GetID());
    GetLocalServerInterface()->TractorObjects(GetPlayerConnectionID(), info);
    return 0;
}

// Only a change by this client goes to the server.
// Retail: 0x005351d0
int CClientEquippedObj::SetGunTarget(unsigned short const* equipID, IObjRW* target,
                                     unsigned short subTarget, int sourceClient)
{
    int const localID = (int)GetPlayerConnectionID();
    bool const local = sourceClient == NO_SOURCE_CLIENT || sourceClient == localID;

    if (SinglePlayer() && !local)
        return 0;

    CObject* const obj0 = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj0, CObject::CLASS_EQ_OBJ);

    CEquip* equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr || equip->IsDestroyed())
        return OBJ_RESULT_NOT_FOUND;

    CEGun* gun = CEGun::Cast(equip);
    if (gun == nullptr)
        return OBJ_RESULT_NOT_SUPPORTED;

    CSimple* const targetSimple =
        (target != nullptr)
            ? const_cast<CSimple*>(ObjectCast<CSimple>(target->Cobject(), CObject::CLASS_SIMPLE))
            : nullptr;

    bool const changed = gun->SetTarget(targetSimple, subTarget);
    if (!changed || !local)
        return 0;

    SetTargetInfo info{};
    info.ObjectID = HostObjectID(this);
    info.SubObjID = *equipID;
    info.TargetObjectID = TargetObjectID(target);
    info.TargetSubObjID = subTarget;
    InvokeServerSetTarget(info);
    return 0;
}

// Only a change by this client goes to the server.
// Retail: 0x00535330
int CClientEquippedObj::ToggleItem(unsigned short const* equipID, bool activate, int sourceClient)
{
    bool const local =
        sourceClient == NO_SOURCE_CLIENT || (unsigned)sourceClient == GetPlayerConnectionID();
    if (SinglePlayer() && !local)
        return 0;

    CObject* const obj = m_Object;
    CEqObj* const eqObj = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);

    CEquip* const equip = eqObj->GetEquipManager().FindByID(*equipID);
    if (equip == nullptr || equip->IsDestroyed())
        return 0;

    // The engine stays on while the ship strafes or uses a thruster.
    if (!activate && equip->GetType() == (unsigned)EQUIP_TYPE_ENGINE)
    {
        CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
        if (ship->GetStrafeDir() != STRAFE_NONE)
            return 0;
        if (ship->AnyThrustersOn())
            return 0;
    }

    bool const active = equip->IsActive();
    if (active == activate)
        return 0;
    equip->Activate(activate);

    if (local == 0)
        return 0;

    ActivateEquipInfo info;
    info.ObjectID = GetID();
    info.EquipID = *equipID;
    info.Activate = activate;
    GetLocalServerInterface()->ActivateEquip(GetPlayerConnectionID(),
                                             info);
    return 0;
}

// Repair kits only work on a damaged hull, shield batteries only on a damaged shield. The count
// is limited by the cargo.
// Retail: 0x00535470
int CClientEquippedObj::UseItem(unsigned short equipID, unsigned count, int sourceClient)
{
    if (!IsLocalRequest(sourceClient))
        return OBJ_RESULT_REFUSED;

    CEqObj* const eqObj = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
    CECargo* const cargo = CECargo::Cast(eqObj->GetEquipManager().FindByID(equipID));
    if (cargo == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "EqObj::use_item() couldn't find target item on Client request.");
        return OBJ_RESULT_NOT_FOUND;
    }

    const unsigned useCount = (cargo->GetCount() < count) ? cargo->GetCount() : count;

    const Archetype::AClassType classType = cargo->EquipArch()->GetClassType();
    if (classType == Archetype::A_CLASS_REPAIR_KIT)
    {
        CEqObj* const hull = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
        if (!(hull->GetRelativeHealth() < 1.0f))
            return 0;
    }
    else if (classType == Archetype::A_CLASS_SHIELD_BATTERY)
    {
        EquipTraverser walk((int)EQUIP_TYPE_SHIELD);
        for (;;)
        {
            CEqObj* const owner = ObjectCast<CEqObj>(m_Object, CObject::CLASS_EQ_OBJ);
            CEquip* const shield = owner->GetEquipManager().Traverse(walk);
            if (shield == nullptr)
                return 0;
            if (!(shield->GetRelativeHealth() < 1.0f))
                continue;
            if (shield->GetMaxHitPoints() > 0.0f)
                break;
        }
    }
    else
    {
        return 0;
    }

    SPUseItem info;
    info.ObjectID = GetID();
    info.ItemID = equipID;
    info.Count = (unsigned short)useCount;
    GetLocalServerInterface()->SPRequestUseItem(info, GetPlayerConnectionID());
    return 0;
}
