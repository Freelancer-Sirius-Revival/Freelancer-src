// The fuses of the server and their actions. See ServerFuse.h.
//
// Retail: Server.dll, classes ServerFuse, ServerFuseDB and the ServerFuseAction subclasses.

#include "ServerFuse.h"
#include "ServerFileNames.h"

#include "Common/INIReader.h"
#include "Common/Equip.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "Server/IServerTypes.h"
#include "X86Math/X86Math.h"
#include "DACOM/DACOM.h"

#include <cstdlib>
#include <cstring>

// Constants and helpers local to this file.
namespace
{

// The group or hardpoint name for a random choice.
constexpr char const* RANDOM_NAME = "random";

// sourceID causes the damage; if it is a ship of a player in the same system, that player gets
// the credit.
void InitFuseDamageList(DamageList& damage, CSrvEqObj const* owner, WorldObjectID sourceID)
{
    GameClientID inflictorOwner = NO_CLIENT_ID;
    damage.Cause = DamageCause::FUSE;
    damage.InflictorID = sourceID;
    if (owner != nullptr && owner->GetOwnerSystem() != nullptr)
    {
        CSrvGameObject const* source = owner->GetOwnerSystem()->FindObject(sourceID, OBJ_SHIP_MASK);
        if (source != nullptr)
            inflictorOwner = source->Csimple()->GetOwnerPlayer();
    }
    damage.InflictorOwner = inflictorOwner;
}

float RandomBetween(int roll, float low, float high)
{
    double const scaled = (double)roll * RAND_SCALE_DOUBLE;
    return (float)(scaled * ((double)high - (double)low) +
                              (double)low);
}

// "absolute" damage cannot kill. The case of the word matters here.
bool ReadCanKill(INIReader& reader)
{
    FixedString<32> damageType;
    damageType = reader.GetValueString();
    return !(damageType == "absolute");
}
} // namespace

CServerFuse::CServerFuse(IDString const& nickname, float lifetime)
    : CFuse(nickname, lifetime)
    , m_HasDestroyRoot(false)
{
}

// Retail: 0x06cec7c0
CServerFuse::~CServerFuse()
{
}
// Stops at the header of the next [fuse].
// Retail: 0x06cfc650
bool CServerFuse::Read(INIReader& reader)
{
    if (!ReadFuseValues(reader))
        return false;
    if (!reader.ReadHeader())
        return true;

    for (;;)
    {
        CServerFuseAction* action = nullptr;
        if (reader.IsHeader("ignite_fuse"))
        {
            action = new CIgniteFuseAction();
        }
        else if (reader.IsHeader("destroy_root"))
        {
            m_HasDestroyRoot = true;
            action = new CDestroyRootAction();
        }
        else if (reader.IsHeader("damage_root"))
        {
            action = new CDamageRootAction();
        }
        else if (reader.IsHeader("destroy_group"))
        {
            action = new CDestroyGroupAction();
        }
        else if (reader.IsHeader("damage_group"))
        {
            action = new CDamageGroupAction();
        }
        else if (reader.IsHeader("destroy_hp_attachment"))
        {
            action = new CDestroyHardpointAttachmentAction();
        }
        else if (reader.IsHeader("damage_hp_attachment"))
        {
            action = new CDamageHardpointAttachmentAction();
        }
        else if (reader.IsHeader("impulse"))
        {
            action = new CImpulseAction();
        }
        else if (reader.IsHeader("tumble"))
        {
            action = new CTumbleAction();
        }
        else if (reader.IsHeader("make_invincible"))
        {
            action = new CMakeInvincibleAction();
        }
        else if (reader.IsHeader("dump_cargo"))
        {
            action = new CDumpCargoAction();
        }
        else if (reader.IsHeader("fuse"))
        {
            return true;
        }

        if (action != nullptr)
        {
            // An action that cannot be read is left out; the client ends the fuse instead.
            if (action->Read(reader))
            {
                m_Actions.insert(std::multimap<float, CFuseAction*>::value_type(
                    action->GetTriggerTime(), action));
                if (action->ShouldRandomize())
                    m_NeedsRandomize = true;
            }
            else
            {
                delete action;
            }
        }

        if (!reader.ReadHeader())
            return true;
    }
}

