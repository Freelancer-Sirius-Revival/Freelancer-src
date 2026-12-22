// The lists of the live effects, one for every type. SpaceEffectsDrawFrame updates and draws them.
// An effect is linked with CEffectBase::LinkToTypeList; its EffectTypeID must be valid.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#pragma once

#include "EffectTypes.h"

struct CEffectBase;

// The place of an effect in its list. Part of the effect.
struct EffectTypeLink
{
    EffectTypeLink* Prev;
    EffectTypeLink* Next;
    CEffectBase* Owner;    // null while the effect is not linked
};

struct EffectTypeBucket
{
    int Count;
    EffectTypeLink* Head;
    EffectTypeLink* Tail;

    void PushFront(EffectTypeLink* node);
};

extern EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_COUNT];

// Ends and unlinks all effects.
void EffectTypeListKillAll();
