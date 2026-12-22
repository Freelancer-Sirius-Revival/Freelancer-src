// CFXPerpAppearance, the quad perpendicular to each particle's velocity.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Perp appearance: one quad per particle perpendicular to its velocity, in the node's
    // local frame. List-driven (see FXBillboardAppearance.h).
    class CFXPerpAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXPerpAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API SpawnParticle(const ParticleSpawn* spawn, float age, float duration) override;
        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
