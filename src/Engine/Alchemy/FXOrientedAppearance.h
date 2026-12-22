// CFXOrientedAppearance, quads with the orientation of the node and its LocalTransform.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    class CFXOrientedAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXOrientedAppearance();

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API DrawOrEnqueue() override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