// Retail: 0x06cfd1e0
void CServerFuse::SetOwner(CSrvEqObj* newOwner)
{
    for (auto const& [time, action] : m_Actions)
        static_cast<CServerFuseAction*>(action)->SetOwner(newOwner);
}

CServerFuseAction::CServerFuseAction()
    : m_Owner(nullptr)
{
}

CServerFuseAction::CServerFuseAction(CServerFuseAction const& other)
    : m_Owner(nullptr)
{
    CFuseAction::CopyArchProperties(other);
}

// Retail: 0x06cfd1b0
CServerFuseAction::~CServerFuseAction()
{
}

CIgniteFuseAction::CIgniteFuseAction()
    : m_FuseT(0.0f)
{
    m_FuseID.Clear();
}

// Retail: 0x06cfcea0
CFuseAction* CIgniteFuseAction::Clone() const
{
    return new CIgniteFuseAction(*this);
}

// Retail: 0x06cfefd0
bool CIgniteFuseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("fuse"))
            m_FuseID.ID = CreateID(reader.GetValueString());
        else if (reader.IsValue("fuse_t"))
            m_FuseT = (float)reader.GetValueFloat(0);
    }
    return true;
}

// Retail: 0x06cff050
void CIgniteFuseAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        GetOwner()->LightFuse(sourceID, m_FuseID, subObjID, m_FuseT, FUSE_KEEP_LIFETIME);
    CFuseAction::Trigger(sourceID, subObjID);
}

// The fuse can be lit again afterwards.
// Retail: 0x06cff0e0
void CIgniteFuseAction::UnTrigger(unsigned short subObjID)
{
    CFuseAction::UnTrigger(subObjID);
    m_Triggered = false;
    GetOwner()->UnlightFuse(m_FuseID, subObjID, m_FuseT);
}

CDestroyRootAction::CDestroyRootAction()
{
}

// Retail: 0x06cfcb30
CFuseAction* CDestroyRootAction::Clone() const
{
    return new CDestroyRootAction(*this);
}

// Retail: 0x06cfe040
bool CDestroyRootAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
        ReadFuseActionValue(reader);
    return true;
}

// Retail: 0x06cfe070
void CDestroyRootAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        GetOwner()->Destroy(DESTROY_FUSE, sourceID);
    CFuseAction::Trigger(sourceID, subObjID);
}

CDamageRootAction::CDamageRootAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
}

// Retail: 0x06cfcb90
CFuseAction* CDamageRootAction::Clone() const
{
    return new CDamageRootAction(*this);
}

// Retail: 0x06cfe0f0
bool CDamageRootAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("damage_type"))
        {
            // Without regard to case, unlike ReadCanKill.
            if (_stricmp(reader.GetValueString(), "absolute") == 0)
                m_CanKill = false;
            else
                m_CanKill = true;
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// Retail: 0x06cfe180
void CDamageRootAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictHullDamage((float)m_Hitpoints, m_CanKill, damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CDestroyGroupAction::CDestroyGroupAction()
    : m_Fate(DamageEntry::SubObjFate::NONE)
{
    m_GroupName.Clear();
}

// Retail: 0x06cfcc00
CFuseAction* CDestroyGroupAction::Clone() const
{
    return new CDestroyGroupAction(*this);
}

// Retail: 0x06cfe370
bool CDestroyGroupAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("group_name"))
        {
            m_GroupName.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("fate"))
        {
            // Other words leave m_Fate unchanged.
            FixedString<32> fateName;
            fateName = reader.GetValueString();
            if (fateName == "debris")
                m_Fate = DamageEntry::SubObjFate::SEPARATED;
            else if (fateName == "disappear")
                m_Fate = DamageEntry::SubObjFate::DISAPPEAR;
        }
    }
    return true;
}

