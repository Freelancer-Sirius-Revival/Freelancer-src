// How an AI ship reacts to damage: when a reaction starts and how long it lasts.
//
// Retail: Common.dll.

#include "Common/DamageTimers.h"

#include "Common/DamageList.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"
#include "Common/SystemManager.h"
#include "Behavior.h"

// Constants local to this file.
namespace
{
    // In seconds, for the three reactions that have no time in the personality.
    constexpr float FIXED_DAMAGE_TRIGGER_TIME = 1.0f;
    // The part of the hull and the shield that the damage level loses in a second.
    constexpr float DAMAGE_DECAY_RATE = 0.5f;
} // namespace

// Once active, the timer runs to its end, even if the level falls.
// Retail: 0x062e6a20
bool SustainedThresholdTimer::Update(float deltaTime, float level)
{
    if (level > 0.0f && level > TriggerThreshold)
    {
        Active = true;
    }
    else if (!Active)
    {
        return false;
    }

    const double sum = (double)deltaTime + Accumulator;
    Accumulator = (float)sum;
    if (sum > Duration)
    {
        Accumulator = 0.0f;
        Active = false;
        return false;
    }
    return true;
}

void DamageTimers::ReadMaxHealth()
{
    const IObjRW* const object = m_Owner->OwnerObject();

    float hitPts = 0.0f;
    float maxHitPts = 0.0f;
    (void)object->GetStatus(hitPts, maxHitPts);

    float shield = 0.0f;
    float maxShield = 0.0f;
    bool shieldActive = false;
    (void)object->GetShieldStatus(shield, maxShield, shieldActive);

    m_MaxHealth = maxShield + maxHitPts;
}

// A threshold is a part of m_MaxHealth.
// Retail: 0x062e72d0
void DamageTimers::ReadPersonality(const pub::AI::Personality& personality)
{
    const pub::AI::Personality::DamageReactionStruct& d = personality.DamageReaction;
    const pub::AI::Personality::FormationUseStruct& f = personality.FormationParams;

    m_Timers[DAMAGE_EVADE_BREAK].TriggerThreshold = d.EvadeBreakDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_EVADE_BREAK].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    m_Timers[DAMAGE_EVADE_DODGE_MORE].TriggerThreshold = d.EvadeDodgeMoreDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_EVADE_DODGE_MORE].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    m_Timers[DAMAGE_BRAKE_REVERSE].TriggerThreshold = d.BrakeReverseDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_BRAKE_REVERSE].Duration = FIXED_DAMAGE_TRIGGER_TIME;

    m_Timers[DAMAGE_ENGINE_KILL_FACE].TriggerThreshold = d.EngineKillFaceDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_ENGINE_KILL_FACE].Duration = d.EngineKillFaceDamageTriggerTime;

    m_Timers[DAMAGE_AFTERBURNER].TriggerThreshold = d.AfterburnerDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_AFTERBURNER].Duration = d.AfterburnerDamageTriggerTime;

    m_Timers[DAMAGE_ROLL].TriggerThreshold = d.RollDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_ROLL].Duration = d.RollDamageTriggerTime;

    m_Timers[DAMAGE_FIRE_GUNS].TriggerThreshold = d.FireGunsDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_FIRE_GUNS].Duration = d.FireGunsDamageTriggerTime;

    m_Timers[DAMAGE_DROP_MINES].TriggerThreshold = d.DropMinesDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_DROP_MINES].Duration = d.DropMinesDamageTriggerTime;

    m_Timers[DAMAGE_FIRE_MISSILES].TriggerThreshold = d.FireMissilesDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_FIRE_MISSILES].Duration = d.FireMissilesDamageTriggerTime;

    m_Timers[DAMAGE_BREAK_FORMATION].TriggerThreshold = f.BreakFormationDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_BREAK_FORMATION].Duration = f.BreakFormationDamageTriggerTime;

    m_Timers[DAMAGE_BREAK_APART_FORMATION].TriggerThreshold = f.BreakApartFormationDamageTriggerPercent * m_MaxHealth;
    m_Timers[DAMAGE_BREAK_APART_FORMATION].Duration = f.BreakApartFormationDamageTriggerTime;
}

// Retail: 0x062e8810
bool DamageTimers::IsActive(DamageReaction reaction) const
{
    return m_Timers[reaction].Active;
}

// Only weapons count, not collisions and zones.
// Retail: 0x062e86d0
void DamageTimers::OnDamageTaken(const BehaviorDamageEvent& damage)
{
    if (damage.ObjID != m_Owner->SelfTarget.Iface->GetID())
        return;
    if ((int)DamageCause::GUN <= damage.Cause && damage.Cause <= (int)DamageCause::MINE)
        m_DamageLevel += damage.Damage;
}

// All reactions see the damage before it falls.
// Retail: 0x062e7010
void DamageTimers::Update(float deltaTime)
{
    for (SustainedThresholdTimer& timer : m_Timers)
        (void)timer.Update(deltaTime, m_DamageLevel);

    if (m_DamageLevel <= 0.0f)
        return;

    const double newLevel = m_DamageLevel - (double)DAMAGE_DECAY_RATE * m_MaxHealth * deltaTime;
    m_DamageLevel = (float)newLevel;
    if (newLevel < 0.0)
        m_DamageLevel = 0.0f;
}
