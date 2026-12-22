// CFLBeamAppearance: the ribbon through the particle list, its update, spawn, bounds, draw
// state and batch slots.
// Declared in FLBeamAppearance.h.
//
// Retail: alchemy.dll.

#include "FLBeamAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Render/ICamera.h"

#include <algorithm>
#include <cstring>
#include <new>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The squared length a beam segment must exceed to give a ribbon direction.
        constexpr float MIN_SEGMENT_LENGTH_SQUARED = 0.01f;
    } // namespace

    // Helpers local to this file.
    namespace
    {
        // Whether two ring centres are far enough apart to draw the segment between them.
        bool IsLongSegment(const Vector& segment)
        {
            return Dot(segment, segment) > MIN_SEGMENT_LENGTH_SQUARED;
        }

        unsigned short SubmitBeamVertex(const Vector& pos, unsigned long diffuse, float u, float v)
        {
            return g_BeamDrawContext.SubmitVertex(pos.x, pos.y, pos.z, diffuse, u, v);
        }

        // The colour 0xAARRGGBB of {R, G, B} and alpha, each cut to an integer. The products are
        // double, so that no channel is rounded up to the next integer.
        unsigned long PackRingColor(const float* rgb, float alpha)
        {
            const int a = (int)((double)alpha * 255.0);
            const int r = (int)((double)rgb[0] * 255.0) & 0xff;
            const int g = (int)((double)rgb[1] * 255.0) & 0xff;
            const int b = (int)((double)rgb[2] * 255.0) & 0xff;
            return ((unsigned long)a << 24) | (unsigned long)(r << 16 | g << 8 | b);
        }
    } // namespace

    CFLBeamAppearance::CFLBeamAppearance(const char* primaryIID, const char* factoryName)
        : CFXBillboardAppearance(primaryIID, factoryName, &BEAM_CLASS), m_RibbonParity(false)
    {
    }

    // Retail: 0x06205000
    void CFLBeamAppearance::CreatePropertySet()
    {
        AdoptBillboardSet(&BuildBeamDescriptorRamps);
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x06204ef0
    Genresult DACOM_API CFLBeamAppearance::CloneNode(IDAComponent** out)
    {
        CFLBeamAppearance* const node = new (std::nothrow) CFLBeamAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // A full pool evicts its oldest item; the new item is then prepended (unlike the
    // billboards) and m_RibbonParity toggles. The prepend runs even when the allocation
    // failed.
    // Retail: 0x0620e430
    Genresult DACOM_API CFLBeamAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        // A pool of size 0 (FLBeamAppearance.poolSize = 0 in the Alchemy INI) has no particle
        // to evict or allocate; the spawn is dropped.
        if (g_PoolBeam.Capacity == 0)
            return GR_OK;
        if (g_PoolBeam.FreeCount == 0)
            EvictOldestListParticle(&g_PoolBeam);

        PooledParticle* const particle =
            static_cast<PooledParticle*>(g_PoolBeam.AllocItem());
        if (particle != nullptr)
        {
            particle->Pos = spawn->Pos;
            particle->Vel = spawn->Vel;
            particle->Appearance = this;
            particle->Age = age;
            particle->Duration = duration;
            particle->InvDuration = 1.0f / duration;
            ++m_LiveInstanceCount;
        }
        PrependParticleNode(&m_InstanceListHead, &m_InstanceListTail, particle);
        m_RibbonParity = !m_RibbonParity;
        return GR_OK;
    }

    // The beam's per-node update, reached from IAlchemy's update walk like every other
    // node's: the basic update without a frame step, then fields and integration. dt is
    // not clamped here.
    // Retail: 0x0620de30
    Genresult DACOM_API CFLBeamAppearance::UpdateNode(float dt)
    {
        m_Age += dt;
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const NameKey key = {TEX_NAME_UNKNOWN, m_Descriptor->TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.GetHandle() == FXTextureWrapper::NO_HANDLE)
            m_Texture.Resolve();
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolBeam, dt);
        return GR_OK;
    }

    // The sphere around one ring.
    BoundingSphere CFLBeamAppearance::GetRingSphere(const PooledParticle* p) const
    {
        const float t = p->InvDuration * p->Age;
        const double scale = m_Descriptor->EffectScaleRamp->Eval(m_AppearanceOuterTime, m_LODInput);
        const double size = m_Descriptor->PrimarySizeRamp->Eval(m_AppearanceOuterTime, t);
        const double width = m_Descriptor->TexFrameRamp->Eval(m_AppearanceOuterTime, t);
        return {p->Pos, (float)(width * size * scale * 0.5)};
    }

    // The sphere around the rings, in world space: the first, then the last, then those between
    // them.
    // Retail: 0x062050c0
    Genresult DACOM_API CFLBeamAppearance::GetBoundingSphere(BoundingSphere* outSphere)
    {
        const PooledParticle* const head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;

        BoundingSphere sphere = GetRingSphere(head);
        const PooledParticle* const tail = m_InstanceListTail;
        if (head != tail)
        {
            MergeBoundingSphere(sphere, GetRingSphere(tail));
            for (const PooledParticle* p = head->Next; p != tail; p = p->Next)
                MergeBoundingSphere(sphere, GetRingSphere(p));
        }
        outSphere->Radius = sphere.Radius;
        Shared3DMath()->TransformXform(outSphere->Center, m_NodeWorldXform, sphere.Center);
        return GR_OK;
    }

    // The basic draw's shape on batch list 3 and the beam draw context; the tail is the
    // same sequence as EndBatchedDraw.
    // Retail: 0x06205620
    Genresult DACOM_API CFLBeamAppearance::DrawOrEnqueue()
    {
        if (GetFirstInstanceParticle() == nullptr)
            return GR_OK;

        if (g_Defaults.UseMaterialBatcher)
        {
            EnqueueAppearanceToList(BATCH_LIST_BEAM, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (!g_BeamDrawContext.Begin(D3DPT_TRIANGLELIST, vertCount, indexCount))
            return GR_OK;

        FillRibbon();

        if (g_BeamDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];
        ApplyDrawState();
        g_BeamDrawContext.Draw();
        return GR_OK;
    }

    // Retail: 0x062069c0
    Genresult DACOM_API CFLBeamAppearance::BeginBatchedDraw(unsigned long verts,
                                                           unsigned long indices)
    {
        return g_BeamDrawContext.Begin(D3DPT_TRIANGLELIST, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // Retail: 0x062069e0
    Genresult DACOM_API CFLBeamAppearance::EndBatchedDraw()
    {
        if (g_BeamDrawContext.End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];
        ApplyDrawState();
        g_BeamDrawContext.Draw();
        return GR_OK;
    }

    // Retail: 0x06206a20
    Genresult DACOM_API CFLBeamAppearance::FillBatchedGeometry()
    {
        FillRibbon();
        return GR_OK;
    }

    // One ring per particle plus one for the cap (APP_FLAG_BEAM_DUPE_FIRST_PARTICLE).
    // Retail: 0x06206a30
    Genresult DACOM_API CFLBeamAppearance::GetQueuedVertCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * BEAM_RING_VERTEX_COUNT;
        *out = count;
        if ((GetAppearanceRampDescriptor()->Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + BEAM_RING_VERTEX_COUNT;
        return GR_OK;
    }

    // One ring per particle plus one for the cap.
    // Retail: 0x06206a70
    Genresult DACOM_API CFLBeamAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        unsigned long count = ResolveLiveInstanceCount() * BEAM_RING_INDEX_COUNT;
        *out = count;
        if ((GetAppearanceRampDescriptor()->Flags & APP_FLAG_BEAM_DUPE_FIRST_PARTICLE) == APP_FLAG_BEAM_DUPE_FIRST_PARTICLE)
            *out = count + BEAM_RING_INDEX_COUNT;
        return GR_OK;
    }

    // APP_FLAG_BEAM_LINE_APPEARANCE draws untextured in wireframe (fill mode 2), else
    // textured solid (3). The fill-mode saver is destroyed at the end of this function, so
    // the fill mode is restored before the caller's Draw.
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

        // Saves the fill mode and sets the new one; the destructor restores the saved one on
        // the normal exit and on unwind.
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

        Transform viewWorld;
        ICamera* const camera = g_DrawCookie;
        ComposeTransform(&viewWorld, camera->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&viewWorld);
    }

    // The first associated "FLBeamField" field pins the tip. False when there is none or when the
    // tip is not more than 0.1 from the head.
    bool CFLBeamAppearance::FindFieldTip(const Vector& headPos, Vector& outTip) const
    {
        for (unsigned long index = 0; index < m_FieldCount; ++index)
        {
            IGenericFx* const field = AsFXNode(m_AssociatedFields[index]);
            if (strcmp(field->GetFXFactoryName(), "FLBeamField") != 0)
                continue;

            Transform* fieldWorld = nullptr;
            field->GetNodeTransform(FX_TRANSFORM_WORLD, &fieldWorld);
            Shared3DMath()->TransformXform(outTip, *fieldWorld, -m_NodeWorldXform.translation);
            return IsLongSegment(headPos - outTip);
        }
        return false;
    }

    // The beam ribbon.
    //   Tip: the first associated field whose factory name is "FLBeamField" pins the tip
    //     (its transform applied to minus m_NodeWorldXform's translation) when it is more
    //     than 0.1 from the head; otherwise, with two or more particles and
    //     APP_FLAG_BEAM_DISABLE_PLACE_HOLDER clear, the tip is extrapolated back from the
    //     first segment by head.Age / (next.Age - head.Age).
    //   APP_FLAG_BEAM_DUPE_FIRST_PARTICLE draws a cap ring at the tip, with the head's width and
    //     colour; without it the tip replaces the position of the head's ring, and every later
    //     ring takes the position of the particle before its own.
    //   Rings follow every particle further than 0.1 from the last ring.
    // Both rails are always built. The UVs are m_Texture's frame, read without the
    // APP_FLAG_FLIP_TEX_U / V flips.
    // Retail: 0x06205720
    void CFLBeamAppearance::FillRibbon()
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
            // Two particles of the same age give no speed, so the tip is not extrapolated.
            if ((flags & APP_FLAG_BEAM_DISABLE_PLACE_HOLDER) == 0 && IsLongSegment(segment) && ageStep != 0.0f)
            {
                tip = head->Pos - segment * (head->Age / ageStep);
                haveTip = true;
            }
        }

        const Transform cameraXform = g_DrawCookie->GetTransform();
        Transform basis;
        ComposeTransform(&basis, &cameraXform, m_NodeWorldXform);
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

    // V alternates by the parity of ringIndex against m_RibbonParity.
    // Retail: 0x06205f00
    void CFLBeamAppearance::EvalRingParams(const PooledParticle* p, long ringIndex, float& outHalfWidth,
                                           unsigned long& outDiffuse, float& outV) const
    {
        const float t = p->InvDuration * p->Age;
        const double scale = m_Descriptor->EffectScaleRamp->Eval(m_AppearanceOuterTime, m_LODInput);
        const double size = m_Descriptor->PrimarySizeRamp->Eval(m_AppearanceOuterTime, t);
        const double width = m_Descriptor->TexFrameRamp->Eval(m_AppearanceOuterTime, t);
        outHalfWidth = (float)(width * size * scale * 0.5);

        const float alpha = (float)m_Descriptor->AlphaRamp->Eval(m_AppearanceOuterTime, t);
        float rgb[3];
        m_Descriptor->ColorRamp->EvalRGB(rgb, m_AppearanceOuterTime, t);
        outDiffuse = PackRingColor(rgb, alpha);

        const bool oddRing = (ringIndex & 1) != 0;
        outV = oddRing == m_RibbonParity ? m_Texture.GetFrame().V0 : m_Texture.GetFrame().V1;
    }

    // One ring of two rails (rail A along the view's first column, rail B along its
    // second), joined to the previous ring by two quads, or with APP_FLAG_QUAD_TEXTURE by
    // eight triangles around a centre vertex.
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

    // APP_FLAG_QUAD_TEXTURE: a vertex in the middle of the two rings, with the colour of the new
    // one and U = V = 0.5, and four triangles around it per rail; else one quad per rail.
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
