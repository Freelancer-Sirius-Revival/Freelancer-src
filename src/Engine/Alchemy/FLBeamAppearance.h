// CFLBeamAppearance, the ribbon through the particle list.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Beam appearance: every spawn prepends its particle to the node's list (the same list
    // update and draw use) and flips the ribbon parity; the draw builds one ribbon through
    // the list, newest first.
    class CFLBeamAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLBeamAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;

        // The per-node update, run every frame by the IAlchemy UpdateNodes walk:
        // m_Age += dt.
        Genresult DACOM_API UpdateNode(float dt) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

        // Draw now, or queue on batch list 3 when the material batcher is on.
        Genresult DACOM_API DrawOrEnqueue() override;
        Genresult DACOM_API BeginBatchedDraw(unsigned long verts, unsigned long indices) override;
        Genresult DACOM_API EndBatchedDraw() override;
        Genresult DACOM_API FillBatchedGeometry() override;
        // BEAM_RING_VERTEX_COUNT / BEAM_RING_INDEX_COUNT per particle, one more ring when
        // APP_FLAG_BEAM_DUPE_FIRST_PARTICLE is set.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

        Genresult DACOM_API CloneNode(IDAComponent** out) override;

    protected:
        void CreatePropertySet() override;

    private:
        // The vertices of a ring: two per rail.
        static constexpr int RING_CORNER_COUNT = 4;

        // What the next ring needs of the ribbon: the previous ring's vertex indices and centre,
        // the number of rings so far and the axes of the rails (the camera's rotation composed
        // with m_NodeWorldXform's), one per column.
        struct BeamRingState
        {
            unsigned short Idx[RING_CORNER_COUNT] = {};
            long Counter = 0;
            Matrix Axes;
            Vector PrevPos = {};
        };

        // Blend, texture, fill mode (scoped) and the node's view transform.
        void ApplyDrawState();
        BoundingSphere GetRingSphere(const PooledParticle* p) const;
        // The ribbon over the particle list (newest first).
        void FillRibbon();
        bool FindFieldTip(const Vector& headPos, Vector& outTip) const;
        // Half width, colour and V of particle p's ring.
        void EvalRingParams(const PooledParticle* p, long ringIndex, float& outHalfWidth,
                            unsigned long& outDiffuse, float& outV) const;
        // One ring of four vertices at pos, joined to the previous ring.
        void EmitRing(BeamRingState& state, const PooledParticle* p, const Vector& pos);
        void JoinRing(const BeamRingState& state, const Vector& pos, unsigned long diffuse,
                      const unsigned short* newIdx);

        // Cleared by the constructor, flipped by every spawn; EvalRingParams picks
        // V0 or V1 by comparing it with the ring counter's low bit.
        bool m_RibbonParity;
    };

} // namespace AlchemyImpl
