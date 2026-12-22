// Retail: alchemy.dll.

#include "FLBeamAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The square of the shortest segment that gives the ribbon a direction.
        constexpr float MIN_SEGMENT_LENGTH_SQUARED = 0.01f;
    } // namespace

    // Helpers local to this file.
    namespace
    {
        bool IsLongSegment(const Vector& segment)
        {
            return Dot(segment, segment) > MIN_SEGMENT_LENGTH_SQUARED;
        }

        unsigned short SubmitBeamVertex(const Vector& pos, unsigned long diffuse, float u, float v)
        {
            return g_BeamDrawContext.SubmitVertex(pos.x, pos.y, pos.z, diffuse, u, v);
        }

        unsigned long PackRingColor(const float* rgb, float alpha)
        {
            const int a = (int)((double)alpha * 255.0);
            const int r = (int)((double)rgb[0] * 255.0) & 0xff;
            const int g = (int)((double)rgb[1] * 255.0) & 0xff;
            const int b = (int)((double)rgb[2] * 255.0) & 0xff;
            return ((unsigned long)a << 24) | (unsigned long)(r << 16 | g << 8 | b);
        }
    } // namespace

    CFLBeamAppearance::CFLBeamAppearance()
        : CFXBillboardAppearance("FLBeamAppearance", &BEAM_CLASS), m_RibbonParity(false)
    {
    }

    CFXBillboardAppearance* CFLBeamAppearance::NewNode() const
    {
        return new (std::nothrow) CFLBeamAppearance();
    }

    // Retail: 0x0620e430
    Genresult DACOM_API CFLBeamAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        PooledParticle* const particle = CreateListParticle(&g_PoolBeam, spawn, age, duration);
        if (particle == nullptr)
            return GR_OK;
        PrependParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        m_RibbonParity = !m_RibbonParity;
        return GR_OK;
    }

    // The radius around a particle is half the width of its ring.
    // Retail: 0x062050c0
    Genresult DACOM_API CFLBeamAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const float scale = GetLODScale();
        return GetParticleBounds(outSphere, [&](float lifeShare) {
            return EvalRamp(m_Descriptor->TexFrameRamp, lifeShare) *
                   EvalRamp(m_Descriptor->PrimarySizeRamp, lifeShare) * scale * 0.5;
        });
    }

    // Retail: 0x06206a30
    Genresult DACOM_API CFLBeamAppearance::GetQueuedVertCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * BEAM_RING_VERTEX_COUNT;
        *out = count;
        if ((GetAppearanceRampDescriptor()->Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + BEAM_RING_VERTEX_COUNT;
        return GR_OK;
    }

    // Retail: 0x06206a70
    Genresult DACOM_API CFLBeamAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * BEAM_RING_INDEX_COUNT;
        *out = count;
        if ((GetAppearanceRampDescriptor()->Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + BEAM_RING_INDEX_COUNT;
        return GR_OK;
    }

    // With APP_FLAG_BEAM_LINE_APPEARANCE the ribbon is a wireframe without texture.
    // Retail: 0x06206850
    void CFLBeamAppearance::ApplyDrawState()
    {
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);

        int fillMode = 0;
        RpTextureHandle* texture = nullptr;
        if ((GetAppearanceRampDescriptor()->Flags & APP_FLAG_BEAM_LINE_APPEARANCE) == APP_FLAG_BEAM_LINE_APPEARANCE)
        {
            fillMode = D3DFILL_WIREFRAME;
        }
        else
        {
            texture = m_Texture.GetFrame().Handle;
            fillMode = D3DFILL_SOLID;
        }
        g_RenderPipeline->SetTextureStageTexture(0, texture);

        struct BeamFillModeState
        {
            IRenderPipeline* Pipeline;
            int Saved;
            BeamFillModeState(IRenderPipeline* pipeline, int fillMode)
                : Pipeline(pipeline)
            {
                Pipeline->GetRenderState(D3DRS_FILLMODE, &Saved);
                Pipeline->SetRenderState(D3DRS_FILLMODE, fillMode);
            }
            ~BeamFillModeState() noexcept(false)
            {
                Pipeline->SetRenderState(D3DRS_FILLMODE, Saved);
            }
        } savedFillMode(g_RenderPipeline, fillMode);

        ICamera* const camera = g_DrawCookie;
        Transform viewWorld = MultiplyTransforms(*camera->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);
    }

    // The position of the first beam field. False when there is none or when it is closer than 0.1
    // to the head.
    bool CFLBeamAppearance::FindFieldTip(const Vector& headPos, Vector& outTip) const
    {
        for (const ComReference<IGenericFx>& field : m_AssociatedFields)
        {
            if (strcmp(field.Pointer->GetFXFactoryName(), "FLBeamField") != 0)
                continue;

            Transform* fieldWorld = nullptr;
            field.Pointer->GetNodeTransform(FX_TRANSFORM_WORLD, &fieldWorld);
            outTip = TransformPoint(*fieldWorld, -m_NodeWorldXform.translation);
            return IsLongSegment(headPos - outTip);
        }
        return false;
    }

    // The ribbon goes from the newest particle, the head, to the oldest and leaves out particles
    // closer than 0.1 to the last ring. It begins at the tip: at a beam field, or without one where
    // a new particle would be by now (not with APP_FLAG_BEAM_DISABLE_PLACE_HOLDER).
    // With APP_FLAG_BEAM_DUPE_FIRST_PARTICLE the tip gets a ring of its own. Without it the head's
    // ring moves to the tip, and every later ring to the place of the one before it.
    // Retail: 0x06205720
    void CFLBeamAppearance::FillGeometry()
    {
        ++g_DrawCounters[DRAW_COUNTER_BEAM];

        const PooledParticle* const head = m_InstanceListHead;
        const unsigned long flags = m_Descriptor->Flags;
        Vector tip = {};
        bool haveTip = FindFieldTip(head->Pos, tip);
        if (!haveTip)
        {
            if (m_LiveInstanceCount < 2)
                return;
            const PooledParticle* const next = head->Next;
            const Vector segment = next->Pos - head->Pos;
            const float ageStep = next->Age - head->Age;
            // Two particles of the same age give no speed.
            if ((flags & APP_FLAG_BEAM_DISABLE_PLACE_HOLDER) == 0 && IsLongSegment(segment) && ageStep != 0.0f)
            {
                tip = head->Pos - segment * (head->Age / ageStep);
                haveTip = true;
            }
        }

        const Transform cameraXform = g_DrawCookie->GetTransform();
        Transform const basis = MultiplyTransforms(cameraXform, m_NodeWorldXform);
        BeamRingState state;
        state.Axes = basis.rotation;

        const bool capTip = haveTip && (flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) != 0;
        const bool tipReplacesHead = haveTip && !capTip;
        if (capTip)
            EmitRing(state, head, tip);
        EmitRing(state, head, tipReplacesHead ? tip : head->Pos);

        const PooledParticle* at = tipReplacesHead ? head : head->Next;
        for (const PooledParticle* p = head->Next; p != nullptr; p = p->Next, at = at->Next)
        {
            if (IsLongSegment(at->Pos - state.PrevPos))
                EmitRing(state, p, at->Pos);
        }
    }

    // Retail: 0x06205f00
    void CFLBeamAppearance::EvalRingParams(const PooledParticle* p, long ringIndex, float& outHalfWidth,
                                           unsigned long& outDiffuse, float& outV) const
    {
        const float t = LifeShare(*p);
        outHalfWidth = (float)(EvalRamp(m_Descriptor->TexFrameRamp, t) * EvalRamp(m_Descriptor->PrimarySizeRamp, t) *
                               GetLODScale() * 0.5);

        const float alpha = (float)EvalRamp(m_Descriptor->AlphaRamp, t);
        float rgb[3];
        m_Descriptor->ColorRamp->EvalRGB(rgb, m_AppearanceOuterTime, t);
        outDiffuse = PackRingColor(rgb, alpha);

        const bool oddRing = (ringIndex & 1) != 0;
        outV = oddRing == m_RibbonParity ? m_Texture.GetFrame().V0 : m_Texture.GetFrame().V1;
    }

    // Retail: 0x06206020
    void CFLBeamAppearance::EmitRing(BeamRingState& state, const PooledParticle* p, const Vector& pos)
    {
        float halfWidth;
        unsigned long diffuse;
        float v;
        EvalRingParams(p, state.Counter, halfWidth, diffuse, v);

        const TextureFrame& frame = m_Texture.GetFrame();
        unsigned short ring[RING_CORNER_COUNT];
        for (int rail = 0; rail < 2; ++rail)
        {
            const Vector axis = {state.Axes.e[0][rail], state.Axes.e[1][rail], state.Axes.e[2][rail]};
            const Vector side = axis * halfWidth;
            ring[2 * rail] = SubmitBeamVertex(pos - side, diffuse, frame.U0, v);
            ring[2 * rail + 1] = SubmitBeamVertex(pos + side, diffuse, frame.U1, v);
        }

        if (state.Counter > 0)
            JoinRing(state, pos, diffuse, ring);

        std::copy_n(ring, RING_CORNER_COUNT, state.Idx);
        state.PrevPos = pos;
        ++state.Counter;
    }

    // One quad per rail. With APP_FLAG_QUAD_TEXTURE, four triangles per rail around a vertex in the
    // middle of the two rings.
    void CFLBeamAppearance::JoinRing(const BeamRingState& state, const Vector& pos,
                                     unsigned long diffuse, const unsigned short* newIdx)
    {
        AlDrawContext& context = g_BeamDrawContext;
        const unsigned short* const oldIdx = state.Idx;
        if ((m_Descriptor->Flags & APP_FLAG_QUAD_TEXTURE) == 0)
        {
            context.SubmitQuadIndices(oldIdx[0], oldIdx[1], newIdx[0], newIdx[1]);
            context.SubmitQuadIndices(oldIdx[2], oldIdx[3], newIdx[2], newIdx[3]);
            return;
        }

        const unsigned short middle = SubmitBeamVertex((pos + state.PrevPos) * 0.5f, diffuse, 0.5f, 0.5f);
        for (int corner = 0; corner < RING_CORNER_COUNT; corner += 2)
        {
            context.SubmitTriangleIndices(oldIdx[corner], oldIdx[corner + 1], middle);
            context.SubmitTriangleIndices(oldIdx[corner + 1], newIdx[corner + 1], middle);
            context.SubmitTriangleIndices(newIdx[corner + 1], newIdx[corner], middle);
            context.SubmitTriangleIndices(newIdx[corner], oldIdx[corner], middle);
        }
    }

} // namespace AlchemyImpl
