// The shield and its generators.
//
// Retail: Common.dll, Common\CEShield.cpp.

#include "Common/Equip.h"
#include "Common/EShield.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/WeaponModDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

// Constants local to this file.
namespace
{
    constexpr int NO_PHANTOM_INTRUDER_COUNT = -1;
} // namespace

// Retail: 0x0629cd30
CEShieldGenerator::CEShieldGenerator(CEqObj* ownerObj, unsigned short equipID,
                                     const Archetype::CShieldGeneratorArchetype* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD_GEN, ownerObj, equipID, archObj, missionFlag)
{
    m_LinkedShield = nullptr;
    m_LastUpdateTime = Timing::GetGlobalTime();
    CEquip::Activate(true);
}

// Retail: 0x0629cdb0
CEShieldGenerator::~CEShieldGenerator()
{
    CEShieldGenerator::Destroy();
}

// Retail: 0x0629ce20
bool CEShieldGenerator::IsFunctioning() const
{
    if (IsActive() && !IsDisabled() && !IsDestroyed() && m_LinkedShield != nullptr)
        return true;
    return false;
}

// A generator that lacks the power for its constant draw and the rebuild draw together takes
// nothing.
// Retail: 0x0629ce60
bool CEShieldGenerator::Update(float dt, unsigned flags)
{
    // The time since the last call replaces dt.
    (void)dt;
    float realDt = (float)(Timing::GetGlobalTime() - m_LastUpdateTime);
    m_LastUpdateTime = Timing::GetGlobalTime();

    if (IsFunctioning())
    {
        bool recharging = m_LinkedShield->GetRelativeHealth() < 1.0f;
        const Archetype::CShieldGeneratorArchetype* genArch = static_cast<const Archetype::CShieldGeneratorArchetype*>(m_Arch);
        double draw = (double)realDt * genArch->ConstantPowerDraw;
        if (recharging)
            draw += (double)realDt * genArch->RebuildPowerDraw;
        double power = m_Owner->GetPower();
        if (draw <= power)
        {
            m_Owner->SetPower((float)(power - draw));
            if (recharging)
            {
                float newHitPoints = (float)(
                    (double)realDt * genArch->RegenerationRate + m_LinkedShield->GetHitPoints());
                m_LinkedShield->SetHitPoints(newHitPoints);
            }
        }
    }
    return CAttachedEquip::Update(realDt, flags);
}

// Retail: 0x0629cf30
void CEShieldGenerator::Destroy()
{
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
    CExternalEquip::Destroy();
}

// Retail: 0x0629cf50
void CEShieldGenerator::LinkShield(CEShield* shield)
{
    m_LinkedShield = shield;
    shield->AddGen(this);
}

// Retail: 0x0629bc40
bool CEShieldGenerator::IsLinked() const
{
    return m_LinkedShield != nullptr;
}

// Retail: 0x0629cf70
void CEShieldGenerator::UnLinkShield()
{
    if (m_LinkedShield != nullptr)
    {
        m_LinkedShield->RemGen(this);
        m_LinkedShield = nullptr;
    }
}

CEShieldGenerator* __cdecl CEShieldGenerator::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SHIELD_GEN)
        return nullptr;
    return static_cast<CEShieldGenerator*>(equip);
}

const CEShieldGenerator* __cdecl CEShieldGenerator::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629bd70
CEShield::CEShield(CEqObj* ownerObj, unsigned short equipID, const Archetype::CShieldArchetype* archObj,
                   bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_SHIELD, ownerObj, equipID, archObj, missionFlag)
{
    m_Online = false;
    m_CurrentHitPoints = 0.0f;
    m_OfflineEndTime = 0.0;
    m_DominantGenArch = nullptr;
    m_OfflineThreshold = 0.0f;
    m_OfflineRebuildTime = 0.0f;
    m_MaxHitPoints = 0.0f;
    m_IntruderChecker = nullptr;

    // A shield disappears when it is disconnected.
    m_Fate = DamageEntry::SubObjFate::DISAPPEAR;

    Activate(true);
}

// Retail: 0x0629bf00
CEShield::~CEShield()
{
    Destroy();
}

