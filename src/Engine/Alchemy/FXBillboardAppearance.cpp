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
#include "Render/ICamera.h"

#include <cstdint>
#include <cstring>

namespace AlchemyImpl
{
    // The compare raises INVALID for quiet NaNs and still treats unordered as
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
    __declspec(noinline) void MergePerpRectBoundsSphere(BoundingSphere* sphere,
        const Vector& center, const float& radius, PerpRectBoundsDistance distanceKind)
    {
        const double differenceZ = (double)center.z - sphere->Center.z;
        const double differenceY = (double)center.y - sphere->Center.y;
        const double differenceX = (double)center.x - sphere->Center.x;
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
        if (distance + sphere->Radius < radius)
        {
            sphere->Center = center;
            sphere->Radius = radius;
            return;
        }
        if ((double)radius + roundedDistance < sphere->Radius)
            return;
        const float newRadius = (float)(
            (((double)radius + sphere->Radius) + roundedDistance) * 0.5);
        if (!((double)roundedDistance <= BOUNDS_MERGE_MIN_DISTANCE))
        {
            const double inverseDistance = 1.0 / roundedDistance;
            difference[0] = (float)(inverseDistance * difference[0]);
            difference[1] = (float)(inverseDistance * difference[1]);
            difference[2] = (float)(inverseDistance * difference[2]);
            const float step = (float)((double)newRadius - sphere->Radius);
            const double stepZ = (double)step * difference[2];
            const double stepY = (double)step * difference[1];
            const double stepX = (double)step * difference[0];
            float offset[3];
            offset[0] = (float)stepX;
            offset[1] = (float)stepY;
            offset[2] = (float)stepZ;
            sphere->Center.x = (float)((double)offset[0] + sphere->Center.x);
            sphere->Center.y = (float)((double)offset[1] + sphere->Center.y);
            sphere->Center.z = (float)((double)offset[2] + sphere->Center.z);
        }
        sphere->Radius = newRadius;
    }
#pragma float_control(pop)
#pragma optimize("", on)

    // Pipeline calls CFXPerpAppearance::DrawOrEnqueue makes: SetTextureStageTexture and
    // SetModelview.
    void CallRenderPipelineSetTexture(IRenderPipeline* pipeline, int stage, RpTextureHandle* handle)
    {
        if (pipeline == nullptr)
            return;
        pipeline->SetTextureStageTexture(stage, handle);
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

        void FlipFrame(unsigned long flags, TextureFrame* frameBlock, bool loadEnd)
        {
            if ((flags & APP_FLAG_FLIP_TEX_U) != 0)
            {
                if (loadEnd)
                    FlipAxis(frameBlock->U1, frameBlock->U0);
                else
                    FlipAxis(frameBlock->U0, frameBlock->U1);
            }
            if ((flags & APP_FLAG_FLIP_TEX_V) != 0)
            {
                if (loadEnd)
                    FlipAxis(frameBlock->V1, frameBlock->V0);
                else
                    FlipAxis(frameBlock->V0, frameBlock->V1);
            }
        }
    } // namespace

    void SubmitQuad(AlDrawContext& context, const Vector (&corners)[QUAD_VERTEX_COUNT],
                    unsigned long diffuse, const TextureFrame& frame, QuadTextureOrder order)
    {
        unsigned short indices[QUAD_VERTEX_COUNT];
        for (unsigned long corner = 0; corner < QUAD_VERTEX_COUNT; ++corner)
        {
            const bool firstHalf = corner < 2;
            const bool even = (corner & 1) == 0;
            const bool atU1 = order == QuadTextureOrder::U_CHANGES_FIRST ? even : firstHalf;
            const bool atV0 = order == QuadTextureOrder::U_CHANGES_FIRST ? firstHalf : even;
            const Vector& pos = corners[corner];
            indices[corner] = context.SubmitVertex(pos.x, pos.y, pos.z, diffuse, atU1 ? frame.U1 : frame.U0,
                                                   atV0 ? frame.V0 : frame.V1);
        }
        // The opposite winding to SubmitQuadIndices.
        context.SubmitQuadIndices(indices[3], indices[2], indices[1], indices[0]);
    }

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

