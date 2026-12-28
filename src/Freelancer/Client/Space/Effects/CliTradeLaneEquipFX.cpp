// The effect of a trade lane ring: its two turning rings and its effects.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#include "CliTradeLaneEquipFX.h"

#include "Common/CliArch.h"
#include "Common/Hardpoint.h"
#include "Core/GameOptions.h"
#include "DALib/DALib.h"
#include "ParticleEffect.h"
#include "Space/Objects/GameObj.h"

#include <algorithm>
#include <cstring>

// Constants local to this file.
namespace
{
    float const TRADE_LANE_FULL_TURN = 360.0f;
} // namespace

// Retail: 0x00516cd0
void CTradeLaneRingChannel::Tick(float /*Dt*/)
{
    float const radians = Owner->GetSpinAngle() * DEGREES_TO_RADIANS_FLOAT;
    int const id = GetID();
    DALib::g_Engine->SetJointParams(id, 0,
                                  &radians);
}

// Retail: 0x004313f0
int CTradeLaneRingChannel::GetID() const
{
    return ChildIndex;
}

// Retail: 0x00516c30
CCliTradeLaneEquipFX::CCliTradeLaneEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_LaneArch(static_cast<Archetype::CCliTradeLaneArchetype*>(equip->EquipArch()->Companion))
    , m_SpinAngle(0.0f)
    // The rings start at full speed.
    , m_SpinSpeed(m_LaneArch->SpinMax)
    , m_DisruptionCount(0)
{
    FindTlrHardpoints();
    AttachLaneEffects();
    m_LaneArch->AddEffectRef();
}

// Retail: 0x00516bb0
CCliTradeLaneEquipFX::~CCliTradeLaneEquipFX()
{
    m_LaneArch->ReleaseEffectRef();
}

// Retail: 0x00516af0
void CCliTradeLaneEquipFX::FindTlrHardpoints()
{
    if (m_Equip == nullptr || DALib::g_Engine == nullptr)
        return;
    CEqObj const* owner = m_Equip->GetOwner();
    if (owner == nullptr)
        return;
    InstanceIndex root = owner->GetIndex();
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        root, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != 0 && child != INVALID_INSTANCE_INDEX)
    {
        NameKey nameOut = {};
        NameKey const* name = DALib::g_Engine->GetInstanceName(&nameOut, child);
        char const* text = "";
        if (name != nullptr && name->Name != nullptr)
            text = name->Name;
        int const childID = (int)child;
        if (std::strcmp(text, "TLR_Right") == 0)
        {
            m_TlrRight.ChildIndex = childID;
            m_TlrRight.Owner = this;
            if (m_TlrLeft.ChildIndex != INVALID_INSTANCE_INDEX)
                return;
        }
        else if (std::strcmp(text, "TLR_Left") == 0)
        {
            m_TlrLeft.ChildIndex = childID;
            m_TlrLeft.Owner = this;
            if (m_TlrRight.ChildIndex != INVALID_INSTANCE_INDEX)
                return;
        }
        child = DALib::g_Engine->GetRelatedInstance(root, RELATED_DESCENDANTS, child);
    }
}

// Retail: 0x00516d10
void CCliTradeLaneEquipFX::AttachLaneEffects()
{
    AttachAtHardpoint(m_LaneArch->RingTube, "HpRightLane", m_RightTube);
    AttachAtHardpoint(m_LaneArch->RingTube, "HpLeftLane", m_LeftTube);
    AttachAtHardpoint(m_LaneArch->RingShield, "HpShield01", m_RingShield);
}

void CCliTradeLaneEquipFX::AttachAtHardpoint(IDString const& effectID, char const* hardpoint,
                                             EffectCompanion& outEffect)
{
    long const root = m_Host->GetIndex();
    long hpHandle = 0;
    HardpointInfo hpInfo;
    if (!FindHardpointPS(root, hardpoint, hpHandle, hpInfo))
        return;

    Transform xform;
    xform.rotation = hpInfo.Orient;
    xform.translation = hpInfo.Position;
    CLI_EFFECT_FACTORY_STANDARD.CreateEffectFromID(&effectID, m_Host, (int)root, &xform, &outEffect);
}

void CCliTradeLaneEquipFX::RemoveLaneEffects()
{
    for (EffectCompanion* const effect : {&m_RightTube, &m_LeftTube, &m_RingShield})
    {
        // An effect that has ended is no longer in the list of the host.
        if (!m_Host->RemoveEffect(effect))
            effect->StopAndClear();
    }
}

void CCliTradeLaneEquipFX::AddDisruption()
{
    ++m_DisruptionCount;
    RemoveLaneEffects();
}

void CCliTradeLaneEquipFX::RemoveDisruption()
{
    --m_DisruptionCount;
    if (m_DisruptionCount == 0)
        AttachLaneEffects();
}

// The rings slow down while a shield is offline.
// Retail: 0x00516ea0
bool CCliTradeLaneEquipFX::Update(float dt)
{
    if (m_Equip == nullptr)
        return false;
    if (GetGameOption(GAME_OPT_TRADE_LANES) == 0)
        return true;

    float const step = m_LaneArch->SpinAccel * dt;
    if (m_DisruptionCount == 0)
        m_SpinSpeed = std::min<float>(m_SpinSpeed + step, m_LaneArch->SpinMax);
    else
        m_SpinSpeed = std::max<float>(m_SpinSpeed - step, 0.0f);

    m_SpinAngle += dt * m_SpinSpeed;
    while (m_SpinAngle > TRADE_LANE_FULL_TURN)
        m_SpinAngle -= TRADE_LANE_FULL_TURN;

    // The animation of this frame.
    if (m_TlrLeft.ChildIndex != INVALID_INSTANCE_INDEX)
        AnimDB::Add(&m_TlrLeft);
    if (m_TlrRight.ChildIndex != INVALID_INSTANCE_INDEX)
        AnimDB::Add(&m_TlrRight);
    return true;
}
