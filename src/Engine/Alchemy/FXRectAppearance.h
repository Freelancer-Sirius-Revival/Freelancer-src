// CFXRectAppearance, rectangles along the velocity of each particle.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    class CFXRectAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXRectAppearance();

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
