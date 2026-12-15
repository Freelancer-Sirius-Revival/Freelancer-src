// The billboard appearances' common part: the helpers the appearance sources share, the six
// billboard property classes with their tables, CFXBillboardPropertySet, CFXBillboardAppearance
// and the descriptor builders of the billboard sets. Declared in FXBillboardAppearance.h.
//
// Retail: alchemy.dll.

#include "FXBillboardAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Ramp.h"
#include "Decomp/BitCast.h"

#include <cstdint>
#include <cstring>

namespace AlchemyImpl
{
    // The original's compare raises INVALID for quiet NaNs and still treats unordered as
    // unequal. Plain != compiles to a quiet compare, so keep ordered relational comparisons.
    // Release /O2 reverses constant/field operands and x87 condition flags without this scope.
#pragma optimize("", off)
#pragma float_control(except, on, push)
    __declspec(noinline) bool IsNonzeroParticleField(const float& value)
    {
        return value <= 0.0f ? value < 0.0f : true;
    }

    // Perp/Rect frame flips convert only one side through x87; UV words may be sNaN/subnormal.
    __declspec(noinline) double LoadAppearanceScalar(const float& value)
    {
        return value;
    }

    // Perp's distance keeps the XYZ sum in double; Rect's inline YZX sum is rounded to
    // float.
    __declspec(noinline) void MergePerpRectBoundsSphere(float* sphere, const float* center,
        const float& radius, PerpRectBoundsDistance distanceKind)
    {
        const double differenceZ = (double)center[2] - sphere[2];
        const double differenceY = (double)center[1] - sphere[1];
        const double differenceX = (double)center[0] - sphere[0];
        float difference[3];
        difference[0] = (float)differenceX;
        difference[1] = (float)differenceY;
        difference[2] = (float)differenceZ;
        double lengthSquared;
        float roundedLengthSquared;
        if (distanceKind == PerpRectBoundsDistance::PERP_UNROUNDED_XYZ)
        {
            const double squareX = (double)difference[0] * difference[0];
            const double squareY = (double)difference[1] * difference[1];
            const double sumXy = squareX + squareY;
            const double squareZ = (double)difference[2] * difference[2];
            lengthSquared = sumXy + squareZ;
            roundedLengthSquared = (float)lengthSquared;
        }
        else
        {
            const double squareY = (double)difference[1] * difference[1];
            const double squareZ = (double)difference[2] * difference[2];
            const double sumYz = squareY + squareZ;
            const double squareX = (double)difference[0] * difference[0];
            roundedLengthSquared = (float)(sumYz + squareX);
            lengthSquared = roundedLengthSquared;
        }
        const double inverseLength = AppearanceInverseLength(lengthSquared, roundedLengthSquared);
        const double distance = inverseLength * lengthSquared;
        const float roundedDistance = (float)distance;
        // Each test below takes its branch only for an ordered result.
        if (distance + sphere[3] < radius)
        {
            std::memcpy(sphere, center, sizeof(float) * 3);
            sphere[3] = radius;
            return;
        }
        if ((double)radius + roundedDistance < sphere[3])
            return;
        const float newRadius = (float)(
            (((double)radius + sphere[3]) + roundedDistance) * 0.5);
        if (!((double)roundedDistance <= 1e-6))
        {
            const double inverseDistance = 1.0 / roundedDistance;
            difference[0] = (float)(inverseDistance * difference[0]);
            difference[1] = (float)(inverseDistance * difference[1]);
            difference[2] = (float)(inverseDistance * difference[2]);
            const float step = (float)((double)newRadius - sphere[3]);
            const double stepZ = (double)step * difference[2];
            const double stepY = (double)step * difference[1];
            const double stepX = (double)step * difference[0];
            float offset[3];
            offset[0] = (float)stepX;
            offset[1] = (float)stepY;
            offset[2] = (float)stepZ;
            sphere[0] = (float)((double)offset[0] + sphere[0]);
            sphere[1] = (float)((double)offset[1] + sphere[1]);
            sphere[2] = (float)((double)offset[2] + sphere[2]);
        }
        sphere[3] = newRadius;
    }
#pragma float_control(pop)
#pragma optimize("", on)

