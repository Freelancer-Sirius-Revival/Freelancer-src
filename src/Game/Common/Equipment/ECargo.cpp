// CECargo: a stack of cargo.
//
// Retail: Common.dll, Common\CECargo.cpp.

#include "Common/Equip.h"
#include "Common/EqObj.h"
#include "Common/EquipmentArchetype.h"
#include "Common/UtilityEquip.h"
#include "DACOM/CallDacomStricmp.h"
#include "DACOM/DACOM.h"

CECargo::CECargo(CEqObj* ownerObj, unsigned short equipID, const Archetype::CEquipmentArchetype* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_CARGO, ownerObj, equipID, archObj, missionFlag)
{
    m_CargoPod = nullptr;
    m_HitPts = 0.0f;
    m_Count = 0;
    CEquip::Activate(false);
}

// Retail: 0x062954b0
CECargo::~CECargo()
{
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

// Retail: 0x062957e0
bool CECargo::IsDestroyed() const
{
    if (m_Count != 0)
        return CEquip::IsDestroyed();
    return true;
}

// Retail: 0x062957f0
void CECargo::Destroy()
{
    if (m_CargoPod != nullptr)
        m_CargoPod->EmptyPod();
    CEquip::Destroy();
}

// A hardpoint other than the bay names the cargo pod that holds the stack.
// Retail: 0x06295510
void CECargo::Init(float healthFrac, unsigned stackCount, const CacheString& hardpoint)
{
    m_HitPts = GetMaxHitPoints() * healthFrac;
    m_Count = stackCount;

    const char* hp = hardpoint.Value;
    if (hp[0] == '\0')
        return;
    if (CallDacomStricmp(hp, EquipDesc::CARGO_BAY_HP_NAME.Value) == 0)
        return;

    EquipTraverser walk(EQUIP_TYPE_CARGO_POD);
    while (CECargoPod* const pod = CECargoPod::Cast(m_Owner->GetEquipManager().Traverse(walk)))
    {
        if (pod->IsConnected() && CallDacomStricmp(pod->GetParentHPName().Value, hp) == 0)
        {
            m_CargoPod = pod;
            pod->FillPod(this);
            break;
        }
    }

    if (m_CargoPod != nullptr)
        return;

    g_Fdump(FDUMP_ERROR,
          "%s(%d) : *** ERROR: %s cannot find a cargo pod attached to hardpoint %s for %s.",
          __FILE__, __LINE__, IdentifyEquipment(), hp,
          m_Owner->GetArchetype()->Nickname.GetLogString());
}

// Two damaged units with less than full health together become one.
// Retail: 0x06295630
void CECargo::AddToStack(unsigned amount, float healthFrac)
{
    // A health of NaN counts as full.
    if (!(GetRelativeHealth() < 1.0))
    {
        m_Count += amount;
    }
    else
    {
        if (!(healthFrac < 1.0f))
        {
            m_Count += amount;
            return;
        }
        healthFrac = (float)(GetRelativeHealth() + healthFrac);
        if (healthFrac >= 1.0f)
        {
            m_Count += amount;
            healthFrac -= 1.0f;
        }
        else
        {
            m_Count += amount - 1;
        }
    }
    SetHitPoints(GetMaxHitPoints() * healthFrac);
}

// Retail: 0x062956d0
void CECargo::RemoveFromStack(unsigned amount)
{
    if (m_Count < amount)
        m_Count = 0;
    else
        m_Count -= amount;
    SetHitPoints(GetMaxHitPoints());
}

// Retail: 0x06295810
float CECargo::GetHitPoints() const
{
    return m_HitPts;
}

// Retail: 0x06295820
void CECargo::SetHitPoints(float hit)
{
    m_HitPts = hit;
}

// Retail: 0x06295750
bool CECargo::GetEquipDesc(EquipDesc& desc) const
{
    // False for an empty stack. Cargo in a pod has the hardpoint of the pod.
    if (m_Count == 0)
        return false;
    desc.SetArchID(m_Arch->GetID());
    desc.SetID(m_ID);
    desc.SetStatus((float)GetRelativeHealth());
    desc.Count = (int)m_Count;
    desc.SetEquipped(false);
    desc.Mission = m_Mission;
    if (m_CargoPod != nullptr)
    {
        desc.SetHardpoint(m_CargoPod->GetParentHPName());
        return true;
    }
    desc.MakeInternal();
    return true;
}

// Cargo with 0 hit points in the archetype counts as undamaged (GA-252).
double CECargo::GetRelativeHealth() const
{
    if (m_Arch->HitPts == 0.0f)
        return 1.0;
    return CEquip::GetRelativeHealth();
}

unsigned CECargo::GetCount() const
{
    return m_Count;
}

void CECargo::SetCount(unsigned newCount)
{
    m_Count = newCount;
}

// Retail: 0x06295710
float CECargo::GetDecayDamagePerSecond() const
{
    if (m_Arch->GetClassType() != Archetype::A_CLASS_COMMODITY)
        return 0.0f;
    return static_cast<Archetype::CCommodityArchetype*>(m_Arch)->GetDecayPerSecond();
}

// Retail: 0x06295740
unsigned CECargo::GetType() const
{
    return EQUIP_TYPE_CARGO;
}

// Retail: 0x0629d880
const CECargoPod* CECargo::GetContainer() const
{
    return m_CargoPod;
}
