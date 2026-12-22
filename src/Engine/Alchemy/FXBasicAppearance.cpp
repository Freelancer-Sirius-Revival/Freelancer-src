// CFXBasicAppearance: the camera-facing quad or triangle per particle, its update, spawn,
// bounds, draw and batch slots.
// Declared in FXBasicAppearance.h.
//
// Retail: alchemy.dll.

#include "FXBasicAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <new>

namespace AlchemyImpl
{
    // Helpers local to this file.
    namespace
    {
        // ~1/30: the streak's backward shift per unit of camera-space speed along the
        // screen axis.
        const float STREAK_SHIFT_SCALE = 0.0333333f;

        // cos 30 degrees: half the side of an equilateral triangle in units of the distance
        // from its centre to a corner.
        const float TRIANGLE_HALF_SIDE = 0.8660254f;

        // A particle with a lower alpha is not drawn.
        const float MIN_ALPHA = 0.01f;

        // The texture positions of a triangle's three corners in the current frame.
        // APP_FLAG_TRI_TEXTURE: the frame's lower left half, otherwise a triangle that
        // stands on the frame's lower edge.
        void LoadTriangleUVs(unsigned long flags, const TextureFrame& frame, float (&u)[3], float (&v)[3])
        {
            const float TRI_TEXTURE_U[] = {0.0f, 0.0f, 1.0f};
            const float TRI_TEXTURE_V[] = {1.0f, 0.0f, 1.0f};
            const float CENTERED_U[] = {0.5f, 0.0f, 1.0f};
            const float CENTERED_V[] = {0.0f, 1.0f, 1.0f};
            const bool triTexture = (flags & APP_FLAG_TRI_TEXTURE) != 0;
            for (int corner = 0; corner < 3; ++corner)
            {
                u[corner] = frame.U0 + (triTexture ? TRI_TEXTURE_U : CENTERED_U)[corner] * (frame.U1 - frame.U0);
                v[corner] = frame.V0 + (triTexture ? TRI_TEXTURE_V : CENTERED_V)[corner] * (frame.V1 - frame.V0);
            }
        }
    } // namespace

