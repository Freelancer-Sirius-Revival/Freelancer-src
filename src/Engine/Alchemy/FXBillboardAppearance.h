// The appearance leaves' common declarations: the billboard classes,
// CFXBillboardPropertySet, CFXBillboardAppearance (the base of the six billboard leaves) and the
// helpers the appearance sources share. Each leaf has its own
// header (FXBasicAppearance.h, FXRectAppearance.h, FXPerpAppearance.h, FXOrientedAppearance.h,
// FLDustAppearance.h, FLBeamAppearance.h, FXMeshAppearance.h, FXParticleAppearance.h).
//
// Retail: alchemy.dll.

#pragma once

#include "AlDrawContext.h"
#include "GenericFXObjectBase.h"
#include "X86Math/X86Math.h"

// Each appearance's properties live in its property set (AlchemyInternal.h): the six
// billboards in a CAppearanceRampDescriptor behind CFXBillboardPropertySet's table-driven
// getters, particle and mesh in their own sets. CreatePropertySet creates the set (run by
// InitializeFromFactory); clones share the archetype's.
//
// Particle list: each node has one list, CGenericFXObjectBase::m_InstanceListHead /
// m_InstanceListTail / m_LiveInstanceCount, filled by SpawnListParticle from SpawnParticle
// and aged by UpdateNode. SpawnParticle takes (spawn, age, duration); the
// particle keeps Age, Duration and 1 / Duration. The billboards draw from their
// class's pool (BillboardClass::Pool). Mesh and
// particle use a different 3-word {link, ?, pool} child pool with no count word.
//
// None of the eight overrides Release. The six billboard classes compose their node transform
// with CGenericFXObjectBase::ComposeNodeTransform. Dust and beam have their own spawns.
namespace AlchemyImpl
{
    // One case of a billboard set's GetPropSingleRampRamp or GetPropAnimatedSingleRamp: the
    // hash and the set field it hands out, AddRef'd.
    struct BillboardRampSlot
    {
        unsigned long Hash;
        INestedSingleRamp* CAppearanceRampDescriptor::*Field;
    };

    // What one billboard set class (basic, rect, perp, oriented, dust, beam) knows about
    // its properties; the six sets share every getter body but these tables. Filled per
    // class in FXBillboardAppearance.cpp.
    struct BillboardClass
    {
        // The Flags bit table (GetPropBool / SetPropBool).
        const DescriptorFlagBit* Flags;
        unsigned long FlagCount;
        // GetPropSingleRampRamp: first match wins; no match -> the base getter
        // (Appearance_LODCurve).
        const BillboardRampSlot* SingleRamps;
        unsigned long SingleRampCount;
        // GetPropAnimatedSingleRamp: first match wins; no match -> GR_ALE_CREATE_FAIL.
        const BillboardRampSlot* AnimatedRamps;
        unsigned long AnimatedRampCount;
        // GetPropTransform: this hash -> LocalTransform AddRef'd, any other -> the base
        // getter; 0 = the base getter only.
        unsigned long LocalTransformHash;
        // EnumerateProps: the class table walked after the base one.
        const NodePropertyRow* Rows;
        // Fills the property set of a new node.
        void (*BuildDescriptor)(CAppearanceRampDescriptor& descriptor);
        // The ramp that picks the texture frame all particles share; null for a texture that
        // is not animated.
        INestedSingleRamp* CAppearanceRampDescriptor::*CommonFrameRamp;
        AppearancePool* Pool;
        AlDrawContext* DrawContext;
        // The list the node is queued on with the material batcher; BATCH_LIST_NONE for a class
        // that always draws at once.
        AppearanceBatchList BatchList;
        // FillGeometry writes vertices in camera space, not in the node's space.
        bool CameraSpaceVertices;
    };

    // The six billboard set classes (CAppearanceRampDescriptor's layout). The Retail lines in
    // the .cpp name basic's copy of each getter. The int getters fail and the float getters
    // are the base set's in all six.
    class CFXBillboardPropertySet final : public CAppearanceRampDescriptor
    {
    public:
        explicit CFXBillboardPropertySet(const BillboardClass* billboardClass);

        Genresult DACOM_API GetPropBool(unsigned long hash, unsigned char* out) override;
        Genresult DACOM_API SetPropBool(unsigned long hash, unsigned char value) override;
        Genresult DACOM_API GetPropPair(unsigned long hash, unsigned long* out2) override;
        Genresult DACOM_API SetPropPair(unsigned long hash, const unsigned long* in2) override;
        Genresult DACOM_API GetPropName(unsigned long hash, const char** out) override;
        Genresult DACOM_API SetPropName(unsigned long hash, const char* text) override;
        Genresult DACOM_API GetPropColorRampRamp(unsigned long hash, IRampColorRamp** out) override;
        Genresult DACOM_API GetPropSingleRampRamp(unsigned long hash,
                                                  INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropAnimatedSingleRamp(unsigned long hash,
                                                      INestedSingleRamp** out) override;
        Genresult DACOM_API GetPropTransform(unsigned long hash, IAnimatedTransform** out) override;
        int DACOM_API EnumerateProps(NodePropertyRowCallback callback, void* context) override;

    private:
        const BillboardClass* m_Class;
    };

    // The six billboard appearances: the node part. m_Descriptor is m_PropertySet typed. A leaf
    // adds its geometry and its bounds; what else differs is in its BillboardClass.
    class CFXBillboardAppearance : public CGenericFXObjectBase
    {
    public:
        CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                               const BillboardClass* billboardClass);

        Genresult DACOM_API CloneNode(IDAComponent** out) override;
        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API UpdateNode(float dt) override;

        // Draws the node, or queues it on its class's list when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        // The steps of a draw, for one node or for a batch.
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
        // Appearance_LODCurve at the node's level of detail.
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

    private:
        void UpdateTexture(float dt);

        const BillboardClass* m_Class;
    };

    // The texture corners of a quad's four vertices: (U1, V0), (U0, V0), (U1, V1), (U0, V1), or
    // with V_CHANGES_FIRST (U1, V0), (U1, V1), (U0, V0), (U0, V1).
    enum class QuadTextureOrder
    {
        U_CHANGES_FIRST,
        V_CHANGES_FIRST
    };
    void SubmitQuad(AlDrawContext& context, const Vector (&corners)[QUAD_VERTEX_COUNT],
                    unsigned long diffuse, const TextureFrame& frame, QuadTextureOrder order);

    // The six billboard classes (FXBillboardAppearance.cpp).
    extern const BillboardClass BASIC_CLASS;
    extern const BillboardClass RECT_CLASS;
    extern const BillboardClass PERP_CLASS;
    extern const BillboardClass ORIENTED_CLASS;
    extern const BillboardClass DUST_CLASS;
    extern const BillboardClass BEAM_CLASS;
    // The name every texture key and the TexName getter hand out.
    extern const char TEX_NAME_UNKNOWN[];

} // namespace AlchemyImpl
