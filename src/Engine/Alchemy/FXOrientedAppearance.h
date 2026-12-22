// CFXOrientedAppearance, the quad in the node's local frame.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Oriented appearance: one quad per particle in the node's local frame, posed by the
    // set's LocalTransform. List-driven (see FXBillboardAppearance.h).
    class CFXOrientedAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXOrientedAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;
        Genresult DACOM_API DrawOrEnqueue() override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
