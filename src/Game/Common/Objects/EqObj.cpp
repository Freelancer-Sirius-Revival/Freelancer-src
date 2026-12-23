// CEqObj: an object with equipment, the base of ships and solars.
//
// Retail: Common.dll, Common\CEqObj.cpp.

#include "Common/Object.h"
#include "Common/ELauncher.h"
#include "Common/EShield.h"
#include "Common/Hierarchy.h"
#include "X86Math/X86Math.h"

#include "Common/IObjDB.h"
#include "Common/PhySys.h"
#include "Common/AnimDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Math/X87Trig.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"

#include <cmath>
#include <list>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The equipment that counts for the GetTotal functions. A shield does not.
    const int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER | EQUIP_TYPE_GUN |
                                      EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
                                      EQUIP_TYPE_CLOAK;

    bool s_CloakCountsInTotalHitPoints = true;
    bool s_WarnInternalOnHardpoint = false;

    const DecompExtended::Key EQOBJ_KEYS[] = {
        DecompExtended::Bool("Damage", "cloak_counts_in_total_hit_points",
                           &s_CloakCountsInTotalHitPoints, true, DecompExtended::SIDE_SERVER,
                           "On: a cloaking device's hit points count in a ship's total hit "
                           "points, against which the server scales the damage of hazard "
                           "zones."),
        DecompExtended::Bool("Log", "warn_internal_on_hardpoint", &s_WarnInternalOnHardpoint, false,
                           DecompExtended::SIDE_BOTH,
                           "Warn when the game ignores a hardpoint on internal equipment."),
    };

    DecompExtended::Registration s_EqObjKeysRegistration(EQOBJ_KEYS);

    int TotalHitPointsMask()
    {
        return s_CloakCountsInTotalHitPoints ? ATTACHED_NO_SHIELD_MASK
                                             : ATTACHED_NO_SHIELD_MASK & ~EQUIP_TYPE_CLOAK;
    }
} // namespace

// Retail: 0x062a9010
CEqObj::CEqObj(Class objectClass)

    : CSimple(objectClass)
{
    m_EquipManager.Init(this);
    m_VibeID = NO_VIBE_ID;
    m_SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
    m_SpaceCostume.PartIDs[COSTUME_BODY] = 0;
    m_SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    m_SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    m_SpaceCostume.AccessoryCount = 0;
    VoiceID = 0;
    m_CloakPercent = 0.0f;
    m_ArchGroups.Init(this);
    m_WeaponsOffline = 0;
    m_DockingBaseID = 0;
    m_DockingPointBaseID = 0;
    // Only the client connects a listener.
    m_Notify = nullptr;
    m_ExplosionDmgCached = false;
    m_ExplosionDmgRadius = 0.0f;
    m_ExplosionDmgCenter = {0.0f, 0.0f, 0.0f};
    m_ControlExclusion = 0;
    m_BehaviorMgr = nullptr;
    m_Power = 0.0f;
    m_MaxPower = 0.0f;
    BehaviorIndex = -1;
}

// Collisions and controllers end before the equipment is deleted.
// Retail: 0x062a9190
CEqObj::~CEqObj()
{
    PhySys::SetCollisionState(this, false);

    EquipTraverser trav;
    for (CEquip* item = m_EquipManager.Traverse(trav); item != nullptr; item = m_EquipManager.Traverse(trav))
        item->DisableController();

    if (m_BehaviorMgr != nullptr)
    {
        delete m_BehaviorMgr;
        m_BehaviorMgr = nullptr;
    }

    m_EquipManager.Clear();
    m_ArchGroups.Clear();
}

// An item that fails does not stop the others.
// Retail: 0x062a9690
void CEqObj::LoadEquipAndCargo(EquipDescVector const& items, bool clear)
{
    if (clear)
        ClearEquipAndCargo();

    for (EquipDesc const& item : items)
        AddItem(item);
}

// Retail: 0x062a96d0
void CEqObj::ClearEquipAndCargo()
{
    m_EquipManager.Clear();
}

// Retail: 0x062a96e0
bool CEqObj::AddItem(EquipDesc const& desc)
{
    if (desc.Equipped)
        return AddEquippedItem(desc);
    return AddCargoItem(desc);
}

// The item stays even if its hardpoint does not exist.
// Retail: 0x062a9700
bool CEqObj::AddEquippedItem(EquipDesc const& desc)
{
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%s)\n",
              __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(), FormatLogID(desc.ArchID, true));
        return false;
    }

    CEquip* const equip = AllocEquip(desc.ID, arch, desc.Mission);
    if (equip == nullptr)
        return false;

    equip->SetHitPoints(desc.Health * arch->HitPts);
    if (!desc.IsInternal())
    {
        CExternalEquip* const ext = CExternalEquip::Cast(equip);
        if (ext != nullptr)
        {
            ext->Connect(desc.Hardpoint.Value);
        }
        else if (s_WarnInternalOnHardpoint)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Object(%s) tried to connect internal type(%s) to "
                  "hardpoint(%s). Ignorable.",
                  __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(),
                  arch->Nickname.GetLogString(), desc.Hardpoint.Value);
        }
    }
    m_EquipManager.AddNewEquipment(equip);
    return true;
}

// Retail: 0x062a9820
bool CEqObj::AddCargoItem(EquipDesc const& desc)
{
    Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
    if (arch == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Object(%s) missing equipment archetype(%s)\n",
              __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(), FormatLogID(desc.ArchID, true));
        return false;
    }

    CECargo* const cargo = new CECargo(this, desc.ID, arch, desc.Mission);
    cargo->Init(desc.Health, (unsigned)desc.Count, desc.GetHardpoint());
    m_EquipManager.AddNewEquipment(cargo);
    return true;
}

