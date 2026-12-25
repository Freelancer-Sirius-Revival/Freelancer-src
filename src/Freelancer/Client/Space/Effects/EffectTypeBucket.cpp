// The lists of the live effects, one for every type.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectTypeBucket.h"
#include "EffectBase.h"

EffectTypeBucket g_EffectTypeBuckets[EFFECT_TYPE_COUNT] = {};

// Retail: 0x004fc920
void EffectTypeBucket::PushFront(EffectTypeLink* node)
{
    // Null is allowed.
    if (node == nullptr)
        return;

    node->Next = Head;
    node->Prev = nullptr;
    if (Head != nullptr)
    {
        Head->Prev = node;
        Head = node;
        ++Count;
        return;
    }
    Tail = node;
    Head = node;
    ++Count;
}

// The list holds a reference.
// Retail: 0x004f7af0
void CEffectBase::LinkToTypeList()
{
    if (TypeLink.Owner != nullptr)
        return;
    if ((EffectFlags & EFFECT_FLAG_DEACTIVATED) != 0)
        return;

    unsigned const typeID = EffectTypeID;

    EffectTypeLink* const node = &TypeLink;
    TypeLink.Owner = this;
    g_EffectTypeBuckets[typeID].PushFront(node);
    RefCount += 1;
}

void CEffectBase::UnlinkFromTypeListAndRelease()
{
    // Releasing the reference can delete the effect, so it comes last.
    if (TypeLink.Owner == nullptr)
        return;

    EffectTypeBucket* const bucket = &g_EffectTypeBuckets[EffectTypeID];
    EffectTypeLink* const node = &TypeLink;
    TypeLink.Owner = nullptr;

    EffectTypeLink* const prev = node->Prev;
    EffectTypeLink* const next = node->Next;
    if (prev == nullptr)
    {
        bucket->Head = next;
        if (next != nullptr)
            next->Prev = nullptr;
        else
            bucket->Tail = nullptr;
    }
    else if (next == nullptr)
    {
        bucket->Tail = prev;
        prev->Next = nullptr;
    }
    else
    {
        prev->Next = next;
        next->Prev = prev;
    }
    node->Prev = nullptr;
    node->Next = nullptr;
    --bucket->Count;

    int const remaining = (int)RefCount - 1;
    RefCount = (unsigned)remaining;
    if (remaining <= 0)
        delete this;
}

// Retail: 0x004f73c0
void EffectTypeListKillAll()
{
    // Kill can link and unlink effects, so the first one is read again every time.
    for (int index = 0; index < EFFECT_TYPE_COUNT; ++index)
    {
        EffectTypeBucket const* const bucket = &g_EffectTypeBuckets[index];
        while (bucket->Head != nullptr)
        {
            CEffectBase* const effect = bucket->Head->Owner;
            effect->Kill();
            effect->UnlinkFromTypeListAndRelease();
        }
    }
}
