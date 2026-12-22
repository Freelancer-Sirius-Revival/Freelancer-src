// CFXRectAppearance, the node-local rectangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Rect appearance: one node-local rectangle per particle along its velocity. List-driven
    // (see FXBillboardAppearance.h).
    class CFXRectAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXRectAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;
    };

} // namespace AlchemyImpl