// An item that list does not have gets the count 0, a new one is added.
// Retail: 0x062a9920
bool CEqObj::SyncCargo(EquipDescList const& list)
{
    EquipTraverser trav(EQUIP_TYPE_CARGO);
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        EquipDesc const* const desc = list.FindEquipmentItem(item->GetID());
        CECargo* const cargo = static_cast<CECargo*>(item);
        if (desc != nullptr)
        {
            cargo->SetCount((unsigned)desc->Count);
            item->SetHitPoints(item->GetMaxHitPoints() * desc->Health);
        }
        else
        {
            cargo->SetCount(0);
        }
        item = m_EquipManager.Traverse(trav);
    }

    for (EquipDesc const& desc : list)
    {
        if (desc.Equipped)
            continue;
        if (m_EquipManager.FindByID(desc.ID) != nullptr)
            continue;
        Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
        if (arch == nullptr)
            continue;
        CECargo* const cargo = new CECargo(this, desc.ID, arch, desc.Mission);
        cargo->Init(desc.Health, (unsigned)desc.Count, desc.GetHardpoint());
        m_EquipManager.AddNewEquipment(cargo);
    }
    return true;
}

// Null for a type that is not supported.
// Retail: 0x062a9a90
CEquip* CEqObj::AllocEquip(unsigned short equipID, Archetype::CEquipmentArchetype* arch,
                            bool missionFlag)
{
    int const classType = (int)arch->GetClassType();

    if (classType == Archetype::A_CLASS_GUN || classType == Archetype::A_CLASS_MINE_DROPPER ||
        classType == Archetype::A_CLASS_COUNTER_MEASURE_DROPPER)
    {
        Archetype::CLauncherArchetype const* const launcherArch =
            static_cast<Archetype::CLauncherArchetype const*>(arch);
        if (Archetype::GetEquipment(launcherArch->ProjectileArchetype.ID) == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Object(%s): launcher %s names projectile %s, which does not "
                  "exist; the launcher is left out\n",
                  __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(),
                  arch->Nickname.GetLogString(), launcherArch->ProjectileArchetype.GetLogString());
            return nullptr;
        }
    }

    switch (classType)
    {
    case Archetype::A_CLASS_CARGO_POD:
        return new CECargoPod(this, equipID, static_cast<Archetype::CCargoPodArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_POWER:
        return new CEPower(this, equipID, static_cast<Archetype::CPowerArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        return new CEShieldGenerator(this, equipID, static_cast<Archetype::CShieldGeneratorArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_GUN:
        return new CEGun(this, equipID, static_cast<Archetype::CGunArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_MINE_DROPPER:
        return new CEMineDropper(this, equipID, static_cast<Archetype::CMineDropperArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        return new CECounterMeasureDropper(this, equipID, static_cast<Archetype::CCounterMeasureDropperArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_SCANNER:
        return new CEScanner(this, equipID, static_cast<Archetype::CScannerArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_LIGHT:
        return new CELightEquip(this, equipID, static_cast<Archetype::CLightArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_ATTACHED_FX:
        return new CEAttachedFX(this, equipID, static_cast<Archetype::CAttachedFXEquipArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_INTERNAL_FX:
        return new CEInternalFX(this, equipID, static_cast<Archetype::CInternalFXEquipArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_REPAIR_DROID:
        return new CERepairDroid(this, equipID, static_cast<Archetype::CRepairDroidArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_CLOAKING_DEVICE:
        return new CECloakingDevice(this, equipID, static_cast<Archetype::CCloakingDeviceArchetype const*>(arch), missionFlag);
    case Archetype::A_CLASS_ARMOR:
        return new CEArmor(this, equipID, static_cast<Archetype::CArmorArchetype const*>(arch), missionFlag);
    default:
        break;
    }

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: alloc_equip: Object(%s) cannot equip archetype %s",
          __FILE__, __LINE__, GetArchetype()->Nickname.GetLogString(), arch->Nickname.GetLogString());
    return nullptr;
}

// One shield for each link, shared by its generators.
// Retail: 0x062abbe0
void CEqObj::LinkShields()
{
    Archetype::CEqObjArchetype const* const eq = Eqobjarch();
    std::vector<Archetype::ShieldLink> const& links = eq->ShieldLinks;
    for (Archetype::ShieldLink const& link : links)
    {
        CEShield* shield = nullptr;
        for (CacheString const& generatorHp : link.GeneratorHps)
        {
            CEShieldGenerator* const gen = CEShieldGenerator::Cast(m_EquipManager.FindByHardpoint(generatorHp));
            if (gen == nullptr || gen->GetLinkedShield() != nullptr)
                continue;
            if (shield == nullptr)
            {
                Archetype::CEquipmentArchetype* const shieldArch = Archetype::GetEquipmentByName(link.ShieldArch);
                if (shieldArch == nullptr)
                {
                    // The links after this one get no shield, either.
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Failed to create shield(%s) on hardpoint(%s). "
                          "(Ignorable)",
                          __FILE__, __LINE__, link.ShieldArch.GetLogString(), link.Hardpoint.Value);
                    return;
                }
                shield = new CEShield(this, link.EquipID, static_cast<Archetype::CShieldArchetype const*>(shieldArch), false);
                shield->Connect(link.Hardpoint.Value);
                m_EquipManager.AddNewEquipment(shield);
            }
            gen->LinkShield(shield);
        }
    }
}

// Groups without health are destroyed after all are read.
// Retail: 0x062a9420
void CEqObj::LoadArchGroups(std::list<CollisionGroupDesc> const& descs)
{
    Archetype::CEqObjArchetype* const eq = Eqobjarch();
    for (CollisionGroupDesc const& desc : descs)
    {
        Archetype::CollisionGroup const* const groupArch = eq->GetGroupByID(desc.ID);
        // A server with other data can send a group that this archetype does not have.
        if (groupArch == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Object %s: archetype %s has no collision group %u; "
                  "the group is left out\n",
                  __FILE__, __LINE__, FormatLogID(GetID(), true), eq->Nickname.GetLogString(),
                  (unsigned int)desc.ID);
            continue;
        }
        ArchGroup* const group = new ArchGroup(*groupArch, this);
        group->SetRelativeHealth(desc.Health);
        if (desc.Health == 0.0f)
            group->Kill(DamageEntry::SubObjFate::DISAPPEAR);
        m_ArchGroups.AddNewArchGroup(group);
    }
    m_ArchGroups.DestroyDeadGroups();
}

// Retail: 0x062a94f0
void CEqObj::ClearArchGroups()
{
    m_ArchGroups.Clear();
}

// Also the destroyed groups.
// Retail: 0x062a9500
void CEqObj::GetCollisionGroupDescription(std::list<CollisionGroupDesc>& outDescs) const
{
    ArchGrpTraverser traverser;
    for (ArchGroup const* group = m_ArchGroups.Traverse(traverser); group != nullptr;
         group = m_ArchGroups.Traverse(traverser))
    {
        CollisionGroupDesc desc;
        group->GetCollisionGroupDesc(desc);
        outDescs.push_back(desc);
    }
}

// Retail: 0x062a9f00
void CEqObj::GetEquipDescList(EquipDescVector& outList) const
{
    EquipDesc desc;

    outList.Reserve(outList.Count() + m_EquipManager.GetInternalCount() + m_EquipManager.GetExternalCount());

    EquipTraverser walk;
    for (CEquip const* eq = m_EquipManager.Traverse(walk); eq != nullptr;
         eq = m_EquipManager.Traverse(walk))
    {
        if (eq->GetEquipDesc(desc))
            outList.Add(desc);
    }
}

// One entry for each docking sphere, also if its animation does not exist.
// Retail: 0x062aadc0
void CEqObj::InitDockingPoints(unsigned int baseID)
{
    m_DockingPointBaseID = baseID;

    Archetype::CEqObjArchetype const* const arch = Eqobjarch();
    m_DockingPoints.reserve(arch->DockingSpheres.size());

    for (Archetype::CEqObjArchetype::DockingSphere const& sphere : arch->DockingSpheres)
    {
        int animChannel = NO_ANIM_SCRIPT;
        if (sphere.AnimName.c_str()[0] != '\0')
        {
            animChannel = DALib::g_Anim->PlayScript(AsOpaqueDword(arch->GetScriptIndex()),
                                                 this->m_EngineInstanceID,
                                                 sphere.AnimName.c_str(), nullptr, nullptr);
            if (animChannel == NO_ANIM_SCRIPT)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: failed to find animation (%s) in object (%s)\n",
                      __FILE__, __LINE__,
                      sphere.AnimName.c_str(),
                      this->GetArchetype()->Nickname.GetLogString());
            }
        }

        DockAnimInfo entry;
        entry.AnimChannel = animChannel;
        m_DockingPoints.push_back(entry);
    }
}

// The collision groups come before the equipment.
// Retail: 0x062a92e0
void CEqObj::Init(CreateParms const& parms)
{
    CSimple::Init(parms);

    m_VibeID = (int)parms.VibeID;
    m_SpaceCostume.PartIDs[COSTUME_HEAD] = parms.SpaceCostume.PartIDs[COSTUME_HEAD];
    m_SpaceCostume.PartIDs[COSTUME_BODY] = parms.SpaceCostume.PartIDs[COSTUME_BODY];
    m_SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND];
    m_SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND];

    // The count can be higher than the number of ids that are copied.
    m_SpaceCostume.AccessoryCount = parms.SpaceCostume.AccessoryCount;
    int const accessoryCount = (int)m_SpaceCostume.AccessoryCount;
    for (int accessoryIndex = 0; accessoryIndex < accessoryCount &&
         accessoryIndex < (int)COSTUME_ACCESSORY_CAPACITY; ++accessoryIndex)
        m_SpaceCostume.AccessoryIDs[accessoryIndex] = parms.SpaceCostume.AccessoryIDs[accessoryIndex];

    VoiceID = parms.VoiceID;

    LoadArchGroups(parms.ArchGroupDescs);

    LoadEquipAndCargo(parms.Equipment, true);

    if (m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD_GEN) != nullptr)
        LinkShields();

    m_MaxPower = 0.0f;
    EquipTraverser powerWalk(EQUIP_TYPE_POWER);
    for (CEquip* powerEquip = m_EquipManager.Traverse(powerWalk); powerEquip != nullptr;
         powerEquip = m_EquipManager.Traverse(powerWalk))
    {
        float const add = powerEquip->IsDestroyed()
                              ? 0.0f
                              : static_cast<Archetype::CPowerArchetype const*>(powerEquip->EquipArch())->Capacity;
        m_MaxPower = add + m_MaxPower;
    }
    m_Power = m_MaxPower;
}

// Retail: 0x06287270
CEqObj::DockAnimInfo::DockAnimInfo()
{
    OpenRequested = false;
    AnimChannel = NO_ANIM_SCRIPT;
    PreviousPlaybackTime = 0.0f;
}

// A cloaked object is no target.
// Retail: 0x06287240
bool CEqObj::IsTargetable() const
{
    if ((GetSimpleFlags() & SIMPLE_FLAG_TARGETABLE) == 0)
        return false;
    return !(m_CloakPercent >= 1.0f);
}

// Retail: 0x06262d50
Archetype::CEqObjArchetype* CEqObj::Eqobjarch() const
{
    return static_cast<Archetype::CEqObjArchetype*>(GetArchetype());
}

// Retail: 0x062a9590
bool CEqObj::IsDamagedObjAttached(CacheString const& name) const
{
    return m_AttachedDamageObjs.find(name) != m_AttachedDamageObjs.end();
}

// Retail: 0x062a95f0
void CEqObj::AttachingDamagedObj(CacheString const& name)
{
    m_AttachedDamageObjs.insert(name);
}

// The string id of the name in the reputation data.
// Retail: 0x062aa420
unsigned CEqObj::GetName() const
{
    FmtStr nameFmtA;
    FmtStr nameFmtB;
    wchar_t const* wideName = nullptr;
    Reputation::Vibe::GetName(m_VibeID, nameFmtA, nameFmtB, wideName);
    return nameFmtA.GetMadLibID();
}

// Retail: 0x06287230
float CEqObj::GetCloakPercentage() const
{
    return m_CloakPercent;
}

// Retail: 0x06287210
int CEqObj::IsCloaked() const
{
    // From 0 to 1, where 1 is cloaked.
    return (m_CloakPercent >= 1.0f) ? 1 : 0;
}

// Retail: 0x062aa640
float CEqObj::AttitudeTowards(CEqObj const* other) const
{
    // 0 if the lookup fails.
    float attitude = 0.0f;
    VibeResult const result = Reputation::Vibe::AttitudeTowards(m_VibeID, other->m_VibeID, attitude);
    if (result != VIBE_RESULT_OK)
        return 0.0f;
    return attitude;
}

// Retail: 0x062aa600
void CEqObj::AttitudeTowardsSymmetrical(float& outAtt, CEqObj const* other,
                                          float& outReverse) const
{
    VibeResult const result = Reputation::Vibe::AttitudeTowardsSymmetrical(
        m_VibeID, other->m_VibeID, outAtt, outReverse);
    if (result != VIBE_RESULT_OK)
    {
        outAtt = 0.0f;
        outReverse = 0.0f;
    }
}

// Only the owner deletes the behavior manager.
// Retail: 0x062aa3d0
void CEqObj::Disconnect(IObjRW* watcher)
{
    if (m_BehaviorMgr == nullptr)
        return;
    if (m_BehaviorMgr->OwnerObject() != watcher)
        return;
    delete m_BehaviorMgr;
    m_BehaviorMgr = nullptr;
}

// The intruder checks of the shields end before the body does.
// Retail: 0x062aa2f0
void CEqObj::UnmakePhysical()
{
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->DestroyIntruderChecker();
    }
    CSimple::UnmakePhysical();
}

// The shields need intruder checks on the new body.
// Retail: 0x062aa360
void CEqObj::RemakePhysical(PhySys::CreateParms const& parms, float radius)
{
    CObject::RemakePhysical(parms, radius);
    EquipTraverser trav(EQUIP_TYPE_SHIELD);
    for (CEShield* shield = CEShield::Cast(m_EquipManager.Traverse(trav)); shield != nullptr;
         shield = CEShield::Cast(m_EquipManager.Traverse(trav)))
    {
        shield->AttachIntruderChecker();
    }
}

// Docking animations also run without behavior.
// Retail: 0x062aa520
int CEqObj::Update(float dt, unsigned flags)
{
    CObject::Update(dt, flags);

    bool weaponsOfflineDestroyed = false;
    if (m_WeaponsOffline != 0)
    {
        double const relHealth = CSimple::GetRelativeHealth();
        weaponsOfflineDestroyed = (relHealth <= 0.0);
    }

    // All but lights, effects, cargo and trade lane equipment.
    EquipTraverser trav((int)~(EQUIP_TYPE_LIGHT | EQUIP_TYPE_ATTACHED_FX | EQUIP_TYPE_CARGO |
                                EQUIP_TYPE_INTERNAL_FX | EQUIP_TYPE_TRADE_LANE));
    CEquip* item = m_EquipManager.Traverse(trav);
    while (item != nullptr)
    {
        item->Update(dt, flags);
        item = m_EquipManager.Traverse(trav);
    }

    if (m_BehaviorMgr != nullptr && !weaponsOfflineDestroyed && (flags & NO_BEHAVIOR) == 0 &&
        (m_ControlExclusion & CONTROL_EXCLUSION_BEHAVIOR) == 0)
    {
        m_BehaviorMgr->UpdateBehaviorTick(dt);
    }

    UpdateDockingAnimations(dt);
    return 0;
}

// UpdateDockingAnimations plays the animation.
// Retail: 0x062ab130
ObjActivateResult CEqObj::Activate(bool on, unsigned dockIndex)
{
    // There is one docking point for each docking sphere (InitDockingPoints).
    Archetype::CEqObjArchetype const* arch = Eqobjarch();
    if (dockIndex >= arch->DockingSpheres.size())
        return OBJ_ACTIVATE_FAILED;
    bool wasOn = m_DockingPoints[dockIndex].OpenRequested;
    m_DockingPoints[dockIndex].OpenRequested = on;
    return (on == wasOn) ? OBJ_ACTIVATE_NO_CHANGE : OBJ_ACTIVATE_CHANGED;
}

// Retail: 0x062ab190
bool CEqObj::GetActivateState(std::vector<bool>& outStates)
{
    bool anyActive = false;
    for (DockAnimInfo const& entry : m_DockingPoints)
    {
        bool active = entry.OpenRequested;
        outStates.push_back(active);
        if (active)
            anyActive = true;
    }
    return anyActive;
}

// If it fails, out is the velocity of the whole object.
// Retail: 0x062ab330
bool CEqObj::GetSubObjVelocity(unsigned short subObjID, Vector& out) const
{
    out = GetVelocity();
    Vector local;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        CExternalEquip const* external = CExternalEquip::Cast(eq);
        if (external == nullptr)
            return false;
        if (!external->GetVelocity(local))
            return false;
    }
    else
    {
        if (!SubObjectID::IsArchGroupID(subObjID))
            return false;
        ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
        if (group == nullptr)
            return false;
        if (!group->GetVelocity(local))
            return false;
    }
    out = local;
    return true;
}