// Retail: 0x0629c110
void CEShield::Destroy()
{
    for (CEShieldGenerator* gen : m_Gens)
        gen->SetLinkedShield(nullptr);
    m_Gens.clear();
    if (m_IntruderChecker != nullptr)
    {
        if (m_IntruderChecker->GetPhantom() != nullptr)
            PhySys::DestroyPhantom(m_IntruderChecker->GetPhantom());
        delete m_IntruderChecker;
        m_IntruderChecker = nullptr;
    }
    CExternalEquip::Destroy();
}

// The shield still recharges with a hull at 0, and Update brings it back once the hull is repaired.
bool CEShield::IsActive() const
{
    return CEquip::IsActive() && m_Owner->GetHitPts() != 0.0f;
}

// Retail: 0x0629ba10
bool CEShield::GetEquipDesc(EquipDesc& desc) const
{
    // A shield is not sent or saved: it follows from the generators.
    (void)desc;
    return false;
}

// Retail: 0x0629bfe0
bool CEShield::IsFunctioning() const
{
    return IsActive() && !IsDisabled() && !IsDestroyed() && m_Online;
}

// Retail: 0x0629ca50
bool CEShield::CanActivate() const
{
    if (Timing::GetGlobalTime() < m_OfflineEndTime)
        return false;
    if (GetRelativeHealth() <= m_OfflineThreshold)
        return false;
    if (m_IntruderChecker != nullptr && m_IntruderChecker->IntruderCount != 0)
        return false;
    return true;
}

// Retail: 0x0629cad0
bool CEShield::ActivateInternal(bool on)
{
    if (m_Online == on)
        return m_Online;

    if (GetAttachment() != nullptr)
    {
        GetAttachment()->EnableCollisions(on);
        if (m_IntruderChecker != nullptr)
            PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), !on);
        m_Online = on;
        Notify(INotify::SHIELD_ONLINE_STATE_CHANGED, &m_Online);
        return m_Online;
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
          "Tried to change change activation state on non-connected shield.");
    return m_Online;
}

// True also for a shield that is still offline.
// Retail: 0x0629c190
bool CEShield::Activate(bool on)
{
    CEquip::Activate(on);
    if (IsActive())
    {
        if (CanActivate())
            ActivateInternal(true);
        return true;
    }
    if (m_Online)
        ActivateInternal(false);
    return false;
}

// Retail: 0x0629c020
bool CEShield::Update(float dt, unsigned flags)
{
    // The hull of the owner fell to 0 while the shield was online. Without this, the collision
    // hull of the shield would still take hits.
    if (m_Online && !IsActive())
        ActivateInternal(false);

    if (!IsFunctioning() && IsActive() && CanActivate())
    {
        Notify(INotify::SHIELD_CAN_REACTIVATE, nullptr);
        ActivateInternal(true);
    }
    return CAttachedEquip::Update(dt, flags);
}

// Retail: 0x0629c2d0
void CEShield::SetHitPoints(float hit)
{
    if (m_MaxHitPoints < hit)
        hit = m_MaxHitPoints;
    m_CurrentHitPoints = hit;

    if (IsFunctioning())
    {
        if (GetRelativeHealth() <= m_OfflineThreshold)
        {
            Notify(INotify::SHIELD_WENT_OFFLINE, nullptr);
            m_OfflineEndTime = Timing::GetGlobalTime() + m_OfflineRebuildTime;
            ActivateInternal(false);
        }
    }
    else if (IsActive() && CanActivate())
    {
        Notify(INotify::SHIELD_CAN_REACTIVATE, nullptr);
        ActivateInternal(true);
    }
}

// Retail: 0x0629ba30
float CEShield::GetHitPoints() const
{
    return m_CurrentHitPoints;
}

// The physics needs to know that this part is a shield. Its radius becomes the extent of the
// instance.
// Retail: 0x0629c470
bool CEShield::Connect(const char* hpName)
{
    if (!CAttachedEquip::Connect(hpName))
        return false;

    CObject* physicsOwner = GetAttachment()->GetPhysicsOwner();
    physicsOwner->FlagPartAsShield(physicsOwner->InstToPart(GetAttachment()->GetRootIndex()));
    GetAttachment()->EnableCollisions(m_Online);

    if (m_IntruderChecker != nullptr)
    {
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), !m_Online);
    }

    const long root = GetAttachment()->GetRootIndex();
    const CObject* radiusOwner = GetAttachment()->GetPhysicsOwner();
    Vector worldCenter;
    const float radius = radiusOwner->GetPhysicalRadiusR(worldCenter);
    const Transform* instXform = DALib::g_Engine->GetInstanceTransform(root);
    Vector localCenter = InverseTransformPoint(*instXform, worldCenter);
    DALib::g_Engine->SetInstanceExtent(root, INSTANCE_EXTENT_SELF, radius, &localCenter);

    return true;
}