void CDestroyGroupAction::PickLivingGroup()
{
    ArchGroupManager const& groups = GetOwner()->Ceqobj()->GetArchGroups();
    int const living = groups.NumLiving();
    if (living <= 0)
    {
        m_GroupName.Clear();
        return;
    }

    int const target = (rand() * living) / (RAND_MAX + 1);
    int index = 0;
    ArchGrpTraverser walk;
    while (ArchGroup const* group = groups.Traverse(walk))
    {
        if (!group->IsDead())
        {
            if (index == target)
            {
                m_GroupName = group->Name();
                break;
            }
            ++index;
        }
    }
}

// "random" is replaced by the name of a living group for good.
// Retail: 0x06cfe490
void CDestroyGroupAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        if (_stricmp(m_GroupName.Value, RANDOM_NAME) == 0)
            PickLivingGroup();

        if (m_GroupName.Value[0] != '\0')
        {
            DamageList damage;
            InitFuseDamageList(damage, GetOwner(), sourceID);
            GetOwner()->DestroyGroupByName(m_GroupName.Value, m_Fate, damage);
            GetOwner()->ApplyDamageList(damage);
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CDamageGroupAction::CDamageGroupAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
    m_GroupName.Clear();
}

// Retail: 0x06cfcca0
CFuseAction* CDamageGroupAction::Clone() const
{
    return new CDamageGroupAction(*this);
}

// Retail: 0x06cfe6c0
bool CDamageGroupAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("group_name"))
        {
            m_GroupName.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("damage_type"))
        {
            m_CanKill = ReadCanKill(reader);
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// "random" has no meaning here.
// Retail: 0x06cfe7d0
void CDamageGroupAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictGroupDamage(m_GroupName.Value, (float)m_Hitpoints, m_CanKill,
                                    damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CDestroyHardpointAttachmentAction::CDestroyHardpointAttachmentAction()
    : m_Fate(DamageEntry::SubObjFate::NONE)
{
    m_Hardpoint.Clear();
}

// Retail: 0x06cfcd50
CFuseAction* CDestroyHardpointAttachmentAction::Clone() const
{
    return new CDestroyHardpointAttachmentAction(*this);
}

// Retail: 0x06cfe9a0
bool CDestroyHardpointAttachmentAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("fate"))
        {
            // Other words leave m_Fate unchanged.
            FixedString<32> fateName;
            fateName = reader.GetValueString();
            if (fateName == "debris")
                m_Fate = DamageEntry::SubObjFate::SEPARATED;
            else if (fateName == "disappear")
                m_Fate = DamageEntry::SubObjFate::DISAPPEAR;
            else if (fateName == "loot")
                m_Fate = DamageEntry::SubObjFate::FUSE_LOOT;
        }
    }
    return true;
}

// "random" is replaced by the hardpoint of an intact item for good.
// Retail: 0x06cfeae0
void CDestroyHardpointAttachmentAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        if (_stricmp(m_Hardpoint.Value, RANDOM_NAME) == 0)
        {
            EquipManager& equips = GetOwner()->Ceqobj()->GetEquipManager();
            int count = 0;
            EquipTraverser walk(EQUIP_MASK_ATTACHED);
            while (CEquip const* const equip = equips.Traverse(walk))
            {
                if (!equip->IsDestroyed())
                    ++count;
            }

            if (count != 0)
            {
                int const target = (rand() * count) / (RAND_MAX + 1);
                int index = 0;
                walk.Restart();
                while (CEquip* const equip = equips.Traverse(walk))
                {
                    if (equip->IsDestroyed())
                        continue;
                    if (index == target)
                    {
                        // these are all external equipment
                        m_Hardpoint = static_cast<CExternalEquip*>(equip)->GetParentHPName();
                        break;
                    }
                    ++index;
                }
            }
            else
            {
                m_Hardpoint.Clear();
            }
        }

        if (m_Hardpoint.Value[0] != '\0')
        {
            DamageList damage;
            InitFuseDamageList(damage, GetOwner(), sourceID);
            GetOwner()->DestroyEquipByHardpoint(m_Hardpoint.Value, m_Fate, damage);
            GetOwner()->ApplyDamageList(damage);
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CDamageHardpointAttachmentAction::CDamageHardpointAttachmentAction()
    : m_Hitpoints(0)
    , m_CanKill(true)
{
    m_Hardpoint.Clear();
}

// Retail: 0x06cfcdf0
CFuseAction* CDamageHardpointAttachmentAction::Clone() const
{
    return new CDamageHardpointAttachmentAction(*this);
}

// Retail: 0x06cfed40
bool CDamageHardpointAttachmentAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("damage_type"))
        {
            m_CanKill = ReadCanKill(reader);
        }
        else if (reader.IsValue("hitpoints"))
        {
            m_Hitpoints = reader.GetValueInt(0);
        }
    }
    return true;
}