// Retail: 0x062ab3f0
bool CEqObj::GetSubObjCenterOfMass(unsigned short subObjID, Vector& out) const
{
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        CExternalEquip const* external = CExternalEquip::Cast(eq);
        if (external == nullptr)
            return false;
        Vector local{ 0.0f, 0.0f, 0.0f };
        if (!external->GetCenterOfMass(local))
            return false;
        out = local;
        return true;
    }
    if (!SubObjectID::IsArchGroupID(subObjID))
        return false;

    ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
    if (group == nullptr)
        return false;
    Vector local{ 0.0f, 0.0f, 0.0f };
    if (!group->GetCenterOfMass(local))
        return false;
    out = local;
    return true;
}

// Retail: 0x062ab820
bool CEqObj::GetSubObjMaxHitPts(unsigned short subObjID, float& out) const
{
    out = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        out = eq->GetMaxHitPoints();
        return true;
    }
    if (!SubObjectID::IsArchGroupID(subObjID))
        return false;

    ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
    if (group == nullptr)
        return false;
    out = (float)group->GetMaxHitPoints();
    return true;
}

// SUBOBJ_ID_ROOT is the hull alone.
// Retail: 0x062ab8a0
bool CEqObj::GetSubObjRelativeHealth(unsigned short subObjID, float& out) const
{
    out = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return false;
        out = (float)eq->GetRelativeHealth();
        return true;
    }
    if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
        if (group == nullptr)
            return false;
        out = (float)group->GetRelativeHealth();
        return true;
    }
    if (subObjID == SUBOBJ_ID_ROOT)
    {
        out = (float)CSimple::GetRelativeHealth();
        return true;
    }
    return false;
}

