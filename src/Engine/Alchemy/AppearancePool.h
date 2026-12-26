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
    struct AlchemyDefaults
    {
        unsigned long BasicPoolSize;
        unsigned long ParticlePoolSize;
        unsigned long RectPoolSize;
        unsigned long PerpPoolSize;
        unsigned long MeshPoolSize;
        unsigned long OrientedPoolSize;
        unsigned long DustPoolSize;
        unsigned long BeamPoolSize;
        bool UseMaterialBatcher;
    };

    // A pool of items of one size. Every item has a link, which is in the chain of used or of free
    // items.
    struct PoolLink
    {
        PoolLink* Next;
        PoolLink* Prev;
    };

    struct AppearancePool
    {
        void* Items;
        PoolLink* FreeNodes;
        unsigned long Stride;
        unsigned long Capacity;
        unsigned long FreeCount;
        PoolLink* UsedHead;
        PoolLink* UsedTail;
        PoolLink* FreeHead;
        PoolLink* FreeTail;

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

    extern const char ALCHEMY_SECTION[];
    extern const unsigned long ALCHEMY_VERTEX_STRIDE;
    // The number of particles in a pool when dacom.ini does not set it.
    extern const unsigned long DEFAULT_POOL_SIZE;

    // The size of a particle in each pool, in bytes.
    extern const unsigned long STRIDE_BASIC;
    extern const unsigned long STRIDE_PARTICLE;
    extern const unsigned long STRIDE_RECT;
    extern const unsigned long STRIDE_PERP;
    extern const unsigned long STRIDE_MESH;
    extern const unsigned long STRIDE_ORIENTED;
    extern const unsigned long STRIDE_DUST;
    extern const unsigned long STRIDE_BEAM;

    extern AlchemyDefaults g_Defaults;
    extern AppearancePool g_PoolBasic;
    extern AppearancePool g_PoolParticle;
    extern AppearancePool g_PoolRect;
    extern AppearancePool g_PoolPerp;
    extern AppearancePool g_PoolMesh;
    extern AppearancePool g_PoolOriented;
    extern AppearancePool g_PoolDust;
    extern AppearancePool g_PoolBeam;

    extern unsigned long g_AlchemyRandState;
    extern unsigned long g_AlchemyRandCounter;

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

    PooledParticle* ParticleFromUsedLink(const AppearancePool* pool, const PoolLink* link);
    PooledParticle* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const ParticleSpawn* spawn,
                                    float age, float duration);
    double AlchemyRand01();
    // Ages and moves the particles of owner and removes those whose life is over.
    void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, float dt);

    void ReleaseAppearancePoolItem(AppearancePool* pool, PooledParticle* item);
    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride);
    void FreeAllAppearancePools();
    void ApplyAlchemyINIAndPools();

    // Removes the dead fields of owner and applies the others to its particles. With liveItemsOnly,
    // particles whose life is over are left out.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);
}