// "random" has no meaning here.
// Retail: 0x06cfee50
void CDamageHardpointAttachmentAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->InflictEquipDamage(m_Hardpoint.Value, (float)m_Hitpoints, m_CanKill,
                                    damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CImpulseAction::CImpulseAction()
    : m_Force(0.0f)
    , m_Radius(0.0f)
    , m_Damage(0.0f)
{
    m_Hardpoint.Clear();
    m_PosOffset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06cfcf60
CFuseAction* CImpulseAction::Clone() const
{
    return new CImpulseAction(*this);
}

// Retail: 0x06cff170
bool CImpulseAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("hardpoint"))
        {
            m_Hardpoint.Value = StringAlloc(reader.GetValueString(), false);
        }
        else if (reader.IsValue("force"))
        {
            m_Force = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("radius"))
        {
            m_Radius = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("damage"))
        {
            m_Damage = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("pos_offset"))
        {
            m_PosOffset = reader.GetVector();
        }
    }
    return true;
}

// An explosion at the hardpoint. The owner is the attacker.
// Retail: 0x06cff290
void CImpulseAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        WorldObjectID ownerID = GetOwner()->GetID();
        CSrvGameObject* found = nullptr;
        CStarSystem* system = nullptr;
        if (Server_FindObject(ownerID, found, system) && system != nullptr)
        {
            long hpHandle = INVALID_INSTANCE_INDEX;
            HardpointInfo hpInfo;
            if (FindHardpointPS(GetOwner()->GetIndex(), m_Hardpoint.Value, hpHandle, hpInfo))
            {
                HardpointToWorld(GetOwner()->GetIndex(), hpInfo);

                Vector const offset = InverseRotateVector(hpInfo.Orient, m_PosOffset);

                Vector blastPos;
                blastPos.x = (float)((double)offset.x + hpInfo.Position.x);
                blastPos.y = (float)((double)offset.y + hpInfo.Position.y);
                blastPos.z = (float)((double)offset.z + hpInfo.Position.z);

                Archetype::Explosion blast(IDString{CreateID("FuseImpulse")});
                blast.Radius = m_Radius;
                blast.Impulse = m_Force;
                blast.HullDamage = m_Damage;

                ExplosionDamageEvent event;
                event.SkipCollisionGroup = nullptr;
                WorldObjectID const blastOwnerID = GetOwner()->GetID();
                event.ExplodingObjID = blastOwnerID;
                event.InflictorID = blastOwnerID;
                event.Position = blastPos;
                event.Cause = DamageCause::FUSE;
                event.ExplosionArch = &blast;

                system->Explode(event);
            }
        }
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CTumbleAction::CTumbleAction()
    : m_AngDragScale(1.0f)
    , m_ThrottleLow(0.0f)
    , m_ThrottleHigh(0.0f)
    , m_EngineKill(false)
{
    m_TurnThrottleLow = {0.0f, 0.0f, 0.0f};
    m_TurnThrottleHigh = {1.0f, 1.0f, 1.0f};
}