// Only attached equipment has an instance.
// Retail: 0x062ab990
long CEqObj::SubObjIDToInst(unsigned short subObjID) const
{
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq == nullptr)
            return INVALID_INSTANCE_INDEX;
        CAttachedEquip const* const attached = CAttachedEquip::Cast(eq);
        if (attached == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "Tried to get inst for non-attached equipment.");
            return INVALID_INSTANCE_INDEX;
        }
        return attached->GetRootIndex();
    }
    if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
        if (group == nullptr)
            return INVALID_INSTANCE_INDEX;
        return group->GetRootIndex();
    }
    if (subObjID == SUBOBJ_ID_ROOT)
        return m_EngineInstanceID;
    return INVALID_INSTANCE_INDEX;
}

// An existing manager gets the new graph.
// Retail: 0x062ac240
IBehaviorManager* CEqObj::CreateBehaviorInterface(IObjRW* owner, int graphID)
{
    if (m_BehaviorMgr == nullptr)
        m_BehaviorMgr = new IBehaviorManager(owner);
    m_BehaviorMgr->ConnectObjectDB(GetObjectDatabase());
    m_BehaviorMgr->SetStateGraph(graphID, false);
    return m_BehaviorMgr;
}

// Retail: 0x062aa250
void CEqObj::EnableControllers()
{
    EquipTraverser trav;
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->EnableController();
}

