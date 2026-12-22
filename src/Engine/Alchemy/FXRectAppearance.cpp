// CFXRectAppearance: the node-local rectangle per particle and its bounds.
// Declared in FXRectAppearance.h.
//
// Retail: alchemy.dll.

#include "FXRectAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace AlchemyImpl
{
    CFXRectAppearance::CFXRectAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &RECT_CLASS)
    {
    }

    CFXBillboardAppearance* CFXRectAppearance::NewNode() const
    {
        return new (std::nothrow) CFXRectAppearance(m_PrimaryIID, m_FactoryName);
    }

    // A particle's radius is the longer side of its rectangle.
    // Retail: 0x06238280
    Genresult DACOM_API CFXRectAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const float scale = GetLODScale();
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            const double length = EvalRamp(m_Descriptor->TexFrameRamp, lifeShare);
            const double width = EvalRamp(m_Descriptor->AxisOverrideRamp, lifeShare);
            return std::max<double>(length, width) * EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale;
        });
    }

    // Align each rectangle with its velocity. Motion blur adds length proportional to speed.
    // Centred rectangles extend in both directions; others start at the particle.
    // Retail: 0x06238a70
    void CFXRectAppearance::FillGeometry()
    {
        const float SPEED_STRETCH = 0.03333f;
        const float TINY_LENGTH = 1e-6f;
        const float TINY_ALPHA = 0.0001f;
        ++g_DrawCounters[DRAW_COUNTER_RECT];
        const bool frameLookup = UsesParticleFrames();
        const bool stretch = (m_Descriptor->Flags & APP_FLAG_MOTION_BLUR) != 0;
        const bool centered = (m_Descriptor->Flags & APP_FLAG_CENTER_ON_POS) != 0;
        const bool viewFade = (m_Descriptor->Flags & APP_FLAG_VIEWING_ANGLE_FADE) != 0;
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
            const float length = (float)(EvalRamp(m_Descriptor->TexFrameRamp, lifeShare) * sizeScale);
            const float halfWidth = (float)(EvalRamp(m_Descriptor->AxisOverrideRamp, lifeShare) * sizeScale * 0.5);
            if (length <= TINY_LENGTH || halfWidth <= TINY_LENGTH || alpha <= TINY_ALPHA)
                continue;

            const Vector& position = particle->Pos;
            const Vector direction = NormalizeOrY(particle->Vel);
            Vector view = position - camera;
            if (viewFade)
            {
                view = NormalizeOrY(view);
                if (!FadeByViewingAngle(std::fabs(Dot(view, direction)), alpha) || alpha <= TINY_ALPHA)
                    continue;
            }
            const unsigned long diffuse = ParticleDiffuse(lifeShare, alpha);
            if (frameLookup)
                UpdateParticleFrame(m_Descriptor->FrameRamp, lifeShare, lastFrame, &frame);

            // The rectangle turns its broad side to the camera; seen along its flight it has none.
            const Vector side = Cross(direction, view);
            const float sideLength = Length(side);
            if (sideLength <= TINY_LENGTH)
                continue;
            const Vector width = side * (halfWidth / sideLength);

            const float extent = stretch ? length + Length(particle->Vel) * SPEED_STRETCH : length;
            const Vector start = centered ? position - direction * (extent * 0.5f) : position;
            const Vector end = centered ? position + direction * (extent * 0.5f) : position + direction * extent;
            const Vector corners[] = {end - width, end + width, start - width, start + width};
            SubmitQuad(g_RectDrawContext, corners, diffuse, frame, QuadTextureOrder::U_CHANGES_FIRST);
        }
    }

} // namespace AlchemyImpl
