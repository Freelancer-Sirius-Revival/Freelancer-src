// Retail: alchemy.dll.

#include "FLDustAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // A particle is drawn when its last and its present position are this far in front of the
        // camera. The view looks along -z.
        constexpr float MAX_VIEW_Z = -1.0f;
        // The streak runs along the y axis of the view when the camera's motion is seen shorter
        // than this.
        constexpr float MIN_STREAK_PROJECTION = 0.025f;
    } // namespace

    // Retail: 0x0620f4e0
    CFLDustAppearance::CFLDustAppearance()
        : CFXBillboardAppearance("FLDustAppearance", &DUST_CLASS),
          m_LastDt(0.05f), m_LastCameraStep(0.0f), m_Fade(0.0f)
    {
        FillIdentity3X3(&m_ViewXform.rotation);
        m_ViewXform.translation = {0.0f, 0.0f, 0.0f};
        m_LastCameraPos = {0.0f, 0.0f, 0.0f};
    }

    CFXBillboardAppearance* CFLDustAppearance::NewNode() const
    {
        return new (std::nothrow) CFLDustAppearance();
    }

    // Retail: 0x0620fb70
    Genresult DACOM_API CFLDustAppearance::UpdateNode(float dt)
    {
        m_LastDt = dt;
        return CFXBillboardAppearance::UpdateNode(dt);
    }

    // Without the scale of Appearance_LODCurve, which the draw does not use either.
    // Retail: 0x0620f830
    Genresult DACOM_API CFLDustAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            return EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare);
        });
    }

    // The first streak starts at the place where the last draw would have shown the particle.
    // Retail: 0x06212700
    Genresult DACOM_API CFLDustAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        PooledParticle* const particle = SpawnListParticle(&g_ParticlePools[POOL_DUST], spawn, age, duration);
        if (particle != nullptr)
            static_cast<PooledDustParticle*>(particle)->LastViewPos = TransformPoint(m_ViewXform, spawn->Pos);
        return GR_OK;
    }

    // Dust is brightest when the camera moves with FADE_NEAR units per second. It fades out towards
    // standstill and FADE_FAR, and when the speed changes much from one frame to the next.
    float CFLDustAppearance::ComputeFade(float cameraStep) const
    {
        const float FADE_NEAR = 100.0f;
        const float FADE_FAR = 1200.0f;
        const float JERK_LOW = 20.0f;
        const float JERK_HIGH = 35.0f;
        const float speed = cameraStep / m_LastDt;
        const float jerk = std::fabs(m_LastCameraStep - cameraStep);
        // speed is not a number when nothing moved in a frame without duration.
        if (!(speed < FADE_FAR) || jerk >= JERK_HIGH)
            return 0.0f;

        const float distance =
            speed < FADE_NEAR ? 1.0f - speed / FADE_NEAR : (speed - FADE_NEAR) / (FADE_FAR - FADE_NEAR);
        const float fade = 1.0f - distance * distance;
        return jerk > JERK_LOW ? fade * (JERK_HIGH - jerk) / (JERK_HIGH - JERK_LOW) : fade;
    }

    // Along the way of the particle since the last draw, as the camera sees it.
    void CFLDustAppearance::StoreStreak(const PooledDustParticle* particle, const Vector& viewPos,
                                        const TextureFrame& frame)
    {
        const float STREAK_SCALE = 0.035f;
        const float STREAK_MAX = 100.0f;
        const float TAIL_SCALE = 0.65f;
        const float HEAD_SCALE = 1.5384616f; // 1 / TAIL_SCALE
        const float MIN_ALPHA = 0.01f;

        const float lifeShare = LifeShare(*particle);
        const float alpha = (float)(EvalRamp(m_Descriptor->AlphaRamp, lifeShare) * m_Fade);
        if (alpha <= MIN_ALPHA)
            return;

        const float halfSize = (float)(EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * 0.5);
        const Vector motion = viewPos - particle->LastViewPos;
        Vector direction = Normalize(Cross(Cross(viewPos, motion), viewPos));
        const float halfLength = Dot(motion, direction) * (STREAK_SCALE / m_LastDt) * 0.5f;
        if (halfLength < MIN_STREAK_PROJECTION)
            direction = {0.0f, 1.0f, 0.0f};

        const Vector reach = direction * (std::min<float>(halfLength, STREAK_MAX) + halfSize);
        const Vector side = {-direction.y * halfSize, direction.x * halfSize, 0.0f};
        const Vector corners[] = {viewPos - reach * HEAD_SCALE, viewPos + side, viewPos - side,
                                  viewPos + reach * TAIL_SCALE};
        SubmitQuad(s_DrawContext, corners, ParticleDiffuse(lifeShare, alpha), frame,
                   QuadTextureOrder::V_CHANGES_FIRST);
    }

    // Keeps the camera of this draw for the next one, also when nothing was drawn.
    // Retail: 0x0620fcb0
    Genresult DACOM_API CFLDustAppearance::DrawOrEnqueue()
    {
        ++g_DrawState.Counters[DRAW_COUNTER_DUST];
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        const Transform* const cameraView = g_DrawState.Camera->GetViewTransform();
        m_ViewXform = MultiplyTransforms(*cameraView, m_NodeWorldXform);

        const Vector cameraPos = *g_DrawState.Camera->GetPosition();
        Vector const step = RotateVector(cameraView->rotation, cameraPos - m_LastCameraPos);
        const float stepLength = Length(step);
        m_Fade = ComputeFade(stepLength);
        m_LastCameraPos = cameraPos;
        m_LastCameraStep = stepLength;
        return CFXBillboardAppearance::DrawOrEnqueue();
    }

    // LastViewPos is updated for every particle, drawn or not.
    void CFLDustAppearance::FillGeometry()
    {
        TextureFrame frame;
        LoadSpriteFrame(&frame);
        for (PooledParticle* item = m_InstanceListHead; item != nullptr; item = item->Next)
        {
            PooledDustParticle* const particle = static_cast<PooledDustParticle*>(item);
            Vector const viewPos = TransformPoint(m_ViewXform, particle->Pos);
            if (viewPos.z <= MAX_VIEW_Z && particle->LastViewPos.z <= MAX_VIEW_Z)
                StoreStreak(particle, viewPos, frame);
            particle->LastViewPos = viewPos;
        }
    }

} // namespace AlchemyImpl