// Retail: 0x062aa2a0
void CEqObj::DisableControllers()
{
    EquipTraverser trav;
    for (CEquip* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        eq->DisableController();
}

// True for a hardpoint of a dock. Otherwise the object's own position and orientation, turned
// around.
// Retail: 0x062aa980
bool CEqObj::LaunchPos(Vector& outPos, Matrix& outOrient, int hardpointIndex) const
{
    Archetype::CEqObjArchetype* arch = Eqobjarch();
    if ((unsigned)hardpointIndex < (unsigned)arch->DockingSpheres.size())
    {
        char const* hpName = arch->DockingSpheres[(unsigned)hardpointIndex].HardpointName.c_str();
        if (HardpointPosition(this->m_EngineInstanceID, hpName, &outPos, &outOrient))
        {
            // Turns the frame by 90 degrees around its own y axis. The position of a ship depends
            // on this rounding.
            double const SPREAD_ANGLE = HALF_PI_FLOAT;
            Vector const col1{ outOrient.e[0][1], outOrient.e[1][1], outOrient.e[2][1] };
            float const w = X87CosF(SPREAD_ANGLE);
            double const len = sqrt(((double)col1.z * col1.z + (double)col1.x * col1.x) + (double)col1.y * col1.y);
            float const scale = (float)(X87Sin(SPREAD_ANGLE) / len);
            Quaternion const quat{ w, scale * col1.x, scale * col1.y, scale * col1.z };

            Matrix const spreadMatrix = QuaternionToMatrix(quat);
            outOrient = MultiplyMatrices(spreadMatrix, outOrient);
            return true;
        }

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object %s: docking_sphere %d of archetype %s names "
              "hardpoint %s, which its model does not have; the launch uses the object's own "
              "position\n",
              __FILE__, __LINE__, FormatLogID(GetID(), true), hardpointIndex,
              arch->Nickname.GetLogString(), hpName);
    }

    // A turn by 180 degrees around the y axis.
    outPos = this->m_Transform.translation;
    outOrient = this->m_Transform.rotation;

    double const FALLBACK_ANGLE = PI_FLOAT;
    double const cosA = X87Cos(FALLBACK_ANGLE);
    double const sinA = X87Sin(FALLBACK_ANGLE);
    for (int col = 0; col < 3; ++col)
    {
        double const row0 = outOrient.e[0][col];
        double const row2 = outOrient.e[2][col];
        outOrient.e[0][col] = (float)(sinA * row2 + row0 * cosA);
        outOrient.e[2][col] = (float)(cosA * row2 - row0 * sinA);
    }
    return false;
}