    // Pipeline calls CFXPerpAppearance::DrawOrEnqueue makes: SetTextureStageTexture and
    // SetModelview.
    void CallRenderPipelineSetTexture(IRenderPipeline* pipeline, int stage, int handle)
    {
        if (pipeline == nullptr)
            return;
        pipeline->SetTextureStageTexture(
            stage, reinterpret_cast<void*>((ptrdiff_t)handle));
    }

    void CallRenderPipelineSetTransform(IRenderPipeline* pipeline, const Transform* xform)
    {
        if (pipeline == nullptr || xform == nullptr)
            return;
        pipeline->SetModelview(xform);
    }

    namespace
    {
        // Copy one UV endpoint bit for bit. Only the other passes through a float load.
        void FlipAxis(float& loaded, float& copied)
        {
            const std::uint32_t bits = BitCast<std::uint32_t>(copied);
            copied = (float)LoadAppearanceScalar(loaded);
            BitCopy(loaded, bits);
        }

        void FlipFrame(unsigned long flags, float* frameBlock, bool loadEnd)
        {
            if ((flags & APP_FLAG_FLIP_TEX_U) != 0)
            {
                if (loadEnd)
                    FlipAxis(frameBlock[TEXTURE_FRAME_U1], frameBlock[TEXTURE_FRAME_U0]);
                else
                    FlipAxis(frameBlock[TEXTURE_FRAME_U0], frameBlock[TEXTURE_FRAME_U1]);
            }
            if ((flags & APP_FLAG_FLIP_TEX_V) != 0)
            {
                if (loadEnd)
                    FlipAxis(frameBlock[TEXTURE_FRAME_V1], frameBlock[TEXTURE_FRAME_V0]);
                else
                    FlipAxis(frameBlock[TEXTURE_FRAME_V0], frameBlock[TEXTURE_FRAME_V1]);
            }
        }
    } // namespace

