// CFXPerpAppearance, quads perpendicular to the velocity of each particle.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    class CFXPerpAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXPerpAppearance();

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