        // The property hashes of the billboard sets, with the property names of the class
        // tables below.
        const unsigned long BASIC_TRI_TEXTURE_HASH = 0xF863872E;           // BasicApp_TriTexture
        const unsigned long BASIC_QUAD_TEXTURE_HASH = 0xF87B5FD5;          // BasicApp_QuadTexture
        const unsigned long BASIC_MOTION_BLUR_HASH = 0xE91467F1;           // BasicApp_MotionBlur
        const unsigned long BILLBOARD_COLOR_HASH = 0x048767E8;             // BasicApp_Color
        const unsigned long BASIC_ALPHA_HASH = 0x04FC9016;                 // BasicApp_Alpha
        const unsigned long BASIC_SIZE_HASH = 0xF7C2EBA9;                  // BasicApp_Size
        const unsigned long BASIC_H_TO_V_ASPECT_HASH = 0xE0E97650;         // BasicApp_HToVAspect
        const unsigned long BASIC_ROTATE_HASH = 0x05DB630E;                // BasicApp_Rotate
        const unsigned long BILLBOARD_TEX_NAME_HASH = 0x1BA23359;          // BasicApp_TexName
        const unsigned long BILLBOARD_BLEND_INFO_HASH = 0x1506EB6C;        // BasicApp_BlendInfo
        const unsigned long BASIC_USE_COMMON_TEX_FRAME_HASH = 0xE2F60EEB;  // BasicApp_UseCommonTexFrame
        const unsigned long BASIC_TEX_FRAME_HASH = 0x015A6F47;             // BasicApp_TexFrame
        const unsigned long BASIC_COMMON_TEX_FRAME_HASH = 0xF52B8DD5;      // BasicApp_CommonTexFrame
        const unsigned long BASIC_FLIP_TEX_U_HASH = 0xF3D52EE4;            // BasicApp_FlipTexU
        const unsigned long BASIC_FLIP_TEX_V_HASH = 0xE8DC7F5E;            // BasicApp_FlipTexV
        const unsigned long RECT_CENTER_ON_POS_HASH = 0xFB7958C1;          // RectApp_CenterOnPos
        const unsigned long RECT_VIEWING_ANGLE_FADE_HASH = 0xF9FEBF0D;     // RectApp_ViewingAngleFade
        const unsigned long RECT_SCALE_HASH = 0xFBA203B8;                  // RectApp_Scale
        const unsigned long RECT_LENGTH_HASH = 0xE48DDAE2;                 // RectApp_Length
        const unsigned long RECT_WIDTH_HASH = 0x1266735F;                  // RectApp_Width
        const unsigned long ORIENTED_HEIGHT_HASH = 0xF267B8E1;             // OrientedApp_Height
        const unsigned long ORIENTED_WIDTH_HASH = 0xFA03992F;              // OrientedApp_Width
        const unsigned long BEAM_DISABLE_PLACE_HOLDER_HASH = 0x08508C35;   // BeamApp_DisablePlaceHolder
        const unsigned long BEAM_DUPE_FIRST_PARTICLE_HASH = 0xE8B8CDE7;    // BeamApp_DupeFirstParticle
        const unsigned long BEAM_LINE_APPEARANCE_HASH = 0x1C65B7B9;        // BeamApp_LineAppearance

        // The transform property hashes for which GetPropTransform hands out
        // LocalTransform: the oriented set's MeshApp_ParticleTransform, and the beam set's,
        // whose name is not known.
        const unsigned long ORIENTED_PARTICLE_TRANSFORM_HASH = 0xF0004D58;
        const unsigned long BEAM_TRANSFORM_HASH = 0x0BA0B3BB;