// Retail: 0x06cfd010
CFuseAction* CTumbleAction::Clone() const
{
    return new CTumbleAction(*this);
}

// Retail: 0x06cff5a0
bool CTumbleAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("ang_drag_scale"))
        {
            m_AngDragScale = (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("turn_throttle_x"))
        {
            m_TurnThrottleLow.x = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.x = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("turn_throttle_y"))
        {
            m_TurnThrottleLow.y = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.y = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("turn_throttle_z"))
        {
            m_TurnThrottleLow.z = (float)reader.GetValueFloat(0);
            m_TurnThrottleHigh.z = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("throttle"))
        {
            m_ThrottleLow = (float)reader.GetValueFloat(0);
            m_ThrottleHigh = (float)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("engine_kill"))
        {
            m_EngineKill = reader.GetValueBool(0);
        }
    }
    return true;
}

void CTumbleAction::TumbleShip()
{
    if (GetOwner()->Csimple()->GetOwnerPlayer() != NO_CLIENT_ID)
        return;

    CObject const* object = GetOwner()->Cobj();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        return;

    // ships with an AI
    CEqObj const* equippedObject = GetOwner()->Ceqobj();
    if (equippedObject->GetBehaviorInterface() != nullptr)
        return;

    CShip* ship = static_cast<CShip*>(GetOwner()->Cobj());
    ship->SetAngularDragFactor(m_AngDragScale);

    Vector axis;
    axis.x = RandomBetween(rand(), m_TurnThrottleLow.x, m_TurnThrottleHigh.x);
    axis.y = RandomBetween(rand(), m_TurnThrottleLow.y, m_TurnThrottleHigh.y);
    axis.z = RandomBetween(rand(), m_TurnThrottleLow.z, m_TurnThrottleHigh.z);

    // in world space
    Transform const& ownerXform = GetOwner()->GetTransform();
    Vector const rotated = RotateVector(ownerXform.rotation, axis);

    static_cast<IObjAffect*>(GetOwner())->SetAxisThrottle(rotated);

    float const throttle = RandomBetween(rand(), m_ThrottleLow, m_ThrottleHigh);
    static_cast<IObjAffect*>(GetOwner())->SetThrottle(throttle);

    if (m_EngineKill)
    {
        CEquip const* const engine = equippedObject->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE);
        if (engine == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Ship 0x%08x (archetype 0x%08x) has no engine "
                  "for the engine_kill of its tumble fuse action; no engine is "
                  "deactivated\n",
                  __FILE__, __LINE__, (unsigned int)GetOwner()->GetID(),
                  (unsigned int)equippedObject->GetArchetype()->GetID());
        }
        else
        {
            unsigned short const engineID = engine->GetID();
            static_cast<IObjAffect*>(GetOwner())->ToggleItem(&engineID, false, NO_CLIENT_ID);
        }
    }
}

// Only for ships without a player and without an AI.
// Retail: 0x06cff6c0
void CTumbleAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
        TumbleShip();
    CFuseAction::Trigger(sourceID, subObjID);
}

CMakeInvincibleAction::CMakeInvincibleAction()
    : m_TurnOn(true)
{
}

// Retail: 0x06cfd0a0
CFuseAction* CMakeInvincibleAction::Clone() const
{
    return new CMakeInvincibleAction(*this);
}

// Retail: 0x06cff970
bool CMakeInvincibleAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("turn_on"))
            m_TurnOn = reader.GetValueBool(0);
    }
    return true;
}

// Retail: 0x06cff9d0
void CMakeInvincibleAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        Invincibility command;
        command.Type = INVINCIBILITY_FUSE;
        command.Protect = m_TurnOn;
        command.FromPlayers = m_TurnOn;
        command.MaxHPLoss = m_TurnOn ? 0.0f : 1.0f;
        GetOwner()->SetInvincible(command);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

CDumpCargoAction::CDumpCargoAction()
{
    m_OriginHardpoint.Clear();
}

