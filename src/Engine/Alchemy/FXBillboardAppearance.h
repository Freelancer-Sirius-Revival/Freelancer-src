// What the six billboard appearances share: CFXBillboardPropertySet, CFXBillboardAppearance and
// their helpers.
//
// Retail: alchemy.dll.

#pragma once

#include "AlDrawContext.h"
#include "GenericFXObjectBase.h"
#include "X86Math/X86Math.h"

namespace AlchemyImpl
{
    // A ramp property and the member that holds the ramp.
    struct BillboardRampSlot
    {
        unsigned long Hash;
        INestedSingleRamp* CAppearanceRampDescriptor::*Field;
    };

    // What differs between the six billboard classes besides their geometry.
    struct BillboardClass
    {
        // The bool properties.
        const DescriptorFlagBit* Flags;
        unsigned long FlagCount;
        const BillboardRampSlot* SingleRamps;
        unsigned long SingleRampCount;
        const BillboardRampSlot* AnimatedRamps;
        unsigned long AnimatedRampCount;
        // The property that is LocalTransform; 0 for a class without one.
        unsigned long LocalTransformHash;
        // The properties besides those of every node.
        const NodePropertyRow* Rows;
        // Fills the property set of a new node.
        void (*BuildDescriptor)(CAppearanceRampDescriptor& descriptor);
        // The ramp that picks the texture frame all particles share; null for a texture that
        // is not animated.
        INestedSingleRamp* CAppearanceRampDescriptor::*CommonFrameRamp;
        AppearancePool* Pool;
        // The list the node is queued on with the material batcher; BATCH_LIST_NONE for a class
        // that always draws at once.
        AppearanceBatchList BatchList;
        // FillGeometry writes vertices in camera space, not in the node's space.
        bool CameraSpaceVertices;
    };

    // The property set of all six billboard classes.
    class CFXBillboardPropertySet final : public CAppearanceRampDescriptor
    {
    public:
        explicit CFXBillboardPropertySet(const BillboardClass* billboardClass);

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) override;
        Genresult DACOM_API SetPropPair(unsigned long hash, const unsigned long* in2) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) const override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropColorRampRamp(unsigned long hash, IRampColorRamp** out) const override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) const override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) const override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) const override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

    private:
        const BillboardClass* m_Class;
    };

    // The base of the six billboard appearances. A derived class adds its geometry and its bounds.
    class CFXBillboardAppearance : public CGenericFXObjectBase
    {
    public:
        CFXBillboardAppearance(const char* factoryName, const BillboardClass* billboardClass);

        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API UpdateNode(float dt) override;

        // Draws the node, or queues it when the material batcher is on and the class has a batch
        // list.
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API FillBatchedGeometry() override;
        Genresult DACOM_API EndBatchedDraw() override;
        // One quad per particle.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

    protected:
        void CreatePropertySet() override;
        void OnPropertySetChanged() override;

        // A new node of the same class; null when memory is exhausted.
        virtual CFXBillboardAppearance* NewNode() const = 0;
        // Writes the geometry of all particles into the open draw context.
        virtual void FillGeometry() = 0;
        // Blend factors, texture and modelview transform.
        virtual void ApplyDrawState();

        // The share of its life a particle has behind it: the inner time of the shared ramps.
        static float LifeShare(const PooledParticle& particle) { return particle.InvDuration * particle.Age; }
        double EvalRamp(INestedSingleRamp* ramp, float lifeShare) const
        {
            return ramp->Eval(m_AppearanceOuterTime, lifeShare);
        }
        float GetLODScale() const;
        // The position of the camera that draws, in the node's space.
        Vector GetCameraInNodeSpace() const;
        // The sphere around all particles, in world space: the first, then the last, then those
        // between them. radiusOf gives a particle's radius from its life share.
        template <typename RadiusFunction>
        Genresult GetParticleBounds(BoundingSphere* outSphere, RadiusFunction radiusOf) const
        {
            const PooledParticle* const head = m_InstanceListHead;
            if (head == nullptr)
                return GR_GENERIC;

            const auto sphereOf = [&](const PooledParticle& particle) {
                return BoundingSphere{particle.Pos, (float)radiusOf(LifeShare(particle))};
            };
            BoundingSphere sphere = sphereOf(*head);
            const PooledParticle* const tail = m_InstanceListTail;
            if (head != tail)
            {
                MergeBoundingSphere(sphere, sphereOf(*tail));
                for (const PooledParticle* particle = head->Next; particle != tail; particle = particle->Next)
                    MergeBoundingSphere(sphere, sphereOf(*particle));
            }
            outSphere->Radius = sphere.Radius;
            outSphere->Center = TransformPoint(m_NodeWorldXform, sphere.Center);
            return GR_OK;
        }

        bool UsesParticleFrames() const;
        void LoadSpriteFrame(TextureFrame* frame) const;
        // True when a frame change requires new UVs, including the triangle lookup table.
        bool UpdateParticleFrame(INestedSingleRamp* ramp, float lifeShare, int& lastIndex, TextureFrame* frame);
        unsigned long ParticleDiffuse(float lifeShare, float alpha) const;

        // The nodes draw one after the other.
        static AlDrawContext s_DrawContext;

    private:
        void UpdateTexture(float dt);

        const BillboardClass* m_Class;
    };

    // Which texture corner each of a quad's four vertices gets: (U1, V0), (U0, V0), (U1, V1), (U0,
    // V1), or with V_CHANGES_FIRST (U1, V0), (U1, V1), (U0, V0), (U0, V1).
    enum class QuadTextureOrder
    {
        U_CHANGES_FIRST,
        V_CHANGES_FIRST
    };
    void SubmitQuad(AlDrawContext& context, const Vector (&corners)[QUAD_VERTEX_COUNT],
                    unsigned long diffuse, const TextureFrame& frame, QuadTextureOrder order);

    extern const BillboardClass BASIC_CLASS;
    extern const BillboardClass RECT_CLASS;
    extern const BillboardClass PERP_CLASS;
    extern const BillboardClass ORIENTED_CLASS;
    extern const BillboardClass DUST_CLASS;
    extern const BillboardClass BEAM_CLASS;
    // The name in every texture key; textures are found by the CRC.
    extern const char TEX_NAME_UNKNOWN[];

} // namespace AlchemyImpl
