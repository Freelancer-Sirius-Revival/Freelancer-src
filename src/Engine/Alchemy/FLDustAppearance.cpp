// CFLDustAppearance: the camera-space dust streaks, their update, spawn, bounds and draw.
// Declared in FLDustAppearance.h.
//
// Retail: alchemy.dll.

#include "FLDustAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"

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
          m_LastDt(0.05f), m_LastCameraStep(0.0f)
    {
        FillIdentity3X3(&m_ViewXform.rotation);
        m_ViewXform.translation = {0.0f, 0.0f, 0.0f};
        m_LastCameraPos = {0.0f, 0.0f, 0.0f};
    }

    // The set comes from perp's builder.
    // Retail: 0x0620f6b0
    void CFLDustAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildPerpDescriptorRamps);
    }

    // Four vertices per particle of the node's own live-instance count.
    // Retail: 0x062125e0
    Genresult DACOM_API CFLDustAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // The same count contributes six indices per dust particle.
    // Retail: 0x06212600
    Genresult DACOM_API CFLDustAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x0620f600
    Genresult DACOM_API CFLDustAppearance::CloneNode(IDAComponent** out)
    {
        CFLDustAppearance* const node = new (std::nothrow) CFLDustAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // The basic update with dt also stored in m_LastDt.
    // Retail: 0x0620fb70
    Genresult DACOM_API CFLDustAppearance::UpdateNode(float dt)
    {
        m_LastDt = dt;
        UpdateSpriteTexture(dt, &CAppearanceRampDescriptor::AxisOverrideRamp);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolDust, dt);
        return GR_OK;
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
        Shared3DMath()->TransformXform(*lastViewPos, m_ViewXform, spawn->Pos);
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
                                        float fade, const TextureFrame& frame)
    {
        const float STREAK_SCALE = 0.035f;
        const float STREAK_MAX = 100.0f;
        const float TAIL_SCALE = 0.65f;
        const float HEAD_SCALE = 1.5384616f; // 1 / TAIL_SCALE
        const float MIN_ALPHA = 0.01f;

        const float lifeShare = LifeShare(*particle);
        const float alpha = (float)(EvalRamp(m_Descriptor->AlphaRamp, lifeShare) * fade);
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

    // Draw and fill in one; the camera-space view transform is kept in m_ViewXform. Streaks run
    // from the particle's previous camera position (LastViewPos, updated for every particle, drawn
    // or not). The tail stores m_LastCameraPos and m_LastCameraStep even when nothing was drawn.
    // Retail: 0x0620fcb0
    Genresult DACOM_API CFLDustAppearance::DrawOrEnqueue()
    {
        ++g_DrawCounters[DRAW_COUNTER_DUST];
        PooledParticle* particle = m_InstanceListHead;
        if (particle == nullptr)
            return GR_OK;

        const Transform* const cameraView = g_DrawCookie->GetViewTransform();
        ComposeTransform(&m_ViewXform, cameraView, m_NodeWorldXform);

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);

        const Vector cameraPos = *g_DrawCookie->GetPosition();
        Vector step;
        Shared3DMath()->TransformMatrix(step, cameraView->rotation, cameraPos - m_LastCameraPos);
        const float stepLength = Length(step);
        const float fade = ComputeFade(stepLength);

        if (g_DustDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
        {
            TextureFrame frame;
            LoadSpriteFrame(&frame);
            for (; particle != nullptr; particle = particle->Next)
            {
                Vector* lastView = &static_cast<PooledDustParticle*>(particle)->LastViewPos;
                Vector viewPos;
                Shared3DMath()->TransformXform(viewPos, m_ViewXform, particle->Pos);

                if (viewPos.z <= MAX_VIEW_Z && lastView->z <= MAX_VIEW_Z)
                    StoreStreak(static_cast<PooledDustParticle*>(particle), viewPos, fade, frame);

                *lastView = viewPos;
            }

            if (g_DustDrawContext.End() != 0)
            {
                ++g_DrawCounters[DRAW_COUNTER_BATCHES];
                g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
                g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);
                g_RenderPipeline->SetTextureStageTexture(0, m_Texture.GetFrame().Handle);
                Transform identity;
                FillIdentity3X3(&identity.rotation);
                identity.translation = {0.0f, 0.0f, 0.0f};
                g_RenderPipeline->SetModelview(&identity);
                g_DustDrawContext.Draw();
            }
        }

        m_LastCameraPos = cameraPos;
        m_LastCameraStep = stepLength;
        return GR_OK;
    }

} // namespace AlchemyImpl