// The cache is in the space of the object, the result in world space.
// Retail: 0x062abd50
bool CEqObj::GetExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    if (!m_ExplosionDmgCached)
    {
        m_ExplosionDmgCached = true;
        ComputeExplosionDmgBoundingSphere(m_ExplosionDmgRadius, m_ExplosionDmgCenter);
    }
    outRadius = m_ExplosionDmgRadius;

    outCenter = TransformPoint(GetTransform(), m_ExplosionDmgCenter);
    return true;
}

// The sphere starts at the middle of the box around all spheres and grows until it covers each one.
// Damage depends on this rounding.
void CEqObj::ComputePartBoundingSphere(long rootInstance, Transform const& rootXform, unsigned short subObjID,
                                       float& outRadius, Vector& outCenter) const
{
    float rootExtent = 0.0f;
    Vector rootLocal = {0.0f, 0.0f, 0.0f};
    DALib::g_Engine->GetInstanceExtent(rootInstance, INSTANCE_EXTENT_SELF, &rootExtent, &rootLocal);
    Vector const rootCenter = TransformPoint(rootXform, rootLocal);

    float minX = rootCenter.x - rootExtent;
    float maxX = rootCenter.x + rootExtent;
    float minY = rootCenter.y - rootExtent;
    float maxY = rootCenter.y + rootExtent;
    float minZ = rootCenter.z - rootExtent;
    float maxZ = rootCenter.z + rootExtent;

    std::vector<Geometry::Sphere> childSpheres;

    for (InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
             rootInstance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
         child != INVALID_INSTANCE_INDEX;
         child = DALib::g_Engine->GetRelatedInstance(rootInstance, RELATED_DESCENDANTS, child))
    {
        if (InstToSubobjID(child) != subObjID)
            continue;

        float childExtent = 0.0f;
        Vector childLocal;
        DALib::g_Engine->GetInstanceExtent(child, INSTANCE_EXTENT_SELF, &childExtent, &childLocal);

        Vector const childCenter = TransformPoint(*DALib::g_Engine->GetInstanceTransform(child), childLocal);

        Geometry::Sphere sphere;
        sphere.center = childCenter;
        sphere.radius = childExtent;
        childSpheres.push_back(sphere);

        // The sums are rounded to float only where they are stored.
        double const candMinX = (double)childCenter.x - childExtent;
        if (!(minX < candMinX))
            minX = (float)candMinX;
        double const candMaxX = (double)childCenter.x + childExtent;
        if (!(maxX > candMaxX))
            maxX = (float)candMaxX;
        double const candMinY = (double)childCenter.y - childExtent;
        if (!(minY < candMinY))
            minY = (float)candMinY;
        double const candMaxY = (double)childCenter.y + childExtent;
        if (!(maxY > candMaxY))
            maxY = (float)candMaxY;
        double const candMinZ = (double)childCenter.z - childExtent;
        if (!(minZ < candMinZ))
            minZ = (float)candMinZ;
        double const candMaxZ = (double)childCenter.z + childExtent;
        if (!(maxZ > candMaxZ))
            maxZ = (float)candMaxZ;
    }

    // Only the z sum is rounded before it is halved.
    outCenter.x = (float)(((double)maxX + minX) * 0.5);
    outCenter.y = (float)(((double)maxY + minY) * 0.5);
    float const sumZ = (float)((double)maxZ + minZ);
    outCenter.z = (float)((double)sumZ * 0.5);

    // spanX is not rounded.
    double const spanX = (double)maxX - minX;
    float const spanY = (float)((double)maxY - minY);
    float const spanZ = (float)((double)maxZ - minZ);
    double maxSpan = (spanX > spanY) ? spanX : (double)spanY;
    if (!(maxSpan > spanZ))
        maxSpan = spanZ;
    double const halfSpan = maxSpan * 0.5;
    outRadius = (float)halfSpan;

    {
        double const dx = (double)outCenter.x - rootCenter.x;
        double const dy = (double)outCenter.y - rootCenter.y;
        double const dz = (double)outCenter.z - rootCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + rootExtent;
        if (reach > halfSpan)
            outRadius = (float)reach;
    }

    for (Geometry::Sphere const& sphere : childSpheres)
    {
        double const dx = (double)sphere.center.x - outCenter.x;
        double const dy = (double)sphere.center.y - outCenter.y;
        double const dz = (double)sphere.center.z - outCenter.z;
        double const reach = std::sqrt((dz * dz + dy * dy) + dx * dx) + sphere.radius;
        if (reach > outRadius)
            outRadius = (float)reach;
    }

    outCenter = InverseTransformPoint(rootXform, outCenter);
}

// Retail: 0x062abde0
void CEqObj::ComputeExplosionDmgBoundingSphere(float& outRadius, Vector& outCenter) const
{
    ComputePartBoundingSphere(m_EngineInstanceID, GetTransform(), SUBOBJ_ID_ROOT, outRadius, outCenter);
}

// Retail: 0x062ac230
IBehaviorManager* CEqObj::GetBehaviorInterface()
{
    return m_BehaviorMgr;
}

