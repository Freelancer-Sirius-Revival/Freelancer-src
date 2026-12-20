// The particle pools: AlchemyDefaults, the pool links and AppearancePool, the pooled particle
// records (PooledParticle and its perp, dust, mesh and beam forms), and the declarations of the
// pool functions and globals (defined in AppearancePool.cpp).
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
        unsigned char UseMaterialBatcher;
    };

    // An item pool: the items, one {Next, Prev} link per item, and the used and free chains
    // through the links. Alloc and free only, no particle update.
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

        // Takes a node off the free chain, returns its item or null.
        void* AllocItem();
        // Gives the item's node back to the free chain.
        void FreeItem(void* item);
        // Frees the item and node buffers and zeroes the pool.
        void Free();
        // The counters and chain heads zeroed.
        void ResetLists();
    };

    // The common head of every pool item (the whole item in the basic, rect and oriented
    // pools). The perp, dust, mesh and beam records below add one member after it.
    //
    // STRIDE_PARTICLE (g_PoolParticle / CFXParticleAppearance only): the tail past this
    // head is ParticleAppRecord (FXParticleAppearance.h): two quaternions, a blend, and
    // the record's life and death child effects
    // (IFxEffect from IFxEffectLibrary::CreateEffect, keyed by ParticleApp_LifeName /
    // ParticleApp_DeathName).
    // CFXParticleAppearance::SpawnParticle builds them; ReleaseAppearancePoolItem's
    // g_PoolParticle branch calls IFxEffect::DestroyNodes(FX_NODE_CLASS_ALL) on each and
    // releases them.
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

    // A g_PoolPerp record (stride STRIDE_PERP): the billboard axis CFXPerpAppearance
    // seeds at spawn and carries from frame to frame.
    struct PooledPerpParticle : PooledParticle
    {
        Vector Axis;
    };

    // A g_PoolDust record (stride STRIDE_DUST, the same as STRIDE_PERP): the camera-space position CFLDustAppearance
    // stores at spawn and on every draw, where a streak starts.
    struct PooledDustParticle : PooledParticle
    {
        Vector LastViewPos;
    };

    // A g_PoolMesh record (stride STRIDE_MESH): the particle's own mesh, a counted copy
    // the mesh EmitOne stores through AssignComPtr; updated, drawn and destroyed with the
    // record.
    struct PooledMeshParticle : PooledParticle
    {
        IFxMesh* Mesh;
    };

    // A g_PoolBeam record (stride STRIDE_BEAM): the beam spawn copies a node member
    // (zero from the node constructors) into Component; the shared emit and release treat the
    // word as a COM slot (AssignComPtr / ReleaseComPtr).
    struct PooledBeamParticle : PooledParticle
    {
        // Always null for beams: the spawn stores 0, the shared emit and release only reset or
        // release it.
        IDAComponent* Component;
    };

    extern const char ALCHEMY_SECTION[];
    extern const unsigned long ALCHEMY_VERTEX_STRIDE; // the step of AlDrawContext::SubmitVertex
    // The defaults when the key or the parser is missing.
    extern const unsigned long DEFAULT_POOL_SIZE;

    // The item size of each appearance pool.
    extern const unsigned long STRIDE_BASIC;
    extern const unsigned long STRIDE_PARTICLE;
    extern const unsigned long STRIDE_RECT;
    extern const unsigned long STRIDE_PERP;
    extern const unsigned long STRIDE_MESH;
    extern const unsigned long STRIDE_ORIENTED;
    extern const unsigned long STRIDE_DUST;
    extern const unsigned long STRIDE_BEAM;

    extern const char CHARSET_VALUE[];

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

    // ---- Appearance-pool alloc/free --------------------------------------
    void UnlinkPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node);
    void AppendPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node);
    // As above, on PooledParticle's own Next/Prev: the per-node particle list
    // (CGenericFXObjectBase::m_InstanceListHead / m_InstanceListTail) that IntegratePool and
    // ApplyFieldsToPool walk.
    void UnlinkParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    void AppendParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node);
    AppearancePool* PoolForAppearanceFactory(const char* factory);

    // ---- COM-pointer helpers ----------------------------------------------
    // *slot = value, and AddRef when value is set. No QI, no Release of the previous
    // pointer.
    // Retail: 0x062257b0
    template <typename InterfaceType>
    InterfaceType** AssignComPtr(InterfaceType** slot, InterfaceType* value)
    {
        *slot = value;
        if (value != nullptr)
            value->AddRef();
        return slot;
    }
    void ReleaseComPtr(IDAComponent** slot);
    PooledParticle* ParticleFromUsedLink(AppearancePool* pool, PoolLink* link);
    PooledParticle* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const ParticleSpawn* spawn,
                                    float age, float duration);
    double AlchemyRand01(); // the x87 product, unrounded
    // Walks owner's own particle list (m_InstanceListHead / m_InstanceListTail).
    void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, const float& dt);

    void ReleaseAppearancePoolItem(AppearancePool* pool, PooledParticle* item);
    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride);
    void FreeAllAppearancePools();
    unsigned long ParseAlchemyINIValue(char* buffer);
    unsigned long ReadAlchemyINIValue(ICOManager* manager, IProfileParser* parser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out);
    void ApplyAlchemyINIAndPools(ICOManager* manager);

    // liveItemsOnly: apply only to items with Age < Duration (the particle appearance's
    // walk); otherwise to every listed item.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly);
}