    CFXBasicAppearance::CFXBasicAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &BASIC_CLASS)
    {
    }

    // Retail: 0x06215e80
    void CFXBasicAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildBasicDescriptorRamps);
    }

    // Four vertices per particle of the node's own live-instance count.
    // Retail: 0x06219520
    Genresult DACOM_API CFXBasicAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // Six indices per particle.
    // Retail: 0x06219540
    Genresult DACOM_API CFXBasicAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    // The basic constructor and InitAppearanceFromArchetype, then the set cache
    // (m_Descriptor here).
    // Retail: 0x06215d80
    Genresult DACOM_API CFXBasicAppearance::CloneNode(IDAComponent** out)
    {
        CFXBasicAppearance* const node = new (std::nothrow) CFXBasicAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        // The prototype cache is reloaded after initialization callbacks.
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // Apply the fields before integrating the particles for this frame.
    // Retail: 0x06216420
    Genresult DACOM_API CFXBasicAppearance::UpdateNode(float dt)
    {
        UpdateSpriteTexture(dt, &CAppearanceRampDescriptor::FrameRamp);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolBasic, dt);
        return GR_OK;
    }

    // Retail: 0x06216090
    Genresult DACOM_API CFXBasicAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const float scale = GetLODScale();
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            return EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale;
        });
    }

    // SpawnListParticle unchanged.
    // Retail: 0x06215f40
    Genresult DACOM_API CFXBasicAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        SpawnListParticle(&g_PoolBasic, spawn, age, duration);
        return GR_OK;
    }

    // Always returns GR_OK. With the batcher on the node is queued on batch list 0 instead
    // of drawn. Counts come from GetQueuedVertCount / GetQueuedIndexCount, and
    // APP_FLAG_QUAD_TEXTURE selects FillQuadGeometry over FillTriangleGeometry. The fills
    // produce camera-space vertices, so the modelview is identity.
    // Retail: 0x06217640
    Genresult DACOM_API CFXBasicAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.UseMaterialBatcher)
        {
            EnqueueAppearanceToList(BATCH_LIST_BASIC, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!g_BasicDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
            return GR_OK;

        ++g_DrawCounters[DRAW_COUNTER_BASIC];
        if ((m_Descriptor->Flags & APP_FLAG_QUAD_TEXTURE) != 0)
            FillQuadGeometry();
        else
            FillTriangleGeometry();

        // The rest is the same sequence as EndBatchedDraw.
        EndBatchedDraw();
        return GR_OK;
    }

    // Retail: 0x06217940
    Genresult DACOM_API CFXBasicAppearance::BeginBatchedDraw(unsigned long verts,
                                                           unsigned long indices)
    {
        return g_BasicDrawContext.Begin(D3DPT_TRIANGLELIST, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // Blend from the set's BlendInfo, texture from m_Texture's frame block, identity
    // modelview, draw.
    // Retail: 0x062193b0
    Genresult DACOM_API CFXBasicAppearance::EndBatchedDraw()
    {
        if (g_BasicDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];

        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);

        // The texture of m_Texture's current frame.
        RpTextureHandle* const frameTexture = m_Texture.GetFrame().Handle;
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);

        const Transform identityXform = {
            Matrix(1.0f, 0.0f, 0.0f,
                   0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f, 1.0f),
            {0.0f, 0.0f, 0.0f},
        };
        g_RenderPipeline->SetModelview(&identityXform);

        g_BasicDrawContext.Draw();
        return GR_OK;
    }

    // Counts the draw, then the same APP_FLAG_QUAD_TEXTURE dispatch as the immediate draw.
    // The batch flush calls it between BeginBatchedDraw and EndBatchedDraw.
    // Retail: 0x06217a60
    Genresult DACOM_API CFXBasicAppearance::FillBatchedGeometry()
    {
        ++g_DrawCounters[DRAW_COUNTER_BASIC];
        if ((m_Descriptor->Flags & APP_FLAG_QUAD_TEXTURE) != 0)
            FillQuadGeometry();
        else
            FillTriangleGeometry();
        return GR_OK;
    }

    // One quad per particle in front of the camera. With APP_FLAG_MOTION_BLUR the quad lies along
    // the particle's velocity as the camera sees it and its tail lags behind by STREAK_SHIFT_SCALE;
    // otherwise it is turned by the rotation ramp.
    // Retail: 0x06216550
    void CFXBasicAppearance::FillQuadGeometry()
    {
        const float scale = GetLODScale();
        if (scale == 0.0f)
            return;

        const bool frameLookup = UsesParticleFrames();
        const bool streak = (m_Descriptor->Flags & APP_FLAG_MOTION_BLUR) != 0;
        Transform const viewWorld = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        TextureFrame frame;
        LoadSpriteFrame(&frame);
        int lastFrame = -1;
        for (const PooledParticle* particle = m_InstanceListHead; particle != nullptr; particle = particle->Next)
        {
            Vector const center = TransformPoint(viewWorld, particle->Pos);
            if (center.z > 0.0f)
                continue;
            const float lifeShare = LifeShare(*particle);
            const float alpha = (float)EvalRamp(m_Descriptor->AlphaRamp, lifeShare);
            if (alpha < MIN_ALPHA)
                continue;
            const float size = (float)(EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale);
            const unsigned long diffuse = ParticleDiffuse(lifeShare, alpha);
            const float angle = (float)EvalRamp(m_Descriptor->TexFrameRamp, lifeShare);
            const float aspect = (float)EvalRamp(m_Descriptor->CommonTexFrameRamp, lifeShare);
            if (frameLookup)
                UpdateParticleFrame(m_Descriptor->AxisOverrideRamp, lifeShare, lastFrame, &frame);

            if (streak)
            {
                Vector const velocity = RotateVector(viewWorld.rotation, particle->Vel);
                const Vector direction = Normalize(Cross(Cross(center, velocity), center));
                const float shift = Dot(velocity, direction) * STREAK_SHIFT_SCALE;
                const Vector tail = {center.x - direction.x * shift, center.y - direction.y * shift, center.z};
                const Vector along = {direction.x * size, direction.y * size, 0.0f};
                const Vector across = {-along.y * aspect, along.x * aspect, 0.0f};
                const Vector corners[] = {tail - along - across, center + along - across, tail - along + across,
                                          center + along + across};
                SubmitQuad(g_BasicDrawContext, corners, diffuse, frame, QuadTextureOrder::V_CHANGES_FIRST);
            }
            else
            {
                const float cosine = std::cos(angle) * size;
                const float sine = std::sin(angle) * size;
                const Vector up = {sine, cosine, 0.0f};
                const Vector right = {cosine * aspect, -sine * aspect, 0.0f};
                const Vector corners[] = {center + up + right, center + up - right, center - up + right,
                                          center - up - right};
                SubmitQuad(g_BasicDrawContext, corners, diffuse, frame, QuadTextureOrder::U_CHANGES_FIRST);
            }
        }
    }

    // One equilateral triangle per particle, its corners twice the size away from the particle.
    // Also drawn for a scale of 0 and behind the camera.
    // Retail: 0x06216f20
    void CFXBasicAppearance::FillTriangleGeometry()
    {
        const bool frameLookup = UsesParticleFrames();
        Transform const viewWorld = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        TextureFrame frame;
        LoadSpriteFrame(&frame);
        float u[3];
        float v[3];
        LoadTriangleUVs(m_Descriptor->Flags, frame, u, v);
        const float scale = GetLODScale();
        int lastFrame = -1;
        for (const PooledParticle* particle = m_InstanceListHead; particle != nullptr; particle = particle->Next)
        {
            const float lifeShare = LifeShare(*particle);
            const float alpha = (float)EvalRamp(m_Descriptor->AlphaRamp, lifeShare);
            if (alpha < MIN_ALPHA)
                continue;
            const float size = (float)(EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale);
            Vector const center = TransformPoint(viewWorld, particle->Pos);
            const unsigned long diffuse = ParticleDiffuse(lifeShare, alpha);
            const float angle = (float)EvalRamp(m_Descriptor->TexFrameRamp, lifeShare);
            const float cosine = std::cos(angle);
            const float sine = std::sin(angle);
            if (frameLookup && UpdateParticleFrame(m_Descriptor->AxisOverrideRamp, lifeShare, lastFrame, &frame))
                LoadTriangleUVs(m_Descriptor->Flags, frame, u, v);

            const float radius = size * 2.0f;
            const Vector right = Vector{cosine, -sine, 0.0f} * (radius * TRIANGLE_HALF_SIDE);
            const Vector up = Vector{sine, cosine, 0.0f} * radius;
            const Vector corners[] = {center + right - up * 0.5f, center - right - up * 0.5f, center + up};
            unsigned short indices[3];
            for (int corner = 0; corner < 3; ++corner)
            {
                const Vector& pos = corners[corner];
                indices[corner] = g_BasicDrawContext.SubmitVertex(pos.x, pos.y, pos.z, diffuse, u[2 - corner],
                                                                  v[2 - corner]);
            }
            g_BasicDrawContext.SubmitTriangleIndices(indices[2], indices[1], indices[0]);
        }
    }

} // namespace AlchemyImpl
