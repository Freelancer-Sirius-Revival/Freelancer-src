// CFXOrientedAppearance: the quad in the node's local frame per particle, its update, spawn,
// bounds and draw.
// Declared in FXOrientedAppearance.h.
//
// Retail: alchemy.dll.

#include "FXOrientedAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace AlchemyImpl
{
    CFXOrientedAppearance::CFXOrientedAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &ORIENTED_CLASS)
    {
    }

    // Retail: 0x0622bcc0
    void CFXOrientedAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildOrientedDescriptorRamps);
    }

    // Four vertices per node-local particle.
    // Retail: 0x0622e950
    Genresult DACOM_API CFXOrientedAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // Six indices per node-local particle.
    // Retail: 0x0622e970
    Genresult DACOM_API CFXOrientedAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x0622bbc0
    Genresult DACOM_API CFXOrientedAppearance::CloneNode(IDAComponent** out)
    {
        CFXOrientedAppearance* const node = new (std::nothrow) CFXOrientedAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        // The prototype cache is reloaded after initialization callbacks.
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // Update the texture frame, then apply fields before advancing the particles.
    // Retail: 0x0622c3d0
    Genresult DACOM_API CFXOrientedAppearance::UpdateNode(float dt)
    {
        UpdateSpriteTexture(dt, &CAppearanceRampDescriptor::CommonTexFrameRamp);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolOriented, dt);
        return GR_OK;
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

    // See CGenericFXObjectBase::SpawnListParticle.
    // Retail: 0x0622bd80
    Genresult DACOM_API CFXOrientedAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        SpawnListParticle(&g_PoolOriented, spawn, age, duration);
        return GR_OK;
    }

    // The draw and fill in one, with no batcher branch; g_DrawCounters[DRAW_COUNTER_ORIENTED]
    // is bumped before the empty test. Particles with alpha == 0 or a size < 1e-11 are skipped.
    // LocalTransform gives each particle's position offset and axes.
    // Camera fade (APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE): F = 1 - |N . D| with
    // N = x axis x y axis and D the unit vector to the camera (FadeByViewingAngle).
    // Retail: 0x0622c500
    Genresult DACOM_API CFXOrientedAppearance::DrawOrEnqueue()
    {
        const float TINY_SCALE = 1e-11f;
        ++g_DrawCounters[DRAW_COUNTER_ORIENTED];
        if (m_InstanceListHead == nullptr)
            return GR_OK;
        const bool frameLookup = UsesParticleFrames();
        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!g_OrientedDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
            return GR_OK;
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
        if (g_OrientedDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);
        RpTextureHandle* const frameTexture = m_Texture.GetFrame().Handle;
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);
        Transform viewWorld = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);
        g_OrientedDrawContext.Draw();
        return GR_OK;
    }

} // namespace AlchemyImpl
