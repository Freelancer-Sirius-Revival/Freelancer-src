// CFXBasicAppearance, the camera-facing quad or triangle appearance.
//
// Retail: alchemy.dll.

#pragma once

#include "FXBillboardAppearance.h"

namespace AlchemyImpl
{
    // Basic appearance: one camera-facing quad or triangle per particle. List-driven (see
    // FXBillboardAppearance.h): particles live on the node's one m_InstanceListHead /
    // m_InstanceListTail list.
    class CFXBasicAppearance final : public CFXBillboardAppearance
    {
    public:
        CFXBasicAppearance(const char* primaryIID, const char* factoryName);

        Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) override;

    protected:
        CFXBillboardAppearance* NewNode() const override;
        void FillGeometry() override;

    private:
        // APP_FLAG_QUAD_TEXTURE set and clear: one camera-space quad / triangle per particle
        // of this appearance's list into the open draw context.
        void FillQuadGeometry();
        void FillTriangleGeometry();
    };

} // namespace AlchemyImpl
