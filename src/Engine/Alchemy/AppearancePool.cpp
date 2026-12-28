// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "AppearancePool.h"
#include "DACOM/ProfileValue.h"
#include "Decomp/TextBuffer.h"

#include "GenericFXObjectBase.h"
#include "FXParticleAppearance.h"
#include "FXEffectObject.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    AppearancePool g_ParticlePools[POOL_COUNT];

    // Constants and variables local to this file.
    namespace
    {
        const char ALCHEMY_SECTION[] = "Alchemy";
        // The number of particles in a pool when dacom.ini does not set it.
        constexpr unsigned long DEFAULT_POOL_SIZE = 1000;

        struct PoolClass
        {
            // The class of the appearances. dacom.ini has the number of particles as <class>.poolSize.
            const char* AppearanceClass;
            // The size of a particle, in bytes.
            unsigned long Stride;
            // What a particle adds to a draw. 0 when it is not drawn from the vertex buffer.
            unsigned long VertexCount;
            unsigned long IndexCount;
        };

        // By PoolID.
        const PoolClass POOL_CLASSES[POOL_COUNT] = {
            {"FxBasicAppearance", sizeof(PooledParticle), QUAD_VERTEX_COUNT, QUAD_INDEX_COUNT},
            {"FxParticleAppearance", sizeof(ParticleAppRecord), 0, 0},
            {"FxRectAppearance", sizeof(PooledParticle), QUAD_VERTEX_COUNT, QUAD_INDEX_COUNT},
            {"FxPerpAppearance", sizeof(PooledPerpParticle), QUAD_VERTEX_COUNT, QUAD_INDEX_COUNT},
            {"FxMeshAppearance", sizeof(PooledMeshParticle), 0, 0},
            {"FxOrientedAppearance", sizeof(PooledParticle), QUAD_VERTEX_COUNT, QUAD_INDEX_COUNT},
            {"FLDustAppearance", sizeof(PooledDustParticle), QUAD_VERTEX_COUNT, QUAD_INDEX_COUNT},
            {"FLBeamAppearance", sizeof(PooledParticle), BEAM_RING_VERTEX_COUNT, BEAM_RING_INDEX_COUNT},
        };

        // 1 / 255.
        constexpr float RAND_SCALE = 0.003921568859368563f;
        unsigned long s_RandState = 0;
        unsigned long s_RandCounter = 0;
    } // namespace

    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->Prev = nullptr;
        node->Next = *head;
        if (*head != nullptr)
            (*head)->Prev = node;
        PooledParticle const* oldTail = *tail;
        *head = node;
        if (oldTail == nullptr)
            *tail = node;
    }

    void AppearancePool::ResetLists()
    {
        FreeCount = 0;
        UsedHead = nullptr;
        UsedTail = nullptr;
        FreeHead = nullptr;
        FreeTail = nullptr;
    }

    // Retail: 0x0623eb40
    void AppearancePool::Free()
    {
        // The particles must be gone: their meshes and effects are not released here.
        ::operator delete(Items);
        ::operator delete(FreeNodes);
        Items = nullptr;
        FreeNodes = nullptr;
        Stride = 0;
        Capacity = 0;
        ResetLists();
    }

    AppearancePool* PoolForAppearanceFactory(const char* factory)
    {
        if (factory == nullptr)
            return nullptr;
        for (unsigned long id = 0; id < POOL_COUNT; ++id)
        {
            if (_stricmp(factory, POOL_CLASSES[id].AppearanceClass) == 0)
                return &g_ParticlePools[id];
        }
        return nullptr;
    }

    PooledParticle* ParticleFromUsedLink(AppearancePool const* pool, PoolLink const* link)
    {
        if (pool == nullptr || link == nullptr || pool->Items == nullptr ||
            pool->FreeNodes == nullptr || pool->Stride < sizeof(PooledParticle))
            return nullptr;
        const unsigned long index = (unsigned long)(link - pool->FreeNodes);
        if (index >= pool->Capacity)
            return nullptr;
        return reinterpret_cast<PooledParticle*>(static_cast<unsigned char*>(pool->Items) +
                                                  index * pool->Stride);
    }

    PooledParticle* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const ParticleSpawn* spawn,
                                    float age, float duration)
    {
        if (pool == nullptr || spawn == nullptr || duration == 0.0f)
            return nullptr;
        PooledParticle* const particle = static_cast<PooledParticle*>(pool->AllocItem());
        if (particle == nullptr)
            return nullptr;
        particle->Appearance = appearance;
        particle->Pos = spawn->Pos;
        particle->Vel = spawn->Vel;
        particle->Age = age;
        particle->Duration = duration;
        particle->InvDuration = 1.0f / duration;
        // The pool's memory is not cleared, and the first frame reads these two members.
        if (pool == &g_ParticlePools[POOL_PERP])
            static_cast<PooledPerpParticle*>(particle)->Axis = {0.0f, 0.0f, 0.0f};
        else if (pool == &g_ParticlePools[POOL_DUST])
            static_cast<PooledDustParticle*>(particle)->LastViewPos = {0.0f, 0.0f, 0.0f};
        return particle;
    }

    // A random number from 0 to 1 in steps of 1/255. The sequence is the same after every start.
    // Retail: 0x0623f1f0
    double AlchemyRand01()
    {
        const unsigned long state = s_RandState;
        unsigned long mixed = ((state & 0xFF) << 8) ^ (state & 0xFF00);
        mixed |= (s_RandCounter ^ state) & 0xFF;
        const unsigned long bit = ((state >> 14) & 1) ^ (state & 1);
        ++s_RandCounter;
        const unsigned long next = bit + mixed * 2;
        s_RandState = next;
        const unsigned long byte = (next & 0xFF) ^ ((next >> 8) & 0xFF);
        return (double)byte * RAND_SCALE;
    }

    // Ages the particles of owner. One whose life is over goes back to the pool, any other moves by
    // dt.
    // Retail: 0x062188c0
    void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool, float dt)
    {
        PooledParticle* particle = owner->m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->Age += dt;
            if (particle->Age > particle->Duration)
            {
                PooledParticle* const next = particle->Next;
                UnlinkNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, particle);
                CGenericFXObjectBase* const itemAppearance =
                    particle->Appearance;
                if (itemAppearance != nullptr)
                    --itemAppearance->m_LiveInstanceCount;
                ReleaseAppearancePoolItem(pool, particle);
                particle = next;
            }
            else
            {
                particle->Pos += particle->Vel * dt;
                particle = particle->Next;
            }
        }
    }

    // The caller fills in the particle.
    // Retail: 0x0623ec90
    void* AppearancePool::AllocItem()
    {
        if (FreeHead == nullptr)
            return nullptr;
        PoolLink* node = FreeHead;
        FreeCount -= 1;
        UnlinkNode(&FreeHead, &FreeTail, node);
        AppendNode(&UsedHead, &UsedTail, node);
        const unsigned long linkOffset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(node) -
            reinterpret_cast<std::uintptr_t>(FreeNodes));
        const unsigned long itemOffset = (linkOffset / sizeof(PoolLink)) * Stride;
        return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(Items) +
                                       itemOffset);
    }

    // Retail: 0x0623ecf0
    void AppearancePool::FreeItem(void* item)
    {
        const unsigned long offset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(item) -
            reinterpret_cast<std::uintptr_t>(Items));
        const unsigned long index = offset / Stride;
        PoolLink* const node = &FreeNodes[index];
        UnlinkNode(&UsedHead, &UsedTail, node);
        AppendNode(&FreeHead, &FreeTail, node);
        ++FreeCount;
    }

    // Releases the mesh or the effects of a particle and gives its place back to the pool.
    void ReleaseAppearancePoolItem(AppearancePool* pool, PooledParticle* item)
    {
        if (pool == &g_ParticlePools[POOL_MESH])
        {
            IFxMesh*& mesh = static_cast<PooledMeshParticle*>(item)->Mesh;
            if (mesh != nullptr)
                mesh->Destroy();
            ReleaseDescriptorSlot(mesh);
        }
        if (pool == &g_ParticlePools[POOL_PARTICLE])
        {
            ParticleAppRecord* const record = static_cast<ParticleAppRecord*>(item);
            if (record->LifeEffect != nullptr)
                record->LifeEffect->DestroyNodes(FX_NODE_CLASS_ALL);
            if (record->DeathEffect != nullptr)
                record->DeathEffect->DestroyNodes(FX_NODE_CLASS_ALL);
            ReleaseDescriptorSlot(record->DeathEffect);
            ReleaseDescriptorSlot(record->LifeEffect);
        }
        pool->FreeItem(item);
    }

    // Retail: 0x0623ebc0
    void AppearancePool::Allocate(unsigned long count, unsigned long stride)
    {
        Free();
        Stride = stride;
        Capacity = count;
        FreeCount = count;
        Items = ::operator new(count * stride);
        FreeNodes = static_cast<PoolLink*>(::operator new(count * sizeof(PoolLink)));
        for (unsigned long index = 0; index < Capacity; ++index)
            AppendNode(&FreeHead, &FreeTail, &FreeNodes[index]);
    }

    void FreeAllAppearancePools()
    {
        for (AppearancePool& pool : g_ParticlePools)
            pool.Free();
    }

    // Helpers local to this file.
    namespace
    {
        // A draw can hold all particles of a pool.
        // Retail: 0x06203480
        void ComputeDrawBufferHints()
        {
            unsigned long vertices = 0;
            unsigned long indices = 0;
            for (unsigned long id = 0; id < POOL_COUNT; ++id)
            {
                const unsigned long particles = g_ParticlePools[id].Capacity;
                vertices = std::max<unsigned long>(vertices, particles * POOL_CLASSES[id].VertexCount);
                indices = std::max<unsigned long>(indices, particles * POOL_CLASSES[id].IndexCount);
            }
            g_DrawState.MaxVertices = vertices;
            g_DrawState.MaxIndices = indices;
        }
    } // namespace

    void CreateParticlePools()
    {
        for (unsigned long id = 0; id < POOL_COUNT; ++id)
        {
            const PoolClass& poolClass = POOL_CLASSES[id];
            char key[64];
            FormatToBuffer(key, "%s.poolSize", poolClass.AppearanceClass);
            g_ParticlePools[id].Allocate(ReadProfileUnsigned(ALCHEMY_SECTION, key, DEFAULT_POOL_SIZE),
                                         poolClass.Stride);
        }
        ComputeDrawBufferHints();
    }

    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly)
    {
        owner->RemoveDeadFields();
        for (const ComReference<IGenericFx>& field : owner->m_AssociatedFields)
        {
            field.Pointer->BeginField(owner);
            for (PooledParticle* particle = owner->m_InstanceListHead; particle != nullptr; particle = particle->Next)
            {
                if (!liveItemsOnly || particle->Age < particle->Duration)
                    field.Pointer->ApplyFieldToVel(&particle->Pos, &particle->Vel, &particle->Age);
            }
            field.Pointer->EndField();
        }
    }
} // namespace AlchemyImpl
