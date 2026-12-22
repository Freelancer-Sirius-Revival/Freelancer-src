// CFXRectAppearance: the node-local rectangle per particle, its update, spawn, bounds, draw
// and batch slots.
// Declared in FXRectAppearance.h.
//
// Retail: alchemy.dll.

#include "FXRectAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace AlchemyImpl
{
    CFXRectAppearance::CFXRectAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &RECT_CLASS)
    {
    }

    // Retail: 0x06238150
    void CFXRectAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildRectDescriptorRamps);
    }

    // As basic's, four vertices per particle.
    // Retail: 0x0623b2f0
    Genresult DACOM_API CFXRectAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // Six indices per particle.
    // Retail: 0x0623b310
    Genresult DACOM_API CFXRectAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x06238050
    Genresult DACOM_API CFXRectAppearance::CloneNode(IDAComponent** out)
    {
        CFXRectAppearance* const node = new (std::nothrow) CFXRectAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // Update the texture frame, then apply fields before advancing the particles.
    // Retail: 0x06238780
    Genresult DACOM_API CFXRectAppearance::UpdateNode(float dt)
    {
        UpdateSpriteTexture(dt, &CAppearanceRampDescriptor::CommonTexFrameRamp);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolRect, dt);
        return GR_OK;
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

    // See CGenericFXObjectBase::SpawnListParticle.
    // Retail: 0x0623a2e0
    Genresult DACOM_API CFXRectAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        SpawnListParticle(&g_PoolRect, spawn, age, duration);
        return GR_OK;
    }

    // The same shape as the basic and perp draws; with the batcher on the node goes on
    // batch list 1. Returns GR_OK on every path.
    // Retail: 0x062388b0
    Genresult DACOM_API CFXRectAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.UseMaterialBatcher)
        {
            EnqueueAppearanceToList(BATCH_LIST_RECT, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!g_RectDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
            return GR_OK;

        FillGeometry();
        EndBatchedDraw();
        return GR_OK;
    }

    // Retail: 0x0623b140
    Genresult DACOM_API CFXRectAppearance::BeginBatchedDraw(unsigned long verts,
                                                          unsigned long indices)
    {
        return g_RectDrawContext.Begin(D3DPT_TRIANGLELIST, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // The vertices are node-local, so apply the camera and node transforms before drawing.
    // Retail: 0x0623b1a0
    Genresult DACOM_API CFXRectAppearance::EndBatchedDraw()
    {
        if (g_RectDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];

        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);
        g_RenderPipeline->SetTextureStageTexture(0, m_Texture.GetFrame().Handle);

        Transform viewWorld = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);

        g_RectDrawContext.Draw();
        return GR_OK;
    }

    // Retail: 0x0623b2a0
    Genresult DACOM_API CFXRectAppearance::FillBatchedGeometry()
    {
        FillGeometry();
        return GR_OK;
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
