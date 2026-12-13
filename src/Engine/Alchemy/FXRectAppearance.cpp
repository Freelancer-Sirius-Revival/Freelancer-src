// CFXRectAppearance: the node-local rectangle per particle, its update, spawn, bounds, draw
// and batch slots.
// Declared in FXRectAppearance.h.
//
// Retail: alchemy.dll.

#include "FXRectAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Decomp/BitCast.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cmath>
#include <cstdint>
#include <cstring>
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
        *out = m_LiveInstanceCount << 2;
        return GR_OK;
    }

    // Six indices per particle.
    // Retail: 0x0623b310
    Genresult DACOM_API CFXRectAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * 6;
        return GR_OK;
    }

    // The clone shares the prototype's billboard descriptor.
    // Retail: 0x06238050
    Genresult DACOM_API CFXRectAppearance::CloneNode(IDAComponent** out)
    {
        CFXRectAppearance* const node = new (std::nothrow) CFXRectAppearance(m_PrimaryIID, m_FactoryName);
        // The allocation fails when memory is exhausted; the caller reports the node as
        // not created.
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    CFXRectAppearance::~CFXRectAppearance() noexcept(false)
    {
    }

    // Update the texture frame, then apply fields before advancing the particles.
    // Retail: 0x06238780
    Genresult DACOM_API CFXRectAppearance::UpdateNode(float dt)
    {
        g_RectDrawContext.ResetPrimCounters();
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        const NameKey key = {"???", m_Descriptor->TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.GetHandle() == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) != 0)
        {
            const float position = (float)ForwardAppearanceSingleEval(
                m_Descriptor->CommonTexFrameRamp, m_AppearanceOuterTime, m_Age);
            if (m_Texture.GetFrameCount() != 1 && m_Texture.GetHandle() != -1)
            {
                const std::uint32_t span = m_Texture.GetFrameCount() - 1u;
                ITextureLibrary2* const library = g_TextureLibrary;
                const std::int64_t frame = (std::int64_t)((double)span * position);
                m_Texture.FetchFrame(library, (int)frame);
            }
        }
        else if (m_Texture.GetFrameCount() != 1)
            m_Texture.Advance(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, &g_PoolRect, dt);
        return GR_OK;
    }

    // Round the scale and length before the next callbacks, but retain the width
    // as double for the ordered max and radius. Distance uses a float-stored YZX sum.
    // Retail: 0x06238280
    Genresult DACOM_API CFXRectAppearance::GetBoundingSphere(float* outSphere)
    {
        const PooledParticle* head = m_InstanceListHead;
        if (head == nullptr)
            return GR_GENERIC;
        const float scale = (float)ForwardAppearanceSingleEval(
            m_Descriptor->EffectScaleRamp, m_AppearanceOuterTime, m_LODInput);
        const float firstInnerTime = (float)((double)head->InvDuration * head->Age);
        const float firstPrimary = (float)(ForwardAppearanceSingleEval(
            m_Descriptor->PrimarySizeRamp, m_AppearanceOuterTime, firstInnerTime) * scale);
        const float firstLength = (float)ForwardAppearanceSingleEval(
            m_Descriptor->TexFrameRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstWidth = ForwardAppearanceSingleEval(
            m_Descriptor->AxisOverrideRamp, m_AppearanceOuterTime, firstInnerTime);
        const double firstSide = (double)firstLength > firstWidth ? firstLength : firstWidth;
        const double firstRadius = firstSide * firstPrimary;
        outSphere[0] = head->Pos.x;
        outSphere[1] = head->Pos.y;
        outSphere[3] = (float)firstRadius;
        outSphere[2] = head->Pos.z;
        const PooledParticle* tail = m_InstanceListTail;
        if (head != tail)
        {
            const float tailInnerTime = (float)((double)head->InvDuration * head->Age);
            const float tailPrimary = (float)(ForwardAppearanceSingleEval(
                m_Descriptor->PrimarySizeRamp, m_AppearanceOuterTime, tailInnerTime) * scale);
            const float tailLength = (float)ForwardAppearanceSingleEval(
                m_Descriptor->TexFrameRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailWidth = ForwardAppearanceSingleEval(
                m_Descriptor->AxisOverrideRamp, m_AppearanceOuterTime, tailInnerTime);
            const double tailSide = (double)tailLength > tailWidth ? tailLength : tailWidth;
            const double tailRadius = tailSide * tailPrimary;
            float tailSphere[4];
            tailSphere[0] = tail->Pos.x;
            tailSphere[1] = tail->Pos.y;
            tailSphere[3] = (float)tailRadius;
            tailSphere[2] = tail->Pos.z;
            MergePerpRectBoundsSphere(outSphere, tailSphere, tailSphere[3],
                PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            const PooledParticle* particle = head->Next;
            for (; particle != tail; particle = particle->Next)
            {
                const float innerTime = (float)((double)particle->InvDuration * particle->Age);
                const float primary = (float)(ForwardAppearanceSingleEval(
                    m_Descriptor->PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
                const float length = (float)ForwardAppearanceSingleEval(
                    m_Descriptor->TexFrameRamp, m_AppearanceOuterTime, innerTime);
                const double width = ForwardAppearanceSingleEval(
                    m_Descriptor->AxisOverrideRamp, m_AppearanceOuterTime, innerTime);
                const double side = (double)length > width ? length : width;
                const double radius = side * primary;
                float sphere[4];
                sphere[0] = particle->Pos.x;
                sphere[1] = particle->Pos.y;
                sphere[3] = (float)radius;
                sphere[2] = particle->Pos.z;
                MergePerpRectBoundsSphere(outSphere, sphere, sphere[3],
                    PerpRectBoundsDistance::RECT_ROUNDED_YZX);
            }
        }
        const Vector localCenter = {outSphere[0], outSphere[1], outSphere[2]};
        Vector worldCenter;
        Shared3DMath()->TransformXform(worldCenter,
            m_NodeWorldXform,
            localCenter);
        float worldSphere[4];
        std::memcpy(worldSphere, &worldCenter, sizeof(worldCenter));
        worldSphere[3] = outSphere[3];
        std::memcpy(outSphere, worldSphere, sizeof(worldSphere));
        return GR_OK;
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

        if (g_Defaults.UseMaterialBatcher != 0)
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

        const unsigned long* const blend = m_Descriptor->BlendInfo;
        CallSetRenderState(g_RenderPipeline, D3DRS_SRCBLEND, (int)blend[0]);
        CallSetRenderState(g_RenderPipeline, D3DRS_DESTBLEND, (int)blend[1]);

        const unsigned long frameTexture = BitCast<unsigned long>(m_Texture.GetFrame()[TEXTURE_FRAME_HANDLE]);
        CallRenderPipelineSetTexture(g_RenderPipeline, 0, (int)frameTexture);

        Transform viewWorld;
        ComposeTransform(&viewWorld, GetDrawCameraTransform(), m_NodeWorldXform);
        CallRenderPipelineSetTransform(g_RenderPipeline, &viewWorld);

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
#pragma float_control(except, on, push)
    // Retail: 0x06238a70
    void CFXRectAppearance::FillGeometry()
    {
        const float TINY_LENGTH = 1e-6f;
        const float TINY_ALPHA = 0.0001f;
        const float SPEED_STRETCH = 0.03333f;
        const float FACING_CULL = 0.9848077f;      // cos 10 degrees
        const float FACING_FADE = 0.8660254f;      // cos 30 degrees
        const float FACING_FADE_SCALE = 8.418759f;  // 1 / (FACING_CULL - FACING_FADE)
        ++g_DrawCounters[DRAW_COUNTER_RECT];
        const PooledParticle* particle = m_InstanceListHead;
        const bool frameLookup = m_Texture.GetFrameCount() != 1 && (m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
        const bool stretch = (m_Descriptor->Flags & APP_FLAG_MOTION_BLUR) != 0;
        const bool centered = (m_Descriptor->Flags & APP_FLAG_CENTER_ON_POS) != 0;
        const bool viewFade = (m_Descriptor->Flags & APP_FLAG_VIEWING_ANGLE_FADE) != 0;
        Transform invNode;
        float inverseW;
        ComputeGeneralInverseTransform(m_NodeWorldXform,
            invNode, inverseW);
        float frameBlock[TEXTURE_FRAME_WORDS];
        std::memcpy(frameBlock, m_Texture.GetFrame(), sizeof(frameBlock));
        if ((m_Descriptor->Flags & APP_FLAG_FLIP_TEX_U) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[TEXTURE_FRAME_U1], sizeof(previous));
            frameBlock[TEXTURE_FRAME_U1] = (float)LoadAppearanceScalar(frameBlock[TEXTURE_FRAME_U0]);
            std::memcpy(&frameBlock[TEXTURE_FRAME_U0], &previous, sizeof(previous));
        }
        if ((m_Descriptor->Flags & APP_FLAG_FLIP_TEX_V) != 0)
        {
            std::uint32_t previous;
            std::memcpy(&previous, &frameBlock[TEXTURE_FRAME_V1], sizeof(previous));
            frameBlock[TEXTURE_FRAME_V1] = (float)LoadAppearanceScalar(frameBlock[TEXTURE_FRAME_V0]);
            std::memcpy(&frameBlock[TEXTURE_FRAME_V0], &previous, sizeof(previous));
        }
        std::int32_t lastFrame = -1;
        ICamera* const camera = g_DrawCookie;
        const Vector* const cameraPosition = camera->GetPosition();
        Vector localCamera;
        Shared3DMath()->TransformXform(localCamera, invNode, *cameraPosition);
        const float scale = static_cast<float>(ForwardAppearanceSingleEval(
            m_Descriptor->EffectScaleRamp, m_AppearanceOuterTime, m_LODInput));
        for (; particle != nullptr; particle = particle->Next)
        {
            const float innerTime = static_cast<float>((double)particle->InvDuration * particle->Age);
            float alpha = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->AlphaRamp, m_AppearanceOuterTime, innerTime));
            const float sizeScale = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->PrimarySizeRamp, m_AppearanceOuterTime, innerTime) * scale);
            const float length = static_cast<float>(ForwardAppearanceSingleEval(
                m_Descriptor->TexFrameRamp, m_AppearanceOuterTime, innerTime) * sizeScale);
            const float halfWidth = static_cast<float>((ForwardAppearanceSingleEval(
                m_Descriptor->AxisOverrideRamp, m_AppearanceOuterTime, innerTime) * sizeScale) * 0.5);
            // Only an ordered less-or-equal skips; unordered continues.
            if (length <= TINY_LENGTH || halfWidth <= TINY_LENGTH || alpha <= TINY_ALPHA)
                continue;
            Vector position;
            Vector velocity;
            position = particle->Pos;
            velocity = particle->Vel;
            const double velocitySquared = (((double)velocity.z * velocity.z) +
                ((double)velocity.y * velocity.y)) + ((double)velocity.x * velocity.x);
            const float velocitySeed = (float)velocitySquared;
            const std::int32_t velocityBits = BitCast<std::int32_t>(velocitySeed);
            const std::uint32_t velocityGuessBits = INV_SQRT_SEED - (std::uint32_t)(velocityBits >> 1);
            const float velocityGuess = BitCast<float>(velocityGuessBits);
            const double velocityInverse = (1.5 - ((((double)velocityGuess * velocityGuess) *
                velocitySquared) * 0.5)) * velocityGuess;
            const float speed = static_cast<float>(velocityInverse * velocitySquared);
            // Greater and unordered both normalize.
            if (!(speed <= TINY_LENGTH))
            {
                const double inverseSpeed = 1.0 / speed;
                velocity.x = static_cast<float>((double)velocity.x * inverseSpeed);
                velocity.y = static_cast<float>((double)velocity.y * inverseSpeed);
                velocity.z = static_cast<float>(inverseSpeed * velocity.z);
            }
            else
            {
                velocity = {0.0f, 1.0f, 0.0f};
            }
            Vector direction;
            direction.z = static_cast<float>((double)position.z - localCamera.z);
            direction.y = static_cast<float>((double)position.y - localCamera.y);
            direction.x = static_cast<float>((double)position.x - localCamera.x);
            if (viewFade)
            {
                const double directionSquared = (((double)direction.z * direction.z) +
                    ((double)direction.x * direction.x)) + ((double)direction.y * direction.y);
                const float directionSeed = (float)directionSquared;
                const std::int32_t directionBits = BitCast<std::int32_t>(directionSeed);
                const std::uint32_t directionGuessBits = INV_SQRT_SEED - (std::uint32_t)(directionBits >> 1);
                const float directionGuess = BitCast<float>(directionGuessBits);
                const double directionInverse = (1.5 - ((((double)directionGuess * directionGuess) *
                    directionSquared) * 0.5)) * directionGuess;
                const double directionLength = directionInverse * directionSquared;
                if (!(directionLength <= TINY_LENGTH))
                {
                    const double inverseDirection = 1.0 / directionLength;
                    direction.x = static_cast<float>((double)direction.x * inverseDirection);
                    direction.y = static_cast<float>((double)direction.y * inverseDirection);
                    direction.z = static_cast<float>(inverseDirection * direction.z);
                }
                else
                {
                    direction = {0.0f, 1.0f, 0.0f};
                }
                const double unroundedFacing = std::fabs((((double)direction.z * velocity.z) +
                    ((double)velocity.y * direction.y)) + ((double)direction.x * velocity.x));
                const float facing = (float)unroundedFacing;
                // Only an ordered greater skips, tested on the unrounded value.
                if (unroundedFacing > FACING_CULL)
                    continue;
                if (facing > FACING_FADE)
                {
                    const double fade = ((double)FACING_CULL - facing) * FACING_FADE_SCALE;
                    alpha = static_cast<float>(((double)alpha * fade) * fade);
                }
                if (alpha <= TINY_ALPHA)
                    continue;
            }
            const unsigned long color = ForwardAppearanceColorEval(
                m_Descriptor->ColorRamp, m_AppearanceOuterTime, innerTime);
            const std::int64_t alphaInteger = (std::int64_t)((double)alpha * 255.0f);
            const unsigned long diffuse = color | ((std::uint32_t)alphaInteger << 24);
            if (frameLookup)
            {
                const double framePosition = ForwardAppearanceSingleEval(
                    m_Descriptor->FrameRamp, m_AppearanceOuterTime, innerTime);
                const std::int32_t span = (std::int32_t)(m_Texture.GetFrameCount() - 1u);
                const std::int64_t frameInteger = (std::int64_t)(framePosition * span);
                const std::int32_t frame = (std::int32_t)frameInteger;
                if (frame != lastFrame)
                {
                    lastFrame = frame;
                    m_Texture.LookupFrame(frame, frameBlock);
                    if ((m_Descriptor->Flags & APP_FLAG_FLIP_TEX_U) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[TEXTURE_FRAME_U1], sizeof(previous));
                        frameBlock[TEXTURE_FRAME_U1] = (float)LoadAppearanceScalar(frameBlock[TEXTURE_FRAME_U0]);
                        std::memcpy(&frameBlock[TEXTURE_FRAME_U0], &previous, sizeof(previous));
                    }
                    if ((m_Descriptor->Flags & APP_FLAG_FLIP_TEX_V) != 0)
                    {
                        std::uint32_t previous;
                        std::memcpy(&previous, &frameBlock[TEXTURE_FRAME_V1], sizeof(previous));
                        frameBlock[TEXTURE_FRAME_V1] = (float)LoadAppearanceScalar(frameBlock[TEXTURE_FRAME_V0]);
                        std::memcpy(&frameBlock[TEXTURE_FRAME_V0], &previous, sizeof(previous));
                    }
                }
            }
            Vector p0;
            Vector p1;
            if (centered)
            {
                const double half = stretch ? (((double)speed * SPEED_STRETCH) + length) * 0.5 :
                    (double)length * 0.5;
                const float extentX = static_cast<float>((double)velocity.x * half);
                const float extentY = static_cast<float>((double)velocity.y * half);
                const float extentZ = static_cast<float>(half * velocity.z);
                p0.z = static_cast<float>((double)position.z - extentZ);
                p0.y = static_cast<float>((double)position.y - extentY);
                p0.x = static_cast<float>((double)position.x - extentX);
                p1.x = static_cast<float>((double)extentX + position.x);
                p1.y = static_cast<float>((double)extentY + position.y);
                p1.z = static_cast<float>((double)extentZ + position.z);
            }
            else
            {
                p0 = position;
                if (stretch)
                {
                    const double extent = ((double)speed * SPEED_STRETCH) + length;
                    const double extentX = (double)velocity.x * extent;
                    const float extentY = static_cast<float>(extent * velocity.y);
                    const float extentZ = static_cast<float>(extent * velocity.z);
                    p1.x = static_cast<float>(extentX + position.x);
                    p1.y = static_cast<float>((double)extentY + position.y);
                    p1.z = static_cast<float>((double)extentZ + position.z);
                }
                else
                {
                    const double extentX = (double)velocity.x * length;
                    const double extentY = (double)velocity.y * length;
                    const float extentZ = static_cast<float>((double)velocity.z * length);
                    p1.x = static_cast<float>(extentX + position.x);
                    p1.y = static_cast<float>(extentY + position.y);
                    p1.z = static_cast<float>((double)extentZ + position.z);
                }
            }
            const double normalX = ((double)direction.z * velocity.y) -
                ((double)velocity.z * direction.y);
            const float normalY = static_cast<float>(((double)velocity.z * direction.x) -
                ((double)direction.z * velocity.x));
            const double normalZ = ((double)direction.y * velocity.x) -
                ((double)direction.x * velocity.y);
            const double normalSquared = ((normalX * normalX) + ((double)normalY * normalY)) +
                (normalZ * normalZ);
            const float normalSeed = (float)normalSquared;
            const std::int32_t normalBits = BitCast<std::int32_t>(normalSeed);
            const std::uint32_t normalGuessBits = INV_SQRT_SEED - (std::uint32_t)(normalBits >> 1);
            const float normalGuess = BitCast<float>(normalGuessBits);
            const double normalInverse = (1.5 - ((((double)normalGuess * normalGuess) *
                normalSquared) * 0.5)) * normalGuess;
            const double normalLength = normalInverse * normalSquared;
            if (normalLength <= TINY_LENGTH)
                continue;
            const double widthScale = (double)halfWidth / normalLength;
            const float qx = static_cast<float>(widthScale * normalX);
            const float qy = static_cast<float>((double)normalY * widthScale);
            const float qz = static_cast<float>(normalZ * widthScale);
            AlDrawContext& context = g_RectDrawContext;
            // Vertex stores are written out below: skipped capacity paths do no coordinate arithmetic.
            unsigned short indexA;
            const double VA = frameBlock[TEXTURE_FRAME_V0];
            const double UA = frameBlock[TEXTURE_FRAME_U1];
            if ((long)context.VertCount > (long)context.GetRequestedVerts())
                indexA = (unsigned short)context.GetRequestedVerts();
            else
            {
                AlchemyVertex* const vertex = context.LockedVerts;
                vertex->x = static_cast<float>((double)p1.x - qx);
                vertex->Diffuse = diffuse;
                vertex->y = static_cast<float>((double)p1.y - qy);
                vertex->z = static_cast<float>((double)p1.z - qz);
                vertex->u = (float)UA;
                vertex->v = (float)VA;
                context.LockedVerts = vertex + 1;
                indexA = context.VertCount;
                context.VertCount = (unsigned short)(context.VertCount + 1);
            }
            unsigned short indexB;
            const double VB = frameBlock[TEXTURE_FRAME_V0];
            const double UB = frameBlock[TEXTURE_FRAME_U0];
            if ((long)context.VertCount > (long)context.GetRequestedVerts())
                indexB = (unsigned short)context.GetRequestedVerts();
            else
            {
                AlchemyVertex* const vertex = context.LockedVerts;
                vertex->x = static_cast<float>((double)qx + p1.x);
                vertex->Diffuse = diffuse;
                vertex->y = static_cast<float>((double)qy + p1.y);
                vertex->z = static_cast<float>((double)qz + p1.z);
                vertex->u = (float)UB;
                vertex->v = (float)VB;
                context.LockedVerts = vertex + 1;
                indexB = context.VertCount;
                context.VertCount = (unsigned short)(context.VertCount + 1);
            }
            unsigned short indexC;
            const double VC = frameBlock[TEXTURE_FRAME_V1];
            const double UC = frameBlock[TEXTURE_FRAME_U1];
            if ((long)context.VertCount > (long)context.GetRequestedVerts())
                indexC = (unsigned short)context.GetRequestedVerts();
            else
            {
                AlchemyVertex* const vertex = context.LockedVerts;
                vertex->x = static_cast<float>((double)p0.x - qx);
                vertex->Diffuse = diffuse;
                vertex->y = static_cast<float>((double)p0.y - qy);
                vertex->z = static_cast<float>((double)p0.z - qz);
                vertex->u = (float)UC;
                vertex->v = (float)VC;
                context.LockedVerts = vertex + 1;
                indexC = context.VertCount;
                context.VertCount = (unsigned short)(context.VertCount + 1);
            }
            unsigned short indexD;
            const double VD = frameBlock[TEXTURE_FRAME_V1];
            const double UD = frameBlock[TEXTURE_FRAME_U0];
            if ((long)context.VertCount > (long)context.GetRequestedVerts())
                indexD = (unsigned short)context.GetRequestedVerts();
            else
            {
                AlchemyVertex* const vertex = context.LockedVerts;
                vertex->x = static_cast<float>((double)p0.x + qx);
                vertex->Diffuse = diffuse;
                vertex->y = static_cast<float>((double)p0.y + qy);
                vertex->z = static_cast<float>((double)p0.z + qz);
                vertex->u = (float)UD;
                vertex->v = (float)VD;
                context.LockedVerts = vertex + 1;
                indexD = context.VertCount;
                context.VertCount = (unsigned short)(context.VertCount + 1);
            }
            StoreQuadIndices(context, indexA, indexB, indexC, indexD);
        }
    }

#pragma float_control(pop)

} // namespace AlchemyImpl
