// CFXOrientedAppearance: the quad in the node's local frame per particle and its bounds.
// Declared in FXOrientedAppearance.h.
//
// Retail: alchemy.dll.

#include "FXOrientedAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace AlchemyImpl
{
    CFXOrientedAppearance::CFXOrientedAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &ORIENTED_CLASS)
    {
    }

    CFXBillboardAppearance* CFXOrientedAppearance::NewNode() const
    {
        return new (std::nothrow) CFXOrientedAppearance(m_PrimaryIID, m_FactoryName);
    }

    // A particle's radius is the longer side of its quad.
    // Retail: 0x0622bed0
    Genresult DACOM_API CFXOrientedAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const float scale = GetLODScale();
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            const double height = EvalRamp(m_Descriptor->TexFrameRamp, lifeShare);
            const double width = EvalRamp(m_Descriptor->AxisOverrideRamp, lifeShare);
            return std::max<double>(height, width) * EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale;
        });
    }

    // Also counts a draw of a node without particles.
    // Retail: 0x0622c500
    Genresult DACOM_API CFXOrientedAppearance::DrawOrEnqueue()
    {
        ++g_DrawCounters[DRAW_COUNTER_ORIENTED];
        return CFXBillboardAppearance::DrawOrEnqueue();
    }

    // LocalTransform gives each particle's position offset and axes.
    void CFXOrientedAppearance::FillGeometry()
    {
        const float TINY_SCALE = 1e-11f;
        const bool frameLookup = UsesParticleFrames();
        const bool cameraFade = (m_Descriptor->Flags & APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE) != 0;
        const Vector camera = GetCameraInNodeSpace();
        const float scale = GetLODScale();
        TextureFrame frame;
        LoadSpriteFrame(&frame);
        int lastFrame = -1;
        for (const PooledParticle* particle = m_InstanceListHead; particle != nullptr; particle = particle->Next)
        {
            const float lifeShare = LifeShare(*particle);
            float alpha = (float)EvalRamp(m_Descriptor->AlphaRamp, lifeShare);
            const float sizeScale = (float)(EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale);
            const float height = (float)(EvalRamp(m_Descriptor->TexFrameRamp, lifeShare) * sizeScale);
            const float width = (float)(EvalRamp(m_Descriptor->AxisOverrideRamp, lifeShare) * sizeScale);
            if (alpha == 0.0f || sizeScale < TINY_SCALE)
                continue;

            Transform placement;
            if (m_Descriptor->LocalTransform->IsIdentity() == 0)
                m_Descriptor->LocalTransform->Evaluate(m_AppearanceOuterTime, lifeShare, &placement);
            else
                TransformSetIdentity(placement);
            const Vector position = particle->Pos + placement.translation;
            const Matrix& axes = placement.rotation;
            const Vector xAxis = {axes.e[0][0], axes.e[1][0], axes.e[2][0]};
            const Vector yAxis = {axes.e[0][1], axes.e[1][1], axes.e[2][1]};
            if (cameraFade)
            {
                const float facing =
                    1.0f - std::fabs(Dot(Cross(xAxis, yAxis), NormalizeOrY(camera - position)));
                if (!FadeByViewingAngle(facing, alpha) || alpha == 0.0f)
                    continue;
            }
            const unsigned long diffuse = ParticleDiffuse(lifeShare, alpha);
            if (frameLookup)
                UpdateParticleFrame(m_Descriptor->FrameRamp, lifeShare, lastFrame, &frame);

            const Vector right = xAxis * width;
            const Vector up = yAxis * height;
            const Vector corners[] = {position + right + up, position - right + up, position + right - up,
                                      position - right - up};
            SubmitQuad(g_OrientedDrawContext, corners, diffuse, frame, QuadTextureOrder::U_CHANGES_FIRST);
        }
    }

} // namespace AlchemyImpl