// Retail: 0x06cfd110
CFuseAction* CDumpCargoAction::Clone() const
{
    return new CDumpCargoAction(*this);
}

// Retail: 0x06cffaa0
bool CDumpCargoAction::Read(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (ReadFuseActionValue(reader))
            continue;
        if (reader.IsValue("origin_hardpoint"))
            m_OriginHardpoint.Value = StringAlloc(reader.GetValueString(0), false);
    }
    return true;
}

// Retail: 0x06cffb10
void CDumpCargoAction::Trigger(WorldObjectID sourceID, unsigned short subObjID)
{
    if (!IsTriggered())
    {
        DamageList damage;
        InitFuseDamageList(damage, GetOwner(), sourceID);
        GetOwner()->DumpCargo(m_OriginHardpoint.Value, damage);
        GetOwner()->ApplyDamageList(damage);
    }
    CFuseAction::Trigger(sourceID, subObjID);
}

std::map<unsigned, CServerFuse*> ServerFuseDB::s_Fuses;

// Retail: 0x06cfd390
std::map<unsigned, CServerFuse*>& ServerFuseDB::Get()
{
    return s_Fuses;
}

// Retail: 0x06cfd3a0
void ServerFuseDB::Clear()
{
    for (auto const& [fuseID, fuse] : s_Fuses)
    {
        delete fuse;
    }
    s_Fuses.clear();
}

// Helpers local to this file.
namespace
{
    void CheckFuseNames(Archetype::CEqObjArchetype const& arch, char const* sectionName,
                        std::vector<Archetype::GroupFuse> const& names)
    {
        for (Archetype::GroupFuse const& name : names)
        {
            if (ServerFuseDB::Get().count(name.Fuse.ID) != 0)
                continue;
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: [%s] %s names fuse %s, which does not exist; the line has no "
                    "effect\n",
                    __FILE__, __LINE__, sectionName, arch.Nickname.GetLogString(), name.Fuse.GetLogString());
        }
    }

    // Logs the fuse lines of ships and solars that name an unknown fuse.
    struct FuseNameChecker : Archetype::CArchEnumeratorArchetype
    {
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            Archetype::CEqObjArchetype const& arch = *static_cast<Archetype::CEqObjArchetype const*>(record);
            char const* const sectionName =
                arch.GetClassType() == Archetype::A_CLASS_SHIP ? "Ship" : "Solar";
            CheckFuseNames(arch, sectionName, arch.Fuses);
            Archetype::CollisionGroup const* group = nullptr;
            while (arch.TraverseGroups(group))
                CheckFuseNames(arch, sectionName, group->Fuses);
            return true;
        }
    };
} // namespace

// Retail: 0x06cfd4b0
void ServerFuseDB::LoadAll()
{
    for (FixedString<260> const& iniFile : s_FuseINIFiles)
        LoadFile(iniFile.Data);

    // The archetypes stay the same when the server starts again.
    static bool s_FuseNamesChecked = false;
    if (s_FuseNamesChecked)
        return;
    s_FuseNamesChecked = true;
    FuseNameChecker checker;
    Archetype::EnumShips(&checker);
    Archetype::EnumSolars(&checker);
}

// The first fuse of a nickname is used.
// Retail: 0x06cfd4e0
void ServerFuseDB::LoadFile(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
        return;
    reader.WarnUnknownNames(FUSE_NAMES);
    reader.ReadHeader();
    while (!reader.IsEnd())
    {
        if (reader.IsHeader("fuse"))
        {
            CServerFuse* newFuse = new CServerFuse();
            if (!newFuse->Read(reader))
            {
                delete newFuse;
            }
            else if (!s_Fuses.insert(std::map<unsigned, CServerFuse*>::value_type(newFuse->Name().ID, newFuse)).second)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: %s: fuse 0x%08x is defined a second time; the first "
                      "definition is used\n",
                      __FILE__, __LINE__, path, newFuse->Name().ID);
                delete newFuse;
            }
        }
        else
        {
            reader.ReadHeader();
        }
    }
}
