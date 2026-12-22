// CFXPerpAppearance: the quad perpendicular to each particle's velocity, its update, spawn,
// bounds, draw and batch slots.
// Declared in FXPerpAppearance.h.
//
// Retail: alchemy.dll.

#include "FXPerpAppearance.h"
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
        // Perp's spawn tail: the squared distance of the spawn velocity from +X, and its Y
        // and Z squares, are each compared against about 1.0e-6 (one step above the 1.0e-6
        // used by the draw).
        const float PERP_AXIS_PARALLEL_EPSILON = 1.0000001e-6f;

        // A size, an alpha or a speed up to this counts as zero.
        const float TINY_LENGTH = 1e-6f;

        // The direction a particle flies in. A particle at rest gets the y axis, or the x axis
        // when its quad already lies along y.
        Vector FlightDirection(const Vector& velocity, const Vector& quadAxis)
        {
            const float TINY_AXIS_SQUARED = 9.999999e-9f;
            if (Length(velocity) > TINY_LENGTH)
                return Normalize(velocity);
            const Vector yAxis = {0.0f, 1.0f, 0.0f};
            const Vector offset = yAxis - quadAxis;
            const bool axisIsY = offset.x * offset.x <= TINY_AXIS_SQUARED &&
                                 offset.y * offset.y <= TINY_AXIS_SQUARED &&
                                 offset.z * offset.z <= TINY_AXIS_SQUARED;
            return axisIsY ? Vector{1.0f, 0.0f, 0.0f} : yAxis;
        }

        // The direction across both the quad's axis and the flight. An axis that points exactly
        // along the flight gives none; the z axis, or for a flight across x the x axis, is then
        // used instead.
        Vector QuadSide(const Vector& quadAxis, const Vector& direction)
        {
            const Vector side = Cross(quadAxis, direction);
            if (Dot(side, side) != 0.0f)
                return Normalize(side);
            const Vector otherAxis = direction.x != 0.0f ? Vector{0.0f, 0.0f, 1.0f} : Vector{1.0f, 0.0f, 0.0f};
            return Normalize(Cross(otherAxis, direction));
        }
    } // namespace

    CFXPerpAppearance::CFXPerpAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &PERP_CLASS)
    {
    }

    // Retail: 0x06232b00
    void CFXPerpAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildPerpDescriptorRamps);
    }

    // As basic's, four vertices per particle.
    // Retail: 0x06235b90
    Genresult DACOM_API CFXPerpAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // Six indices per particle.
    // Retail: 0x06235bb0
    Genresult DACOM_API CFXPerpAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x06232a00
    Genresult DACOM_API CFXPerpAppearance::CloneNode(IDAComponent** out)
    {
        CFXPerpAppearance* const node = new (std::nothrow) CFXPerpAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // Update the texture frame, then apply fields before advancing the particles.
    // Retail: 0x06233040
    Genresult DACOM_API CFXPerpAppearance::UpdateNode(float dt)
    {
        UpdateSpriteTexture(dt, &CAppearanceRampDescriptor::AxisOverrideRamp);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolPerp, dt);
        return GR_OK;
    }

    // Retail: 0x06232cc0
    Genresult DACOM_API CFXPerpAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const float scale = GetLODScale();
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            return EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale;
        });
    }

    // CGenericFXObjectBase::SpawnListParticle, then seed the new tail's Axis. A velocity
    // within about 1.0e-6 (per squared component) of +X gets axis (0, 0, 1); any other
    // gets (1, 0, 0).
    // Retail: 0x06235db0
    Genresult DACOM_API CFXPerpAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        // No particle is spawned from a pool of size 0; the tail is then not the new one.
        if (SpawnListParticle(&g_PoolPerp, spawn, age, duration) == nullptr)
            return GR_OK;
        const Vector offset = spawn->Vel - Vector{1.0f, 0.0f, 0.0f};
        const bool alongX = offset.x * offset.x <= PERP_AXIS_PARALLEL_EPSILON &&
                            offset.y * offset.y <= PERP_AXIS_PARALLEL_EPSILON &&
                            offset.z * offset.z <= PERP_AXIS_PARALLEL_EPSILON;
        static_cast<PooledPerpParticle*>(m_InstanceListTail)->Axis =
            alongX ? Vector{0.0f, 0.0f, 1.0f} : Vector{1.0f, 0.0f, 0.0f};
        return GR_OK;
    }

    // The basic draw's shape, with batch list 2, g_PerpDrawContext and FillGeometry.
    // Returns GR_OK on every path.
    // Retail: 0x06233170
    Genresult DACOM_API CFXPerpAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.UseMaterialBatcher)
        {
            EnqueueAppearanceToList(BATCH_LIST_PERP, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!g_PerpDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
            return GR_OK;

        FillGeometry();

        // The rest is the same sequence as EndBatchedDraw.
        EndBatchedDraw();
        return GR_OK;
    }

    // Retail: 0x06235a40
    Genresult DACOM_API CFXPerpAppearance::BeginBatchedDraw(unsigned long verts,
                                                          unsigned long indices)
    {
        return g_PerpDrawContext.Begin(D3DPT_TRIANGLELIST, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // The fill wrote node-local vertices, so the modelview is camera * node. The immediate
    // draw runs the same sequence.
    // Retail: 0x06235a60
    Genresult DACOM_API CFXPerpAppearance::EndBatchedDraw()
    {
        if (g_PerpDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];

        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);

        RpTextureHandle* const frameTexture = m_Texture.GetFrame().Handle;
        g_RenderPipeline->SetTextureStageTexture(0, frameTexture);

        Transform viewWorld = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);

        g_PerpDrawContext.Draw();
        return GR_OK;
    }

    // Retail: 0x06235b40
    Genresult DACOM_API CFXPerpAppearance::FillBatchedGeometry()
    {
        FillGeometry();
        return GR_OK;
    }

    // Build each quad perpendicular to its velocity. Save the new axis for the next draw.
    // Retail: 0x06233330
    void CFXPerpAppearance::FillGeometry()
    {
        ++g_DrawCounters[DRAW_COUNTER_PERP];
        const bool frameLookup = UsesParticleFrames();
        const bool cameraFade = (m_Descriptor->Flags & APP_FLAG_VIEWING_ANGLE_FADE) != 0;
        const Vector camera = GetCameraInNodeSpace();
        const float scale = GetLODScale();
        TextureFrame frame;
        LoadSpriteFrame(&frame);
        int lastFrame = -1;

        for (PooledParticle* particle = m_InstanceListHead; particle != nullptr; particle = particle->Next)
        {
            const float lifeShare = LifeShare(*particle);
            float alpha = (float)EvalRamp(m_Descriptor->AlphaRamp, lifeShare);
            const float halfSize = (float)(EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale * 0.5);
            if (halfSize <= TINY_LENGTH || alpha <= TINY_LENGTH)
                continue;

            const Vector& position = particle->Pos;
            Vector& axis = static_cast<PooledPerpParticle*>(particle)->Axis;
            const Vector direction = FlightDirection(particle->Vel, axis);
            if (cameraFade)
            {
                const float facing = 1.0f - std::fabs(Dot(NormalizeOrY(camera - position), direction));
                if (!FadeByViewingAngle(facing, alpha) || alpha <= TINY_LENGTH)
                    continue;
            }
            const unsigned long diffuse = ParticleDiffuse(lifeShare, alpha);
            if (frameLookup)
                UpdateParticleFrame(m_Descriptor->TexFrameRamp, lifeShare, lastFrame, &frame);

            const Vector normal = QuadSide(axis, direction);
            axis = Cross(direction, normal);
            const Vector sum = (axis + normal) * halfSize;
            const Vector difference = (axis - normal) * halfSize;
            const Vector corners[] = {position + difference, position - sum, position + sum, position - difference};
            SubmitQuad(g_PerpDrawContext, corners, diffuse, frame, QuadTextureOrder::U_CHANGES_FIRST);
        }
    }

} // namespace AlchemyImpl
