// Retail: alchemy.dll.

#include "FXMeshAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstring>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // The CRCs of the property names.
        const unsigned long MESH_USE_PARTICLE_TRANSFORM_HASH = 0x001FC112;
        const unsigned long MESH_ID_HASH = 0x0B7EE41C;
        const unsigned long MESH_NAME_HASH = 0x18DADCA8;
        const unsigned long MESH_PARTICLE_TRANSFORM_HASH = 0xF0004D58;

        const NodePropertyRow MESH_PROPERTY_ROWS[] = {
            {"MeshApp_MeshId", MESH_ID_HASH, FX_PROP_INT, 0.0f, 0.0f},
            {"MeshApp_MeshName", MESH_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"MeshApp_UseParticleTransform", MESH_USE_PARTICLE_TRANSFORM_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", MESH_PARTICLE_TRANSFORM_HASH, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
    } // namespace

    // Retail: 0x06224a40
    CFXMeshAppearance::CFXMeshAppearance()
        : CGenericFXObjectBase(IID_IFxAppearance, "FxMeshAppearance"), m_MeshPropertySet(nullptr)
    {
    }

    // Retail: 0x06224b60
    void CFXMeshAppearance::CreatePropertySet()
    {
        CFXMeshAppearancePropertySet* const set = new CFXMeshAppearancePropertySet();
        AdoptPropertySet(set);
        m_MeshPropertySet = set;
    }

    // Retail: 0x06227230
    Genresult DACOM_API CFXMeshAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x06227240
    Genresult DACOM_API CFXMeshAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = 0;
        return GR_OK;
    }

    // Retail: 0x06224a90
    Genresult DACOM_API CFXMeshAppearance::CloneNode(IDAComponent** out)
    {
        CFXMeshAppearance* const node = new CFXMeshAppearance();
        node->InitAppearanceFromArchetype(this);
        node->m_MeshPropertySet = m_MeshPropertySet;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06225000
    Genresult DACOM_API CFXMeshAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const PooledParticle* particle = m_InstanceListHead;
        if (particle == nullptr)
            return GR_GENERIC;

        BoundingSphere sphere = {particle->Pos, 0.0f};
        for (particle = particle->Next; particle != nullptr; particle = particle->Next)
            MergeBoundingSphere(sphere, BoundingSphere{particle->Pos, 0.0f});
        outSphere->Radius = sphere.Radius;
        outSphere->Center = TransformPoint(m_NodeWorldXform, sphere.Center);
        return GR_OK;
    }

    // Retail: 0x06226b80
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropBool(unsigned long hash,
                                                                  unsigned char* out)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = UseParticleTransform;
        return GR_OK;
    }

    // Retail: 0x06226bb0
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropBool(unsigned long hash,
                                                                  unsigned char value)
    {
        if (hash != MESH_USE_PARTICLE_TRANSFORM_HASH)
            return GR_ALE_CREATE_FAIL;
        UseParticleTransform = value;
        return GR_OK;
    }

    // Retail: 0x06226be0
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropInt(unsigned long hash,
                                                                 unsigned long* out)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = MeshID;
        return GR_OK;
    }

    // Retail: 0x06226c10
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropInt(unsigned long hash,
                                                                 unsigned long value)
    {
        if (hash != MESH_ID_HASH)
            return GR_ALE_CREATE_FAIL;
        MeshID = value;
        return GR_OK;
    }

    // Retail: 0x06226cf0
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropName(unsigned long hash,
                                                                  const char** out)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::GetPropName(hash, out);
        *out = MeshName.Buffer;
        return GR_OK;
    }

    // Retail: 0x06226d20
    Genresult DACOM_API CFXMeshAppearancePropertySet::SetPropName(unsigned long hash,
                                                                  const char* text)
    {
        if (hash != MESH_NAME_HASH)
            return CFXNodePropertySet::SetPropName(hash, text);
        MeshName.Assign(text);
        return GR_OK;
    }

    // Retail: 0x06226b40
    Genresult DACOM_API CFXMeshAppearancePropertySet::GetPropTransform(unsigned long hash,
                                                                       IAnimatedTransform** out)
    {
        if (hash != MESH_PARTICLE_TRANSFORM_HASH)
            return CFXNodePropertySet::GetPropTransform(hash, out);
        *out = ParticleTransform;
        (*out)->AddRef();
        return GR_OK;
    }

    // Retail: 0x06226e10
    int DACOM_API CFXMeshAppearancePropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                               void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(MESH_PROPERTY_ROWS, callback, context);
    }

    void CFXMeshAppearance::EvictOldestParticle()
    {
        PooledParticle* const oldest = ParticleFromUsedLink(&g_PoolMesh, g_PoolMesh.UsedHead);
        CFXMeshAppearance* const owner = static_cast<CFXMeshAppearance*>(
            oldest->Appearance);
        UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, oldest);
        if (owner->m_LiveInstanceCount != 0)
            --owner->m_LiveInstanceCount;
        ReleaseAppearancePoolItem(&g_PoolMesh, oldest);
    }

    // phase is the share of the particle's life that is over.
    void CFXMeshAppearance::SetParticleTransform(IFxMesh* mesh, const Transform& world,
                                                 const Vector& position, float phase)
    {
        Transform anim;
        MeshProps()->ParticleTransform->Evaluate(m_AppearanceOuterTime, phase, &anim);
        const Transform t = { Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                              position };
        Transform const a = MultiplyTransforms(world, t);
        Transform b = MultiplyTransforms(a, anim);
        mesh->SetTransform(&b);
    }

    // The mesh gets the world position; the particle keeps the position in the node's space.
    // Retail: 0x06224c20
    Genresult DACOM_API CFXMeshAppearance::EmitOne(const ParticleSpawn* spawn, float age,
                                                  float duration)
    {
        // The poolSize in the INI file can be 0.
        if (g_PoolMesh.Capacity == 0)
            return GR_OK;
        if (g_PoolMesh.FreeCount == 0)
            EvictOldestParticle();

        IFxMesh* mesh = nullptr;

        if (g_FXMeshFactory == nullptr)
            return GR_OK;

        Transform* world = nullptr;
        GetNodeTransform(FX_TRANSFORM_WORLD, &world);

        Vector worldPosition = TransformPoint(*world, spawn->Pos);

        // The client's factory loads the mesh by its name (CB-176).
        CFXMeshAppearancePropertySet* const set = MeshProps();
        void* const meshIDArg = reinterpret_cast<void*>((std::uintptr_t)set->MeshID);
        void* const meshNameArg = set->MeshName.Buffer;
        IFxMeshFactory* const factory = g_FXMeshFactory;
        // The factory also reports success when the mesh file does not load.
        if (factory->CreateMesh(meshIDArg, meshNameArg, &worldPosition, &mesh) != 0 ||
            mesh == nullptr)
        {
            if (mesh != nullptr)
                mesh->Release();
            return GR_OK;
        }

        if (set->UseParticleTransform != 0)
            SetParticleTransform(mesh, *world, spawn->Pos, age / duration);

        PooledParticle* const particle = static_cast<PooledParticle*>(g_PoolMesh.AllocItem());
        if (particle != nullptr)
        {
            particle->Pos = spawn->Pos;
            particle->Vel = spawn->Vel;
            particle->Appearance = this;
            particle->Duration = duration;
            particle->Age = age;
            PooledMeshParticle* const meshParticle = static_cast<PooledMeshParticle*>(particle);
            AssignComPtr(&meshParticle->Mesh, mesh);
            particle->InvDuration = 1.0f / particle->Duration;

            AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
            ++m_LiveInstanceCount;
        }

        mesh->Release();
        return GR_OK;
    }

    // Retail: 0x06225470
    Genresult DACOM_API CFXMeshAppearance::UpdateNode(float dt)
    {
        m_Age += dt;
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        ApplyFieldsToPool(this, false);

        const unsigned long dtBits = BitCast<unsigned long>(dt);
        PooledParticle* particle = m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->Age += dt;
            if (particle->Age <= particle->Duration)
            {
                particle->Pos += particle->Vel * dt;
                IFxMesh* const particleMesh = static_cast<PooledMeshParticle*>(particle)->Mesh;
                particleMesh->Update(reinterpret_cast<void*>((std::uintptr_t)dtBits));
                particle = particle->Next;
            }
            else
            {
                PooledParticle* const next = particle->Next;
                UnlinkParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
                --m_LiveInstanceCount;
                ReleaseAppearancePoolItem(&g_PoolMesh, particle);
                particle = next;
            }
        }
        return GR_OK;
    }

    // A mesh keeps its own orientation unless MeshApp_UseParticleTransform is set.
    // Retail: 0x06225240
    Genresult DACOM_API CFXMeshAppearance::ComposeNodeTransform(void* deltaBits,
                                                                const Transform* parent)
    {
        const Genresult result = CGenericFXObjectBase::ComposeNodeTransform(deltaBits, parent);
        if (result != GR_OK)
            return result;

        Transform* world = nullptr;
        GetNodeTransform(FX_TRANSFORM_WORLD, &world);

        for (PooledParticle* item = m_InstanceListHead; item != nullptr; item = item->Next)
        {
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->Mesh;
            if (mesh == nullptr)
                continue;

            if (MeshProps()->UseParticleTransform != 0)
            {
                SetParticleTransform(mesh, *world, item->Pos, item->Age / item->Duration);
            }
            else
            {
                Transform m = *mesh->GetTransform();
                m.translation = TransformPoint(*world, item->Pos);
                mesh->SetTransform(&m);
            }
        }
        return result;
    }

    // Retail: 0x062256a0
    Genresult DACOM_API CFXMeshAppearance::DrawOrEnqueue()
    {
        PooledParticle* item = m_InstanceListHead;
        while (item != nullptr)
        {
            IFxMesh* const mesh = static_cast<PooledMeshParticle*>(item)->Mesh;
            mesh->Render(g_DrawCookie);
            item = item->Next;
        }
        return GR_OK;
    }

} // namespace AlchemyImpl