    // The billboard lists use the opposite winding to SubmitQuadIndices.
    void StoreQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                          unsigned short i2, unsigned short i3)
    {
        context.SubmitQuadIndices(i3, i2, i1, i0);
    }

    // ---- The property sets' tables ----
    // Types and helpers local to this file.
    namespace
    {
        typedef CAppearanceRampDescriptor CSet;

        // Bool tables (GetPropBool and SetPropBool test the same hashes in the same order).
        const DescriptorFlagBit BASIC_FLAGS[] = {
            {0xF863872E, APP_FLAG_TRI_TEXTURE},         {0xF87B5FD5, APP_FLAG_QUAD_TEXTURE},
            {0xE91467F1, APP_FLAG_MOTION_BLUR},         {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},           {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit RECT_FLAGS[] = {
            {0xFB7958C1, APP_FLAG_CENTER_ON_POS},        {0xE91467F1, APP_FLAG_MOTION_BLUR},
            {0xF9FEBF0D, APP_FLAG_VIEWING_ANGLE_FADE},   {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},           {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit PERP_FLAGS[] = {
            {0xF9FEBF0D, APP_FLAG_VIEWING_ANGLE_FADE},
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit ORIENTED_FLAGS[] = {
            {0xF9FEBF0D, APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE},
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit DUST_FLAGS[] = {
            {0xE2F60EEB, APP_FLAG_USE_COMMON_TEX_FRAME},
            {0xF3D52EE4, APP_FLAG_FLIP_TEX_U},
            {0xE8DC7F5E, APP_FLAG_FLIP_TEX_V},
        };
        // Hashes 0x03503B61 / 0xE2F60EEB / 0x0ABE0402 share the tail that reads 0 or leaves
        // Flags alone and returns GR_OK.
        const DescriptorFlagBit BEAM_FLAGS[] = {
            {0x08508C35u, APP_FLAG_BEAM_DISABLE_PLACE_HOLDER}, {0xE8B8CDE7, APP_FLAG_BEAM_DUPE_FIRST_PARTICLE},
            {0x1C65B7B9u, APP_FLAG_BEAM_LINE_APPEARANCE},     {0xF87B5FD5, APP_FLAG_QUAD_TEXTURE},
            {0x03503B61u, 0x0},   {0xE2F60EEB, 0x0},
            {0x0ABE0402u, 0x0},
        };

        // GetPropSingleRampRamp tables.
        const BillboardRampSlot BASIC_SINGLE_RAMPS[] = {
            {0x04FC9016u, &CSet::AlphaRamp},
            {0xF7C2EBA9, &CSet::PrimarySizeRamp},
            {0x05DB630Eu, &CSet::TexFrameRamp},
            {0x015A6F47u, &CSet::AxisOverrideRamp},
            {0xE0E97650, &CSet::CommonTexFrameRamp},
        };
        const BillboardRampSlot RECT_SINGLE_RAMPS[] = {
            {0x04FC9016u, &CSet::AlphaRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xE48DDAE2, &CSet::TexFrameRamp},
            {0x1266735Fu, &CSet::AxisOverrideRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };
        const BillboardRampSlot PERP_SINGLE_RAMPS[] = {
            {0x04FC9016u, &CSet::AlphaRamp},
            {0xF7C2EBA9, &CSet::PrimarySizeRamp},
            {0x015A6F47u, &CSet::TexFrameRamp},
        };
        const BillboardRampSlot ORIENTED_SINGLE_RAMPS[] = {
            {0x04FC9016u, &CSet::AlphaRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xF267B8E1, &CSet::TexFrameRamp},
            {0xFA03992F, &CSet::AxisOverrideRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };
        const BillboardRampSlot BEAM_SINGLE_RAMPS[] = {
            {0x04FC9016u, &CSet::AlphaRamp},
            {0xFBA203B8, &CSet::PrimarySizeRamp},
            {0xE48DDAE2, &CSet::CommonTexFrameRamp},
            {0x1266735Fu, &CSet::TexFrameRamp},
            {0x015A6F47u, &CSet::FrameRamp},
        };

        // GetPropAnimatedSingleRamp tables: BasicApp_CommonTexFrame in all six, handed out
        // from a field that differs by class.
        const BillboardRampSlot BASIC_ANIMATED_RAMPS[] = {{0xF52B8DD5, &CSet::FrameRamp}};
        const BillboardRampSlot COMMON_TEX_FRAME_ANIMATED_RAMPS[] = {
            {0xF52B8DD5, &CSet::CommonTexFrameRamp}};
        const BillboardRampSlot AXIS_OVERRIDE_ANIMATED_RAMPS[] = {
            {0xF52B8DD5, &CSet::AxisOverrideRamp}};

        // The class tables, walked after the base table.
        const NodePropertyRow BASIC_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_TriTexture", 0xF863872E, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_QuadTexture", 0xF87B5FD5, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_MotionBlur", 0xE91467F1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_HToVAspect", 0xE0E97650, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_Rotate", 0x05DB630EU, FX_PROP_SINGLE_RAMP_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow RECT_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_MotionBlur", 0xE91467F1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_CenterOnPos", 0xFB7958C1, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Length", 0xE48DDAE2, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Width", 0x1266735FU, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow PERP_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow ORIENTED_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", 0xF9FEBF0D, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", 0xF0004D58, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Height", 0xF267B8E1, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Width", 0xFA03992F, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow DUST_PROPERTY_ROWS[] = {
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", 0xF7C2EBA9, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", 0xE2F60EEB, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", 0xF52B8DD5, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", 0xF3D52EE4, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", 0xE8DC7F5E, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow BEAM_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", 0x0C53B008U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_Color", 0x048767E8U, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", 0x04FC9016U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", 0xFBA203B8, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1000.0f},
            {"RectApp_Width", 0x1266735FU, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1001.0f},
            {"BasicApp_TexName", 0x1BA23359U, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", 0x1506EB6CU, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_TexFrame", 0x015A6F47U, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_QuadTexture", 0xF87B5FD5, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DisablePlaceHolder", 0x08508C35U, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DupeFirstParticle", 0xE8B8CDE7, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_LineAppearance", 0x1C65B7B9U, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        template <typename T, unsigned long n>
        constexpr unsigned long CountOf(const T (&)[n])
        {
            return n;
        }

        // The billboard sets' shared hashes.
        const unsigned long BILLBOARD_TEX_NAME_HASH = 0x1BA23359;
        const unsigned long BILLBOARD_BLEND_INFO_HASH = 0x1506EB6C;
        const unsigned long BILLBOARD_COLOR_HASH = 0x048767E8;

        // The transform property hashes for which GetPropTransform hands out
        // LocalTransform: the oriented set's MeshApp_ParticleTransform, and the beam set's,
        // whose name is not known.
        const unsigned long ORIENTED_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
        const unsigned long BEAM_TRANSFORM_HASH = 0x0BA0B3BB;
    } // namespace

    // GetPropTransform: basic / rect / perp / dust use the base getter alone; oriented
    // (ORIENTED_PARTICLE_TRANSFORM_HASH) and beam (BEAM_TRANSFORM_HASH) hand out
    // LocalTransform first.
    const BillboardPropertyClass BASIC_CLASS = {
        BASIC_FLAGS, CountOf(BASIC_FLAGS), BASIC_SINGLE_RAMPS, CountOf(BASIC_SINGLE_RAMPS),
        BASIC_ANIMATED_RAMPS, CountOf(BASIC_ANIMATED_RAMPS), 0, BASIC_PROPERTY_ROWS};
    const BillboardPropertyClass RECT_CLASS = {
        RECT_FLAGS, CountOf(RECT_FLAGS), RECT_SINGLE_RAMPS, CountOf(RECT_SINGLE_RAMPS),
        COMMON_TEX_FRAME_ANIMATED_RAMPS, CountOf(COMMON_TEX_FRAME_ANIMATED_RAMPS), 0,
        RECT_PROPERTY_ROWS};
    const BillboardPropertyClass PERP_CLASS = {
        PERP_FLAGS, CountOf(PERP_FLAGS), PERP_SINGLE_RAMPS, CountOf(PERP_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS), 0,
        PERP_PROPERTY_ROWS};
    const BillboardPropertyClass ORIENTED_CLASS = {
        ORIENTED_FLAGS, CountOf(ORIENTED_FLAGS), ORIENTED_SINGLE_RAMPS,
        CountOf(ORIENTED_SINGLE_RAMPS), COMMON_TEX_FRAME_ANIMATED_RAMPS,
        CountOf(COMMON_TEX_FRAME_ANIMATED_RAMPS), ORIENTED_PARTICLE_TRANSFORM_HASH,
        ORIENTED_PROPERTY_ROWS};
    const BillboardPropertyClass DUST_CLASS = {
        DUST_FLAGS, CountOf(DUST_FLAGS), PERP_SINGLE_RAMPS, CountOf(PERP_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS), 0,
        DUST_PROPERTY_ROWS};
    const BillboardPropertyClass BEAM_CLASS = {
        BEAM_FLAGS, CountOf(BEAM_FLAGS), BEAM_SINGLE_RAMPS, CountOf(BEAM_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS), BEAM_TRANSFORM_HASH,
        BEAM_PROPERTY_ROWS};

    // The name every texture key and the TexName getter hand out.
    const char TEX_NAME_UNKNOWN[] = "???";

    // ---- CFXBillboardPropertySet ----

    CFXBillboardPropertySet::CFXBillboardPropertySet(const BillboardPropertyClass* propertyClass)
        : m_PropertyClass(propertyClass)
    {
    }

    // The first row with the hash wins; the setter tests the value's low byte. A row with
    // mask 0 reads 0 and ignores a set.
    // Retail: 0x06215930
    Genresult DACOM_API CFXBillboardPropertySet::GetPropBool(unsigned long hash, unsigned char* out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->Flags[index];
            if (row.Hash != hash)
                continue;
            *out = (Flags & row.Mask) != 0 ? 1 : 0;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x06215a00
    Genresult DACOM_API CFXBillboardPropertySet::SetPropBool(unsigned long hash, unsigned char value)
    {
        for (unsigned long index = 0; index < m_PropertyClass->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_PropertyClass->Flags[index];
            if (row.Hash != hash)
                continue;
            if (value != 0)
                Flags |= row.Mask;
            else
                Flags &= ~row.Mask;
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // Retail: 0x06218b60
    Genresult DACOM_API CFXBillboardPropertySet::GetPropPair(unsigned long hash, unsigned long* out2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        out2[0] = BlendInfo[0];
        out2[1] = BlendInfo[1];
        return GR_OK;
    }

    // Set the source and destination blend factors in draw order.
    // Retail: 0x06218b90
    Genresult DACOM_API CFXBillboardPropertySet::SetPropPair(unsigned long hash,
                                                             const unsigned long* in2)
    {
        if (hash != BILLBOARD_BLEND_INFO_HASH)
            return GR_ALE_CREATE_FAIL;
        BlendInfo[0] = in2[0];
        BlendInfo[1] = in2[1];
        return GR_OK;
    }

    // Only the CRC is kept, so TexName reads back as "???".
    // Retail: 0x06218c60
    Genresult DACOM_API CFXBillboardPropertySet::GetPropName(unsigned long hash, const char** out)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            *out = TEX_NAME_UNKNOWN;
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropName(hash, out);
    }

    // Retail: 0x06218c90
    Genresult DACOM_API CFXBillboardPropertySet::SetPropName(unsigned long hash, const char* text)
    {
        if (hash == BILLBOARD_TEX_NAME_HASH)
        {
            TextureCRC = DACOM_CRC::GetCRC32(text);
            return GR_OK;
        }
        return CFXNodePropertySet::SetPropName(hash, text);
    }

    // Retail: 0x06218bf0
    Genresult DACOM_API CFXBillboardPropertySet::GetPropColorRampRamp(unsigned long hash,
                                                                      IRampColorRamp** out)
    {
        if (hash != BILLBOARD_COLOR_HASH)
            return GR_ALE_CREATE_FAIL;
        *out = ColorRamp;
        (*out)->AddRef();
        return GR_OK;
    }

    // Past the last case it falls back to the base getter (Appearance_LODCurve).
    // Retail: 0x06215b50
    Genresult DACOM_API CFXBillboardPropertySet::GetPropSingleRampRamp(unsigned long hash,
                                                                       INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->SingleRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->SingleRamps[index];
            if (slot.Hash != hash)
                continue;
            *out = this->*slot.Field;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXAppearancePropertySet::GetPropSingleRampRamp(hash, out);
    }

    // Retail: 0x06215900
    Genresult DACOM_API CFXBillboardPropertySet::GetPropAnimatedSingleRamp(unsigned long hash,
                                                                           INestedSingleRamp** out)
    {
        for (unsigned long index = 0; index < m_PropertyClass->AnimatedRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_PropertyClass->AnimatedRamps[index];
            if (slot.Hash != hash)
                continue;
            *out = this->*slot.Field;
            (*out)->AddRef();
            return GR_OK;
        }
        return GR_ALE_CREATE_FAIL;
    }

    // LocalTransform first, then the base getter. Only beam and oriented have a copy of
    // their own; the address is beam's.
    // Retail: 0x0620db40
    Genresult DACOM_API CFXBillboardPropertySet::GetPropTransform(unsigned long hash,
                                                                  IAnimatedTransform** out)
    {
        if (m_PropertyClass->LocalTransformHash != 0 && hash == m_PropertyClass->LocalTransformHash)
        {
            *out = LocalTransform;
            (*out)->AddRef();
            return GR_OK;
        }
        return CFXNodePropertySet::GetPropTransform(hash, out);
    }

    // The base table first; a non-zero result is returned, else the class table.
    // Retail: 0x06218cd0
    int DACOM_API CFXBillboardPropertySet::EnumerateProps(NodePropertyRowCallback callback,
                                                          void* context)
    {
        const int result = CFXNodePropertySet::EnumerateProps(callback, context);
        if (result != 0)
            return result;
        return WalkPropertyRows(m_PropertyClass->Rows, callback, context);
    }

    // ---- CFXBillboardAppearance ----

    CFXBillboardAppearance::CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                                                   const BillboardPropertyClass* propertyClass)
        : CGenericFXObjectBase(primaryIID, factoryName), m_PropertyClass(propertyClass)
    {
    }

    // The draws read the set through m_Descriptor, the creators' cache of the set pointer.
    void CFXBillboardAppearance::OnPropertySetChanged()
    {
        m_Descriptor = static_cast<CAppearanceRampDescriptor*>(m_PropertySet);
    }

    // The six billboard creators' shared body: a new set, the class's builder, then the
    // shared adoption tail (Release the old set, store and AddRef, Release the creation
    // reference).
    void CFXBillboardAppearance::AdoptBillboardSet(void (*build)(CAppearanceRampDescriptor&))
    {
        CFXBillboardPropertySet* const set = new CFXBillboardPropertySet(m_PropertyClass);
        build(*set);
        AdoptPropertySet(set);
    }

    void CFXBillboardAppearance::UpdateSpriteTexture(float dt, INestedSingleRamp* CAppearanceRampDescriptor::*commonFrame)
    {
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;

        const NameKey key = {TEX_NAME_UNKNOWN, m_Descriptor->TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.GetHandle() == -1)
            m_Texture.Resolve();
        if ((m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0)
        {
            if (m_Texture.GetFrameCount() != 1)
                m_Texture.Advance(dt);
            return;
        }

        // Common frames follow the node's age. Per-particle frames follow each particle's lifetime.
        const float position = (float)ForwardAppearanceSingleEval(
            m_Descriptor->*commonFrame, m_AppearanceOuterTime, m_Age);
        if (m_Texture.GetFrameCount() != 1 && m_Texture.GetHandle() != -1)
        {
            const std::uint32_t span = m_Texture.GetFrameCount() - 1u;
            const std::int64_t frame = (std::int64_t)((double)span * position);
            m_Texture.FetchFrame(g_TextureLibrary, (int)frame);
        }
    }

    bool CFXBillboardAppearance::UsesParticleFrames() const
    {
        return m_Texture.GetFrameCount() != 1 && (m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
    }

    void CFXBillboardAppearance::LoadSpriteFrame(float* frameBlock) const
    {
        std::memcpy(frameBlock, m_Texture.GetFrame(), TEXTURE_FRAME_WORDS * sizeof(float));
        FlipFrame(m_Descriptor->Flags, frameBlock, false);
    }

    bool CFXBillboardAppearance::UpdateParticleFrame(INestedSingleRamp* ramp, const float& innerTime,
                                                    int& lastFrame, float* frameBlock)
    {
        const double position = ForwardAppearanceSingleEval(ramp, m_AppearanceOuterTime, innerTime);
        const std::int32_t span = (std::int32_t)(m_Texture.GetFrameCount() - 1u);
        const int frame = (int)(std::int64_t)(position * span);
        if (frame == lastFrame)
            return false;

        lastFrame = frame;
        m_Texture.LookupFrame(frame, frameBlock);
        // Only Perp and Oriented reverse which UV endpoint gets converted on a frame change.
        const bool loadEnd = m_PropertyClass == &PERP_CLASS || m_PropertyClass == &ORIENTED_CLASS;
        FlipFrame(m_Descriptor->Flags, frameBlock, loadEnd);
        return true;
    }

    unsigned long CFXBillboardAppearance::ParticleDiffuse(const float& innerTime, float alpha) const
    {
        const unsigned long color = ForwardAppearanceColorEval(m_Descriptor->ColorRamp, m_AppearanceOuterTime, innerTime);
        const std::int64_t alphaByte = (std::int64_t)((double)alpha * 255.0);
        return color | ((unsigned long)alphaByte << 24);
    }

    // ---- The six billboard set builders ----
    // Each runs CFXAppearancePropertySet's constructor first (the Appearance_LODCurve
    // ramp), zeroes Flags, TextureCRC and its ramp slots, seeds BlendInfo {5, 2}
    // (CAppearanceRampDescriptor's constructor), then builds ColorRamp (a CRampColorRamp of
    // {0.8, 0.8, 0.8}) and its own list; each step first releases what its slot holds (the
    // set is new: nothing). Nested scalar ramps are one-key CRampSingleRamps unless noted.
    // The colour ramp comes first in all six.
    static void BuildDescriptorHead(CAppearanceRampDescriptor& descriptor)
    {
        const float grey[3] = {0.8f, 0.8f, 0.8f};
        MakeRampColorRamp(grey, &descriptor.ColorRamp);
    }

    // Basic uses TexFrameRamp for rotation and CommonTexFrameRamp for aspect ratio.
    // Retail: 0x06215570
    void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.AlphaRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.CommonTexFrameRamp);
        descriptor.Flags = 0;
    }

    // Also the ramp part of BuildOrientedDescriptorRamps.
    // Retail: 0x06237840
    void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.AlphaRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.AxisOverrideRamp);
        MakeRampSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.CommonTexFrameRamp);
        descriptor.Flags = 0;
    }

    // Perp's builder; the dust builder of the original builds the same set.
    // Retail: 0x062323a0
    void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.AlphaRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(0.0f, &descriptor.TexFrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        descriptor.Flags = 0;
    }

    // The rect list, then a fresh CFXAnimatedTransform stored with an AddRef. The original
    // keeps the construction reference (no Release), so the count ends at 2 and one is never
    // released; here it is released once after the store, as the beam builder does.
    // Retail: 0x0622b3e0
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildRectDescriptorRamps(descriptor);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.LocalTransform);
        descriptor.LocalTransform = transform;
        transform->AddRef();
        transform->Release();
    }

    // Unlike the original's oriented builder, the transform is released once after the
    // store, so the descriptor holds the only reference.
    // Retail: 0x06204670
    void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildDescriptorHead(descriptor);
        MakeRampSingleRamp(1.0f, &descriptor.AlphaRamp);
        MakeRampSingleRamp(1.0f, &descriptor.PrimarySizeRamp);
        MakeRampSingleRamp(1.0f, &descriptor.CommonTexFrameRamp);
        MakeRampSingleRamp(1.0f, &descriptor.TexFrameRamp);
        MakeRampSingleRamp(0.0f, &descriptor.FrameRamp);
        MakeAnimatedSingleRamp(0.0f, &descriptor.AxisOverrideRamp);
        CFXAnimatedTransform* transform = new CFXAnimatedTransform();
        ReleaseDescriptorSlot(descriptor.LocalTransform);
        descriptor.LocalTransform = transform;
        transform->AddRef();
        transform->Release();
        descriptor.Flags = APP_FLAG_QUAD_TEXTURE;
    }

} // namespace AlchemyImpl