// Retail: 0x062ac2e0
void CEqObj::SetControlExclusion(unsigned int flags)
{
    m_ControlExclusion = flags;
}

// Retail: 0x062ac2f0
bool CEqObj::IsControlExcluded(unsigned int flags) const
{
    return (m_ControlExclusion & flags) != 0;
}

// Retail: 0x06287690
unsigned CEqObj::GetBase() const
{
    return m_DockingBaseID;
}

// Retail: 0x06287670
bool CEqObj::IsBase() const
{
    return m_DockingBaseID != 0;
}

// Retail: 0x062876a0
unsigned int const& CEqObj::GetDockTarget() const
{
    return m_DockingPointBaseID;
}

// Retail: 0x06287680
bool CEqObj::IsDock() const
{
    return m_DockingPointBaseID != 0;
}

// Retail: 0x062876b0
float CEqObj::GetPower() const
{
    return m_Power;
}

// Retail: 0x062876c0
void CEqObj::SetPower(float newPower)
{
    m_Power = newPower;
}

// Retail: 0x062876d0
float CEqObj::GetMaxPower() const
{
    return m_MaxPower;
}

// Retail: 0x062876e0
float CEqObj::GetPowerRatio() const
{
    if (m_MaxPower <= 0.0f)
        return 0.0f;
    return m_Power / m_MaxPower;
}

// Retail: 0x06287710
int CEqObj::GetVibe() const
{
    return m_VibeID;
}

// Retail: 0x062aba80
int CEqObj::EnumerateSubObjs() const
{
    return (int)m_ArchGroups.Size() + (int)m_EquipManager.GetInternalCount() + (int)m_EquipManager.GetExternalCount();
}

// Retail: 0x062ab100
unsigned CEqObj::GetBaseName() const
{
    if (!IsSetID(m_DockingBaseID))
        return 0;
    return (unsigned)Universe::GetBase(m_DockingBaseID)->GetStridName();
}

// The hull, the equipment except shields, and the groups that are left.
// Retail: 0x062ab4c0
float CEqObj::GetTotalHitPts() const
{
    float total = GetHitPts();

    EquipTraverser trav(TotalHitPointsMask());
    for (CEquip const* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        total += eq->GetHitPoints();

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
            total += group->GetHitPoints();
    }
    return total;
}

// A lost group does not count.
// Retail: 0x062ab570
float CEqObj::GetTotalMaxHitPts() const
{
    float total = GetMaxHitPts();

    EquipTraverser trav(TotalHitPointsMask());
    for (CEquip const* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
        total += eq->GetMaxHitPoints();

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
            total = (float)(total + group->GetMaxHitPoints());
    }
    return total;
}

// Retail: 0x062ab620
float CEqObj::GetTotalRelativeHealth() const
{
    float hit = GetHitPts();
    float maximum = GetMaxHitPts();

    EquipTraverser trav(TotalHitPointsMask());
    for (CEquip const* eq = m_EquipManager.Traverse(trav); eq != nullptr; eq = m_EquipManager.Traverse(trav))
    {
        hit += eq->GetHitPoints();
        maximum += eq->GetMaxHitPoints();
    }

    ArchGrpTraverser groupTrav;
    for (ArchGroup const* group = m_ArchGroups.Traverse(groupTrav); group != nullptr;
         group = m_ArchGroups.Traverse(groupTrav))
    {
        if (group->GetState() != ArchGroup::STATE_KILLED && group->GetState() != ArchGroup::STATE_DESTROYED)
        {
            hit += group->GetHitPoints();
            maximum = (float)(maximum + group->GetMaxHitPoints());
        }
    }
    if (maximum < 0.0f || maximum == 0.0f)
        return 0.0f;
    return hit / maximum;
}

// Retail: 0x062ab720
bool CEqObj::GetSubObjHitPts(unsigned short subObjID, float& outHitPts) const
{
    outHitPts = 0.0f;
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip const* eq = m_EquipManager.FindByID(subObjID);
        if (eq != nullptr)
        {
            outHitPts = eq->GetHitPoints();
            return true;
        }
    }
    else if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup const* group = m_ArchGroups.FindByID(subObjID);
        if (group != nullptr)
        {
            outHitPts = group->GetHitPoints();
            return true;
        }
    }
    return false;
}

// Retail: 0x062ab7a0
bool CEqObj::SetSubObjHitPts(unsigned short subObjID, float hitPts)
{
    if (SubObjectID::IsEquipID(subObjID))
    {
        CEquip* eq = m_EquipManager.FindByID(subObjID);
        if (eq != nullptr)
        {
            eq->SetHitPoints(hitPts);
            return true;
        }
    }
    else if (SubObjectID::IsArchGroupID(subObjID))
    {
        ArchGroup* group = m_ArchGroups.FindByID(subObjID);
        if (group != nullptr)
        {
            group->SetHitPoints(hitPts);
            return true;
        }
    }
    return false;
}

// An instance that belongs to nothing else belongs to the root.
// Retail: 0x062ab940
unsigned short CEqObj::InstToSubobjID(long instance) const
{
    if (instance == m_EngineInstanceID)
        return SUBOBJ_ID_ROOT;

    unsigned short subObjID = m_EquipManager.InstToSubObjID(instance);
    if (subObjID != SUBOBJ_ID_NONE)
        return subObjID;
    subObjID = m_ArchGroups.InstToSubObjID(instance);
    if (subObjID != SUBOBJ_ID_NONE)
        return subObjID;
    return SUBOBJ_ID_ROOT;
}

