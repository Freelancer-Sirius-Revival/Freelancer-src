// CFLBeamAppearance, a ribbon through all particles.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Draws one ribbon from the newest particle to the oldest. New particles are therefore put at
    // the head of the list.
    class CFLBeamAppearance final : public CFXBillboardAppearance
    {
    public:
        CFLBeamAppearance();

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        // One ring per particle, one more with APP_FLAG_BEAM_DUPE_FIRST_PARTICLE.
        Genresult DACOM_API GetQueuedVertCount(unsigned long* out) override;
        Genresult DACOM_API GetQueuedIndexCount(unsigned long* out) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
        void ApplyDrawState() override;

    private:
        static constexpr int RING_CORNER_COUNT = 4;

        // What the next ring needs to know: the vertices and the centre of the previous ring, the
        // number of rings so far and the axes of the ribbon, one per column.
        struct BeamRingState
        {
            unsigned short Idx[RING_CORNER_COUNT] = {};
            long Counter = 0;
            Matrix Axes = {};
            Vector PrevPos = {};
        };

        bool FindFieldTip(const Vector& headPos, Vector& outTip) const;
        // The values of the ring of particle p. ringIndex and m_RibbonParity decide between the two
        // texture edges.
        void EvalRingParams(const PooledParticle* p, long ringIndex, float& outHalfWidth,
                            unsigned long& outDiffuse, float& outV) const;
        static unsigned short SubmitBeamVertex(const Vector& pos, unsigned long diffuse, float u, float v);
        // Adds a ring around pos and joins it to the previous one.
        void EmitRing(BeamRingState& state, const PooledParticle* p, const Vector& pos);
        void JoinRing(const BeamRingState& state, const Vector& pos, unsigned long diffuse,
                      const unsigned short* newIdx);

        // Changes with every new particle, so that a particle keeps its texture edge while newer
        // ones come before it.
        bool m_RibbonParity;
    };

} // namespace AlchemyImpl
