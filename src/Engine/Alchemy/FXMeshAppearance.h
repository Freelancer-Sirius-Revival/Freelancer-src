// CFXMeshAppearance, whose particles are meshes.
//
// Retail: alchemy.dll.

#pragma once

#include "GenericFXObjectBase.h"

namespace AlchemyImpl
{
    // Every particle owns a mesh, which gets its pose in ComposeNodeTransform.
    class CFXMeshAppearance final : public CGenericFXObjectBase
    {
    public:
        CFXMeshAppearance();

        // Makes a particle with a mesh from the client's mesh factory.
        Genresult DACOM_API EmitOne(const ParticleSpawn* spawn, float age,
                                    float duration) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override
        {
            return EmitOne(spawn, age, duration);
        }
        Genresult DACOM_API UpdateNode(float dt) override;

        Genresult DACOM_API ComposeNodeTransform(void* deltaBits, const Transform* parent) override;
        Genresult DACOM_API DrawOrEnqueue() override;

        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        void CreatePropertySet() override;

    private:
        CFXMeshAppearancePropertySet* MeshProps() const
        {
            return m_MeshPropertySet;
        }
        static void EvictOldestParticle();
        void SetParticleTransform(IFxMesh* mesh, const Transform& world, const Vector& position,
                                  float phase);

        CFXMeshAppearancePropertySet* m_MeshPropertySet; // m_PropertySet by its own type
    };

} // namespace AlchemyImpl