// Retail: 0x0629c5a0
void CEShield::Disconnect()
{
    DestroyIntruderChecker();
    CAttachedEquip::Disconnect();
}

// Retail: 0x0629c950
void CEShield::AttachIntruderChecker()
{
    if (m_IntruderChecker != nullptr)
    {
        m_IntruderChecker->Attach(this);
        PhySys::SetCollisionStatePhantom(m_IntruderChecker->GetPhantom(), !m_Online);
    }
}

// Retail: 0x0629c980
void CEShield::DestroyIntruderChecker()
{
    CEShieldIntruderChecker* checker = m_IntruderChecker;
    if (checker != nullptr)
    {
        checker->IntruderCount = NO_PHANTOM_INTRUDER_COUNT;
        PhySys::DestroyPhantom(checker->GetPhantom());
        checker->SetPhantom(nullptr);
    }
}

// Retail: 0x0629cd10
void CEShieldIntruderChecker::Added(CObject* obj)
{
    (void)obj;
    ++IntruderCount;
}

// Retail: 0x0629cd20
void CEShieldIntruderChecker::Deleted(CObject* obj)
{
    (void)obj;
    --IntruderCount;
}

// Retail: 0x0629cb70
void CEShieldIntruderChecker::Attach(const CEShield* shield)
{
    if (m_Phantom != nullptr)
    {
        IntruderCount = NO_PHANTOM_INTRUDER_COUNT;
        PhySys::DestroyPhantom(m_Phantom);
        m_Phantom = nullptr;
    }
    if (shield == nullptr)
        return;
    CObject* body = shield->GetPhysicsOwner();
    if (body == nullptr)
        return;

    PhySys::PhantomParms parms;
    parms.PhysicalUnmoveable = 0;
    parms.Position = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(parms.Orientation);
    const char* group = PhySys::GetCollisionGroup(body);
    unsigned byte = 0;
    do
    {
        parms.Name[byte] = group[byte];
    } while (group[byte++] != '\0');
    parms.SystemID = body->PhysicsSystemID;
    shield->GetConnectionPosition(&parms.Position, &parms.Orientation);
    parms.Listener = this;
    parms.ResolveCompoundMindists = 1;

    NameKey name;
    DALib::g_Engine->GetInstanceName(&name, shield->GetRootIndex());
    const PhyArch::Part* part = shield->EquipArch()->GetPhyPart(name.CRC);
    if (part != nullptr)
    {
        PhySys::CreatePhantom(parms, *part, m_Phantom);
        PhySys::AttachPhantom(body, m_Phantom);
        IntruderCount = 0;
        return;
    }
    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: Couldn't find shield geometry for shield intruder-checker: %s.",
          __FILE__, __LINE__, body->GetArchetype()->Nickname.GetLogString());
}

// Retail: 0x0629caa0
void CEShield::ShieldBatteryBoost(float amount)
{
    if (m_MaxHitPoints > 0.0f)
    {
        m_OfflineEndTime = 0.0;
        SetHitPoints(amount);
    }
}

// The longest rebuild time and the average threshold count.
// Retail: 0x0629c5e0
void CEShield::AddGen(CEShieldGenerator* gen)
{
    Archetype::CShieldGeneratorArchetype* genArch = static_cast<Archetype::CShieldGeneratorArchetype*>(gen->GetArch());

    if (m_DominantGenArch == nullptr || m_DominantGenArch->Toughness < genArch->Toughness)
        m_DominantGenArch = genArch;

    // The average is rounded to float once.
    const int existingCount = (int)m_Gens.size();
    m_OfflineThreshold = (float)(((double)existingCount * (double)m_OfflineThreshold +
                                (double)genArch->OfflineThreshold) /
                               (double)(existingCount + 1));
    if (m_OfflineRebuildTime < genArch->OfflineRebuildTime)
        m_OfflineRebuildTime = genArch->OfflineRebuildTime;
    m_MaxHitPoints = genArch->MaxCapacity + m_MaxHitPoints;

    SetHitPoints(GetHitPoints() + genArch->MaxCapacity);

    m_Gens.push_back(gen);

    // The new capacity can bring the shield back.
    Update(0.0f, 0);
}