// Retail: 0x062aad30
void CEqObj::FlushAnimations()
{
    for (DockAnimInfo& dockingPoint : m_DockingPoints)
    {
        if (dockingPoint.AnimChannel != NO_ANIM_SCRIPT)
        {
            AnimDB::Rem(dockingPoint.AnimChannel);
            DALib::g_Anim->DestroyScript(dockingPoint.AnimChannel);
        }
    }
    m_DockingPoints.clear();
}

namespace
{
    void PlayDockDoor(int channel, unsigned long flags, float startTime)
    {
        DALib::g_Anim->EvalPlayback(channel, flags, startTime, 1.0f, 0.0f, 1.0f, 1.0f, nullptr);
    }
}

// A door that already moves the right way since the last call is left alone. One that turns around
// keeps its AnimDB entry.
// Retail: 0x062aab50
void CEqObj::UpdateDockingAnimations(float /*dt*/)
{
    for (DockAnimInfo& entry : m_DockingPoints)
    {
        if (entry.AnimChannel == NO_ANIM_SCRIPT)
            continue;

        float const playbackTime = DALib::g_Anim->GetStoredDuration(entry.AnimChannel);
        float const scriptDuration = DALib::g_Anim->GetScriptDuration(entry.AnimChannel);

        if (entry.OpenRequested && playbackTime < scriptDuration)
        {
            if (playbackTime == 0.0f)
            {
                unsigned char opening = 1;
                Notify(INotify::DOCK_ANIM_STARTED, &opening);
                PlayDockDoor(entry.AnimChannel, 0, 0.0f);
                AnimDB::Add(entry.AnimChannel);
            }
            else if (playbackTime <= entry.PreviousPlaybackTime)
            {
                PlayDockDoor(entry.AnimChannel, 0, CHANNEL_TIME_RESUME);
            }
        }
        else if (!entry.OpenRequested && playbackTime > 0.0f)
        {
            if (playbackTime >= scriptDuration)
            {
                unsigned char opening = 0;
                Notify(INotify::DOCK_ANIM_STARTED, &opening);
                PlayDockDoor(entry.AnimChannel, PLAY_FLAG_REVERSE, CHANNEL_TIME_END);
                AnimDB::Add(entry.AnimChannel);
            }
            else if (playbackTime >= entry.PreviousPlaybackTime)
            {
                PlayDockDoor(entry.AnimChannel, PLAY_FLAG_REVERSE, CHANNEL_TIME_RESUME);
            }
        }

        entry.PreviousPlaybackTime = playbackTime;
    }
}

// All equipment hears of a lost group before the group detaches.
// Retail: 0x062abaa0
void CEqObj::DestroyEquipment(DamageList const& damage, bool allowSeparation)
{
    for (DamageEntry const& entry : damage.Entries)
    {
        if (entry.Fate == DamageEntry::SubObjFate::NONE)
            continue;

        if (SubObjectID::IsEquipID(entry.SubObjID))
        {
            CEquip* equip = m_EquipManager.FindByID(entry.SubObjID);
            if (equip == nullptr)
                continue;

            // The context is the sub-object id.
            if (damage.Cause == DamageCause::LOOT_DECAY)
                Notify((equip->GetType() == EQUIP_TYPE_CARGO ? INotify::CARGO_EXPIRED : INotify::EQUIP_EXPIRED),
                       reinterpret_cast<void*>((unsigned)entry.SubObjID));

            CAttachedEquip* attached = CAttachedEquip::Cast(equip);
            if (attached != nullptr)
            {
                if (entry.Fate == DamageEntry::SubObjFate::SEPARATED && !allowSeparation)
                {
                    attached->SetFate(DamageEntry::SubObjFate::DISAPPEAR);
                    equip->Destroy();
                    continue;
                }
                attached->SetFate(entry.Fate);
            }
            equip->Destroy();
        }
        else if (SubObjectID::IsArchGroupID(entry.SubObjID))
        {
            EquipTraverser walk;
            CEquip* item = m_EquipManager.Traverse(walk);
            while (item != nullptr)
            {
                item->NotifyArchGroupDestroyed(entry.SubObjID);
                item = m_EquipManager.Traverse(walk);
            }
        }
    }
}

// The equipment comes first: it still needs the instances of the groups.
// Retail: 0x062aba50
void CEqObj::DestroySubObjs(DamageList const& list, bool allowSeparation)
{
    DestroyEquipment(list, allowSeparation);
    m_ArchGroups.DestroyGroups(list);
}

// Retail: 0x062aa190
void CEqObj::Connect(IObjDB* objDB)
{
    CSimple::Connect(objDB);
    if (m_BehaviorMgr != nullptr)
        m_BehaviorMgr->ConnectObjectDB(GetObjectDatabase());
}

// Nothing for a database that is not connected.
// Retail: 0x062aa1c0
void CEqObj::Disconnect(IObjDB* objDB)
{
    if (GetObjectDatabase() == nullptr || GetObjectDatabase() != objDB)
        return;

    if (m_BehaviorMgr != nullptr)
        m_BehaviorMgr->ConnectObjectDB(nullptr);
    CSimple::Disconnect(objDB);

    // The results of the first scanner are from the old database.
    CEquip* eq = const_cast<CEquip*>(m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    if (eq != nullptr)
    {
        CEScanner* const scanner = static_cast<CEScanner*>(eq);
        scanner->EmptyResults();
    }
}

// Retail: 0x062a92a0
void CEqObj::Connect(INotify* notifyParam)
{
    m_Notify = notifyParam;
}

// There is only one listener, whatever notifyParam is.
void CEqObj::Disconnect(INotify* notifyParam)
{
    m_Notify = nullptr;
}

// Retail: 0x062a92c0
void CEqObj::Notify(INotify::Event eventParam, void* context)
{
    if (m_Notify != nullptr)
        m_Notify->Notify(eventParam, context);
}
