// How an AI ship reacts to damage: when a reaction starts and how long it lasts.
//
// Retail: Common.dll.

#pragma once

#include "PubAI.h"

class SystemManager;
struct BehaviorDamageEvent;

// What a ship does after damage. The limits and times are in the DamageReactionBlock and the
// FormationBlock of the personality.
enum DamageReaction
{
    DAMAGE_EVADE_BREAK,
    DAMAGE_EVADE_DODGE_MORE,
    DAMAGE_BRAKE_REVERSE,
    DAMAGE_ENGINE_KILL_FACE,
    DAMAGE_AFTERBURNER,
    DAMAGE_ROLL,
    DAMAGE_FIRE_GUNS,
    DAMAGE_DROP_MINES,
    DAMAGE_FIRE_MISSILES,
    DAMAGE_BREAK_FORMATION,
    DAMAGE_BREAK_APART_FORMATION,
    DAMAGE_REACTION_COUNT,
};

// Stays active for some time after a level has passed a limit.
struct SustainedThresholdTimer
{
    bool Active = false;
    float TriggerThreshold = 100.0f;
    float Duration = 1.0f;      // in seconds
    float Accumulator = 0.0f;   // in seconds

    // Returns whether the timer is active.
    bool Update(float deltaTime, float level);
};

// Adds up the damage that an AI ship takes and tells which reactions it causes. The damage level
// falls over time.
class DamageTimers
{
public:
    void SetOwner(SystemManager* owner) { m_Owner = owner; }

    // Reads hull and shield of the ship. Before this call the maximum is 0.
    void ReadMaxHealth();

    // The limits and times of all reactions.
    void ReadPersonality(pub::AI::Personality const& personality);

    void OnDamageTaken(BehaviorDamageEvent const& damage);

    // deltaTime is in seconds.
    void Update(float deltaTime);

    bool IsActive(DamageReaction reaction) const;

private:
    SystemManager* m_Owner = nullptr;

    // Hull and shield. The limits of the timers are parts of it.
    float m_MaxHealth = 0.0f;
    // In hit points, falls over time.
    float m_DamageLevel = 0.0f;

    SustainedThresholdTimer m_Timers[DAMAGE_REACTION_COUNT];
};