// Everything is calculated again from the generators that are left.
// Retail: 0x0629c820
void CEShield::RemGen(const CEShieldGenerator* gen)
{
    const Archetype::CShieldGeneratorArchetype* oldDominantGenArch = m_DominantGenArch;

    m_DominantGenArch = nullptr;
    m_OfflineThreshold = 0.0f;
    m_OfflineRebuildTime = 0.0f;
    m_MaxHitPoints = 0.0f;

    for (std::vector<CEShieldGenerator*>::iterator it = m_Gens.begin(); it != m_Gens.end(); )
    {
        if (*it == gen)
        {
            it = m_Gens.erase(it);
            continue;
        }

        Archetype::CShieldGeneratorArchetype* remArch = static_cast<Archetype::CShieldGeneratorArchetype*>((*it)->GetArch());
        if (m_DominantGenArch == nullptr || m_DominantGenArch->Toughness < remArch->Toughness)
            m_DominantGenArch = remArch;
        m_OfflineThreshold = remArch->OfflineThreshold + m_OfflineThreshold;  // a sum so far
        if (m_OfflineRebuildTime < remArch->OfflineRebuildTime)
            m_OfflineRebuildTime = remArch->OfflineRebuildTime;
        m_MaxHitPoints = remArch->MaxCapacity + m_MaxHitPoints;
        ++it;
    }

    if (m_DominantGenArch != nullptr && m_DominantGenArch->Nickname.ID != oldDominantGenArch->Nickname.ID)
    {
        Notify(INotify::SHIELD_GENERATOR_SET_CHANGED, nullptr);
    }

    const unsigned remainingCount = (unsigned)m_Gens.size();
    if (remainingCount != 0)
        m_OfflineThreshold = (float)((double)m_OfflineThreshold / (double)remainingCount);

    if (m_MaxHitPoints == 0.0f)
        SetHitPoints(0.0f);

    Update(0.0f, 0);
}

CEShield* __cdecl CEShield::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_SHIELD)
        return nullptr;
    return static_cast<CEShield*>(equip);
}

const CEShield* __cdecl CEShield::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629ba20
float CEShield::GetMaxHitPoints() const
{
    return m_MaxHitPoints;
}

// Retail: 0x0629ba40
float CEShield::GetOfflineThreshold() const
{
    return m_OfflineThreshold;
}

// Retail: 0x0629ba50
float CEShield::GetOfflineRebuildTime() const
{
    return m_OfflineRebuildTime;
}

// Retail: 0x0629ba60
const Archetype::CShieldGeneratorArchetype* CEShield::ShieldGenArch() const
{
    return m_DominantGenArch;
}

// Retail: 0x0629c9b0
double CEShield::GetWeaponModifier(const IDString& weaponType) const
{
    float sum = 0.0f;
    const unsigned count = (unsigned)m_Gens.size();
    for (const CEShieldGenerator* gen : m_Gens)
    {
        const Archetype::CShieldGeneratorArchetype* genArch = gen->ShieldGenArch();
        sum = WeaponModDBGetShieldMod(weaponType.ID, genArch->ShieldType.ID) + sum;
    }
    if (count == 0)
        return 1.0f;
    return (double)sum / (double)count;
}

// Retail: 0x0629fb90
const Archetype::CShieldGeneratorArchetype* CEShieldGenerator::ShieldGenArch() const
{
    return static_cast<const Archetype::CShieldGeneratorArchetype*>(m_Arch);
}

// Retail: 0x0629fb90
const Archetype::CShieldArchetype* CEShield::ShieldArch() const
{
    return static_cast<const Archetype::CShieldArchetype*>(m_Arch);
}

// Retail: 0x0629ba00
bool CEShield::IsLootable() const
{
    return false;
}

// Retail: 0x062ed730
void CEShield::SetFate(DamageEntry::SubObjFate fateValue)
{
    (void)fateValue;
}