        // Bool tables (GetPropBool and SetPropBool test the same hashes in the same order).
        const DescriptorFlagBit BASIC_FLAGS[] = {
            {BASIC_TRI_TEXTURE_HASH, APP_FLAG_TRI_TEXTURE},         {BASIC_QUAD_TEXTURE_HASH, APP_FLAG_QUAD_TEXTURE},
            {BASIC_MOTION_BLUR_HASH, APP_FLAG_MOTION_BLUR},         {BASIC_USE_COMMON_TEX_FRAME_HASH, APP_FLAG_USE_COMMON_TEX_FRAME},
            {BASIC_FLIP_TEX_U_HASH, APP_FLAG_FLIP_TEX_U},           {BASIC_FLIP_TEX_V_HASH, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit RECT_FLAGS[] = {
            {RECT_CENTER_ON_POS_HASH, APP_FLAG_CENTER_ON_POS},        {BASIC_MOTION_BLUR_HASH, APP_FLAG_MOTION_BLUR},
            {RECT_VIEWING_ANGLE_FADE_HASH, APP_FLAG_VIEWING_ANGLE_FADE},   {BASIC_USE_COMMON_TEX_FRAME_HASH, APP_FLAG_USE_COMMON_TEX_FRAME},
            {BASIC_FLIP_TEX_U_HASH, APP_FLAG_FLIP_TEX_U},           {BASIC_FLIP_TEX_V_HASH, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit PERP_FLAGS[] = {
            {RECT_VIEWING_ANGLE_FADE_HASH, APP_FLAG_VIEWING_ANGLE_FADE},
            {BASIC_USE_COMMON_TEX_FRAME_HASH, APP_FLAG_USE_COMMON_TEX_FRAME},
            {BASIC_FLIP_TEX_U_HASH, APP_FLAG_FLIP_TEX_U},
            {BASIC_FLIP_TEX_V_HASH, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit ORIENTED_FLAGS[] = {
            {RECT_VIEWING_ANGLE_FADE_HASH, APP_FLAG_ORIENTED_VIEWING_ANGLE_FADE},
            {BASIC_USE_COMMON_TEX_FRAME_HASH, APP_FLAG_USE_COMMON_TEX_FRAME},
            {BASIC_FLIP_TEX_U_HASH, APP_FLAG_FLIP_TEX_U},
            {BASIC_FLIP_TEX_V_HASH, APP_FLAG_FLIP_TEX_V},
        };
        const DescriptorFlagBit DUST_FLAGS[] = {
            {BASIC_USE_COMMON_TEX_FRAME_HASH, APP_FLAG_USE_COMMON_TEX_FRAME},
            {BASIC_FLIP_TEX_U_HASH, APP_FLAG_FLIP_TEX_U},
            {BASIC_FLIP_TEX_V_HASH, APP_FLAG_FLIP_TEX_V},
        };
        // Hashes 0x03503B61 (name not known), BASIC_USE_COMMON_TEX_FRAME_HASH and 0x0ABE0402
        // (name not known) share the tail that reads 0 or leaves Flags alone and returns GR_OK.
        const DescriptorFlagBit BEAM_FLAGS[] = {
            {BEAM_DISABLE_PLACE_HOLDER_HASH, APP_FLAG_BEAM_DISABLE_PLACE_HOLDER}, {BEAM_DUPE_FIRST_PARTICLE_HASH, APP_FLAG_BEAM_DUPE_FIRST_PARTICLE},
            {BEAM_LINE_APPEARANCE_HASH, APP_FLAG_BEAM_LINE_APPEARANCE},     {BASIC_QUAD_TEXTURE_HASH, APP_FLAG_QUAD_TEXTURE},
            {0x03503B61u, 0x0},   {BASIC_USE_COMMON_TEX_FRAME_HASH, 0x0},
            {0x0ABE0402u, 0x0},
        };

        // GetPropSingleRampRamp tables.
        const BillboardRampSlot BASIC_SINGLE_RAMPS[] = {
            {BASIC_ALPHA_HASH, &CSet::AlphaRamp},
            {BASIC_SIZE_HASH, &CSet::PrimarySizeRamp},
            {BASIC_ROTATE_HASH, &CSet::TexFrameRamp},
            {BASIC_TEX_FRAME_HASH, &CSet::AxisOverrideRamp},
            {BASIC_H_TO_V_ASPECT_HASH, &CSet::CommonTexFrameRamp},
        };
        const BillboardRampSlot RECT_SINGLE_RAMPS[] = {
            {BASIC_ALPHA_HASH, &CSet::AlphaRamp},
            {RECT_SCALE_HASH, &CSet::PrimarySizeRamp},
            {RECT_LENGTH_HASH, &CSet::TexFrameRamp},
            {RECT_WIDTH_HASH, &CSet::AxisOverrideRamp},
            {BASIC_TEX_FRAME_HASH, &CSet::FrameRamp},
        };
        const BillboardRampSlot PERP_SINGLE_RAMPS[] = {
            {BASIC_ALPHA_HASH, &CSet::AlphaRamp},
            {BASIC_SIZE_HASH, &CSet::PrimarySizeRamp},
            {BASIC_TEX_FRAME_HASH, &CSet::TexFrameRamp},
        };
        const BillboardRampSlot ORIENTED_SINGLE_RAMPS[] = {
            {BASIC_ALPHA_HASH, &CSet::AlphaRamp},
            {RECT_SCALE_HASH, &CSet::PrimarySizeRamp},
            {ORIENTED_HEIGHT_HASH, &CSet::TexFrameRamp},
            {ORIENTED_WIDTH_HASH, &CSet::AxisOverrideRamp},
            {BASIC_TEX_FRAME_HASH, &CSet::FrameRamp},
        };
        const BillboardRampSlot BEAM_SINGLE_RAMPS[] = {
            {BASIC_ALPHA_HASH, &CSet::AlphaRamp},
            {RECT_SCALE_HASH, &CSet::PrimarySizeRamp},
            {RECT_LENGTH_HASH, &CSet::CommonTexFrameRamp},
            {RECT_WIDTH_HASH, &CSet::TexFrameRamp},
            {BASIC_TEX_FRAME_HASH, &CSet::FrameRamp},
        };

        // GetPropAnimatedSingleRamp tables: BasicApp_CommonTexFrame in all six, handed out
        // from a field that differs by class.
        const BillboardRampSlot BASIC_ANIMATED_RAMPS[] = {{BASIC_COMMON_TEX_FRAME_HASH, &CSet::FrameRamp}};
        const BillboardRampSlot COMMON_TEX_FRAME_ANIMATED_RAMPS[] = {
            {BASIC_COMMON_TEX_FRAME_HASH, &CSet::CommonTexFrameRamp}};
        const BillboardRampSlot AXIS_OVERRIDE_ANIMATED_RAMPS[] = {
            {BASIC_COMMON_TEX_FRAME_HASH, &CSet::AxisOverrideRamp}};

        // The class tables, walked after the base table.
        const NodePropertyRow BASIC_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", APPEARANCE_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_TriTexture", BASIC_TRI_TEXTURE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_QuadTexture", BASIC_QUAD_TEXTURE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_MotionBlur", BASIC_MOTION_BLUR_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", BASIC_SIZE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_HToVAspect", BASIC_H_TO_V_ASPECT_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_Rotate", BASIC_ROTATE_HASH, FX_PROP_SINGLE_RAMP_RAMP, -NODE_PROPERTY_ROW_MAX, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", BASIC_USE_COMMON_TEX_FRAME_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", BASIC_COMMON_TEX_FRAME_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", BASIC_FLIP_TEX_U_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", BASIC_FLIP_TEX_V_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow RECT_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", APPEARANCE_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_MotionBlur", BASIC_MOTION_BLUR_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_CenterOnPos", RECT_CENTER_ON_POS_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"RectApp_ViewingAngleFade", RECT_VIEWING_ANGLE_FADE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", RECT_SCALE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Length", RECT_LENGTH_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"RectApp_Width", RECT_WIDTH_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", BASIC_USE_COMMON_TEX_FRAME_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", BASIC_COMMON_TEX_FRAME_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", BASIC_FLIP_TEX_U_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", BASIC_FLIP_TEX_V_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow PERP_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", APPEARANCE_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", RECT_VIEWING_ANGLE_FADE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", BASIC_SIZE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", BASIC_USE_COMMON_TEX_FRAME_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", BASIC_COMMON_TEX_FRAME_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", BASIC_FLIP_TEX_U_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", BASIC_FLIP_TEX_V_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow ORIENTED_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", APPEARANCE_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"RectApp_ViewingAngleFade", RECT_VIEWING_ANGLE_FADE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"MeshApp_ParticleTransform", ORIENTED_PARTICLE_TRANSFORM_HASH, FX_PROP_TRANSFORM, 0.0f, 0.0f},
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", RECT_SCALE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Height", ORIENTED_HEIGHT_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"OrientedApp_Width", ORIENTED_WIDTH_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", BASIC_USE_COMMON_TEX_FRAME_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", BASIC_COMMON_TEX_FRAME_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", BASIC_FLIP_TEX_U_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", BASIC_FLIP_TEX_V_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow DUST_PROPERTY_ROWS[] = {
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Size", BASIC_SIZE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, NODE_PROPERTY_ROW_MAX},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_UseCommonTexFrame", BASIC_USE_COMMON_TEX_FRAME_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_CommonTexFrame", BASIC_COMMON_TEX_FRAME_HASH, FX_PROP_ANIMATED_SINGLE_RAMP, 0.0f, 1.0f},
            {"BasicApp_FlipTexU", BASIC_FLIP_TEX_U_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BasicApp_FlipTexV", BASIC_FLIP_TEX_V_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };
        const NodePropertyRow BEAM_PROPERTY_ROWS[] = {
            {"Appearance_LODCurve", APPEARANCE_LOD_CURVE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 100.0f},
            {"BasicApp_Color", BILLBOARD_COLOR_HASH, FX_PROP_COLOR_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_Alpha", BASIC_ALPHA_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"RectApp_Scale", RECT_SCALE_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1000.0f},
            {"RectApp_Width", RECT_WIDTH_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1001.0f},
            {"BasicApp_TexName", BILLBOARD_TEX_NAME_HASH, FX_PROP_NAME, 0.0f, 0.0f},
            {"BasicApp_BlendInfo", BILLBOARD_BLEND_INFO_HASH, FX_PROP_PAIR, 0.0f, 0.0f},
            {"BasicApp_TexFrame", BASIC_TEX_FRAME_HASH, FX_PROP_SINGLE_RAMP_RAMP, 0.0f, 1.0f},
            {"BasicApp_QuadTexture", BASIC_QUAD_TEXTURE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DisablePlaceHolder", BEAM_DISABLE_PLACE_HOLDER_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_DupeFirstParticle", BEAM_DUPE_FIRST_PARTICLE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {"BeamApp_LineAppearance", BEAM_LINE_APPEARANCE_HASH, FX_PROP_BOOL, 0.0f, 0.0f},
            {nullptr, 0, 0, 0.0f, 0.0f},
        };

        template <typename T, unsigned long n>
        constexpr unsigned long CountOf(const T (&)[n])
        {
            return n;
        }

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

    float CFXBillboardAppearance::GetLODScale() const
    {
        return (float)m_Descriptor->EffectScaleRamp->Eval(m_AppearanceOuterTime, m_LODInput);
    }

    Vector CFXBillboardAppearance::GetCameraInNodeSpace() const
    {
        Transform inverse;
        float inverseW;
        Shared3DMath()->GeneralInverse(inverse, inverseW, m_NodeWorldXform);
        Vector position;
        Shared3DMath()->TransformXform(position, inverse, *g_DrawCookie->GetPosition());
        return position;
    }

    void CFXBillboardAppearance::UpdateSpriteTexture(float dt, INestedSingleRamp* CAppearanceRampDescriptor::*commonFrame)
    {
        m_Age = (float)((double)dt + m_Age);
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;

        const NameKey key = {TEX_NAME_UNKNOWN, m_Descriptor->TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.GetHandle() == FXTextureWrapper::NO_HANDLE)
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
        if (m_Texture.GetFrameCount() != 1 && m_Texture.GetHandle() != FXTextureWrapper::NO_HANDLE)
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

    void CFXBillboardAppearance::LoadSpriteFrame(TextureFrame* frameBlock) const
    {
        *frameBlock = m_Texture.GetFrame();
        FlipFrame(m_Descriptor->Flags, frameBlock, false);
    }

    bool CFXBillboardAppearance::UpdateParticleFrame(INestedSingleRamp* ramp, const float& innerTime,
                                                    int& lastFrame, TextureFrame* frameBlock)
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
        const float grey[3] = {DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY, DEFAULT_COLOR_KEY_GREY};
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

    // Perp's builder.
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

    // The rect list, then a fresh CFXAnimatedTransform. The descriptor holds its only
    // reference.
    // Retail: 0x0622b3e0
    void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildRectDescriptorRamps(descriptor);
        descriptor.LocalTransform = new CFXAnimatedTransform();
    }

    // The descriptor holds the only reference to the transform.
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
        descriptor.LocalTransform = new CFXAnimatedTransform();
        descriptor.Flags = APP_FLAG_QUAD_TEXTURE;
    }

} // namespace AlchemyImpl
