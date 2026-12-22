// CFXMeshAppearance, one IFxMesh per particle.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Each particle in g_PoolMesh owns a mesh. EmitOne sets its initial pose when animated,
    // and ComposeNodeTransform updates each mesh after composing the node transform.
    class CFXMeshAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXMeshAppearance(const char* primaryIID, const char* factoryName);

        // The mesh emit-one. Asks the bound IFxMeshFactory for the particle's IFxMesh; see
        // the body.
        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override
        {
            return EmitOne(spawn, age, duration);
        }
        Genresult DACOM_API UpdateNode(float dt) override;

        // The shared compose, then pose every instance's IFxMesh.
        Genresult DACOM_API ComposeNodeTransform(void* deltaBits, const Transform* parent) override;
        // Each instance's IFxMesh draws itself.
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

        // Raw center/radius output.
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        // The set is a CFXMeshAppearancePropertySet (AlchemyInternal.h).
        void CreatePropertySet() override;

    private:
        CFXMeshAppearancePropertySet* MeshProps() const
        {
            return m_MeshPropertySet;
        }
        static void EvictOldestParticle();
        void SetParticleTransform(IFxMesh* mesh, const Transform& world, const Vector& position,
                                  float phase);

        CFXMeshAppearancePropertySet* m_MeshPropertySet; // non-owning cache of the adopted set
    };

} // namespace AlchemyImpl
