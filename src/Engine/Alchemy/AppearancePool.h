// The particle pools and the records they hold.
//
// Not standalone: included from AlchemyInternal.h, whose includes and earlier declarations it
// relies on.
//
// Retail: alchemy.dll.

#pragma once

#include "Alchemy/Alchemy.h"
#include "LuaProfile/LuaProfile.h"

namespace AlchemyImpl
{
    // A pool of items of one size. Every item has a link, which is in the chain of used or of free
    // items.
    struct PoolLink
    {
        PoolLink* Next;
        PoolLink* Prev;
    };

    struct AppearancePool
    {
        void* Items = nullptr;
        PoolLink* FreeNodes = nullptr;
        unsigned long Stride = 0;
        unsigned long Capacity = 0;
        unsigned long FreeCount = 0;
        PoolLink* UsedHead = nullptr;
        PoolLink* UsedTail = nullptr;
        PoolLink* FreeHead = nullptr;
        PoolLink* FreeTail = nullptr;

        void Allocate(unsigned long count, unsigned long stride);
        // Null when the pool is full.
        void* AllocItem();
        void FreeItem(void* item);
        void Free();
        void ResetLists();
    };

    // A particle as the basic, rect, oriented and beam pools hold it. The records of the other
    // pools begin with it.
    struct PooledParticle
    {
        PooledParticle* Next;
        PooledParticle* Prev;
        CGenericFXObjectBase* Appearance;
        Vector Pos;
        Vector Vel;
        float Age;
        float Duration;
        float InvDuration;
    };

    // A particle of the perp pool with the axis of its quad, kept from one draw to the next.
    struct PooledPerpParticle : PooledParticle
    {
        Vector Axis;
    };

    // A particle of the dust pool with its position in camera space at the last draw, where its
    // streak starts.
    struct PooledDustParticle : PooledParticle
    {
        Vector LastViewPos;
    };

    // A particle of the mesh pool. It holds a reference to its mesh.
    struct PooledMeshParticle : PooledParticle
    {
        IFxMesh* Mesh;
    };

    enum PoolID : unsigned long
    {
        POOL_BASIC,
        POOL_PARTICLE,
        POOL_RECT,
        POOL_PERP,
        POOL_MESH,
        POOL_ORIENTED,
        POOL_DUST,
        POOL_BEAM,
        POOL_COUNT
    };

    extern AppearancePool g_ParticlePools[POOL_COUNT];

    // The lists of the pools and the particle lists of the nodes.
    template <typename NodeType>
    void UnlinkNode(NodeType** head, NodeType** tail, NodeType* node)
    {
        NodeType* const prev = node->Prev;
        NodeType* const next = node->Next;
        if (prev != nullptr)
            prev->Next = next;
        else
            *head = next;
        if (next != nullptr)
            next->Prev = prev;
        else
            *tail = prev;
        node->Next = nullptr;
        node->Prev = nullptr;
    }

    template <typename NodeType>
    void AppendNode(NodeType** head, NodeType** tail, NodeType* node)
    {
        node->Next = nullptr;
        node->Prev = *tail;
        if (*tail != nullptr)
            (*tail)->Next = node;
        else
            *head = node;
        *tail = node;
    }

    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    AppearancePool* PoolForAppearanceFactory(const char* factory);

    // Stores value with a reference. Does not release what the slot held.
    template <typename InterfaceType>
    InterfaceType** AssignComPtr(InterfaceType** slot, InterfaceType* value)
    {
        *slot = value;
        if (value != nullptr)
            value->AddRef();
        return slot;
    }

    PooledParticle* ParticleFromUsedLink(AppearancePool const* pool, PoolLink const* link);
    PooledParticle* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const ParticleSpawn* spawn,
                                    float age, float duration);
    double AlchemyRand01();
    // Ages and moves the particles of owner and removes those whose life is over.
    void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, float dt);

    void ReleaseAppearancePoolItem(AppearancePool* pool, PooledParticle* item);
    void FreeAllAppearancePools();
    // Makes the pools with the sizes in dacom.ini and sets the size of the largest draw.
    void CreateParticlePools();

    // Removes the dead fields of owner and applies the others to its particles. With liveItemsOnly,
    // particles whose life is over are left out.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);
}
