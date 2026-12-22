// CFXBasicAppearance, quads or triangles that face the camera.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    class CFXBasicAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXBasicAppearance();

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;

    private:
        void FillQuadGeometry();
        void FillTriangleGeometry();
    };

} // namespace AlchemyImpl
