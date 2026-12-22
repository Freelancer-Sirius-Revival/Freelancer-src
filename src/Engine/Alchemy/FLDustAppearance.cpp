// CFLDustAppearance: the camera-space dust streaks, their update, spawn, bounds and draw.
// Declared in FLDustAppearance.h.
//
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
        // A dust particle is drawn only when its position and its last position both lie
        // at least this far in front of the camera (view z at or below it).
        constexpr float MAX_VIEW_Z = -1.0f;
        // Below this projection of the camera motion the streak runs along the view y axis.
        constexpr float MIN_STREAK_PROJECTION = 0.025f;
    } // namespace

    // m_ViewXform starts as identity, m_LastDt at 0.05, the camera position and step at 0.
    // Retail: 0x0620f4e0
    CFLDustAppearance::CFLDustAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &DUST_CLASS),
          m_LastDt(0.05f), m_LastCameraStep(0.0f), m_Fade(0.0f)
    {
        FillIdentity3X3(&m_ViewXform.rotation);
        m_ViewXform.translation = {0.0f, 0.0f, 0.0f};
        m_LastCameraPos = {0.0f, 0.0f, 0.0f};
    }

    CFXBillboardAppearance* CFLDustAppearance::NewNode() const
    {
        return new (std::nothrow) CFLDustAppearance(m_PrimaryIID, m_FactoryName);
    }

    // Retail: 0x0620fb70
    Genresult DACOM_API CFLDustAppearance::UpdateNode(float dt)
    {
        m_LastDt = dt;
        return CFXBillboardAppearance::UpdateNode(dt);
    }

    // Without Appearance_LODCurve: the draw does not scale with it either.
    // Retail: 0x0620f830
    Genresult DACOM_API CFLDustAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            return EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare);
        });
    }

    // A full pool first evicts the oldest particle; then the spawn, and the tail's
    // LastViewPos gets the spawn point in camera space (m_ViewXform).
    // Retail: 0x06212700
    Genresult DACOM_API CFLDustAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        // A pool of size 0 (FLDustAppearance.poolSize = 0 in the Alchemy INI) has no particle
        // to evict or allocate; the spawn is dropped.
        if (g_PoolDust.Capacity == 0)
            return GR_OK;
        if (g_PoolDust.FreeCount == 0)
            EvictOldestListParticle(&g_PoolDust);

        PooledParticle* particle = static_cast<PooledParticle*>(g_PoolDust.AllocItem());
        if (particle == nullptr)
            return GR_OK;
        particle->Pos = spawn->Pos;
        particle->Vel = spawn->Vel;
        particle->Appearance = this;
        particle->Age = age;
        particle->Duration = duration;
        particle->InvDuration = 1.0f / duration;
        ++m_LiveInstanceCount;
        AppendParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);

        Vector* lastViewPos = &static_cast<PooledDustParticle*>(m_InstanceListTail)->LastViewPos;
        *lastViewPos = TransformPoint(m_ViewXform, spawn->Pos);
        return GR_OK;
    }

    // Dust is brightest when the camera moves with FADE_NEAR units per second and fades out
    // towards standstill and FADE_FAR. A jump of the distance per frame (cameraStep against
    // m_LastCameraStep) also fades it out, between JERK_LOW and JERK_HIGH.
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

    // One streak through viewPos, along the particle's way since the last draw as the camera
    // sees it.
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
        SubmitQuad(g_DustDrawContext, corners, ParticleDiffuse(lifeShare, alpha), frame,
                   QuadTextureOrder::V_CHANGES_FIRST);
    }

    // Keeps the view transform and the camera's position and step of this draw for the next one,
    // also when nothing was drawn. Also counts a draw of a node without particles.
    // Retail: 0x0620fcb0
    Genresult DACOM_API CFLDustAppearance::DrawOrEnqueue()
    {
        ++g_DrawCounters[DRAW_COUNTER_DUST];
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        const Transform* const cameraView = g_DrawCookie->GetViewTransform();
        m_ViewXform = MultiplyTransforms(*cameraView, m_NodeWorldXform);

        const Vector cameraPos = *g_DrawCookie->GetPosition();
        Vector const step = RotateVector(cameraView->rotation, cameraPos - m_LastCameraPos);
        const float stepLength = Length(step);
        m_Fade = ComputeFade(stepLength);
        m_LastCameraPos = cameraPos;
        m_LastCameraStep = stepLength;
        return CFXBillboardAppearance::DrawOrEnqueue();
    }

    // Streaks run from the particle's position in the last draw (LastViewPos, updated for every
    // particle, drawn or not).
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
