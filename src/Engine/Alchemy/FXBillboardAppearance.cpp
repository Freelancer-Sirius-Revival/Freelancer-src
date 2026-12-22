// The billboard appearances' common part: the helpers the appearance sources share, the six
// billboard classes with their tables, CFXBillboardPropertySet, CFXBillboardAppearance
// and the descriptor builders of the billboard sets. Declared in FXBillboardAppearance.h.
//
// Retail: alchemy.dll.

#include "FXBillboardAppearance.h"
#include "AlDrawContext.h"

#include "Shared.h"
#include "Ramp.h"
#include "Render/ICamera.h"
#include "X86Math/X86Math.h"

#include <cstring>
#include <utility>

namespace AlchemyImpl
{
    // The frame's texture positions, mirrored as the flip properties say.
    static void FlipFrame(unsigned long flags, TextureFrame* frame)
    {
        if ((flags & APP_FLAG_FLIP_TEX_U) != 0)
            std::swap(frame->U0, frame->U1);
        if ((flags & APP_FLAG_FLIP_TEX_V) != 0)
            std::swap(frame->V0, frame->V1);
    }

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
    static void BuildBasicDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildRectDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildPerpDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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
    static void BuildOrientedDescriptorRamps(CAppearanceRampDescriptor& descriptor)
    {
        BuildRectDescriptorRamps(descriptor);
        descriptor.LocalTransform = new CFXAnimatedTransform();
    }

    // The descriptor holds the only reference to the transform.
    // Retail: 0x06204670
    static void BuildBeamDescriptorRamps(CAppearanceRampDescriptor& descriptor)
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

    // GetPropTransform: basic / rect / perp / dust use the base getter alone; oriented
    // (ORIENTED_PARTICLE_TRANSFORM_HASH) and beam (BEAM_TRANSFORM_HASH) hand out
    // LocalTransform first.
    const BillboardClass BASIC_CLASS = {
        BASIC_FLAGS, CountOf(BASIC_FLAGS),
        BASIC_SINGLE_RAMPS, CountOf(BASIC_SINGLE_RAMPS),
        BASIC_ANIMATED_RAMPS, CountOf(BASIC_ANIMATED_RAMPS),
        0, BASIC_PROPERTY_ROWS,
        &BuildBasicDescriptorRamps, &CAppearanceRampDescriptor::FrameRamp,
        &g_PoolBasic, &g_BasicDrawContext, BATCH_LIST_BASIC, true};
    const BillboardClass RECT_CLASS = {
        RECT_FLAGS, CountOf(RECT_FLAGS),
        RECT_SINGLE_RAMPS, CountOf(RECT_SINGLE_RAMPS),
        COMMON_TEX_FRAME_ANIMATED_RAMPS, CountOf(COMMON_TEX_FRAME_ANIMATED_RAMPS),
        0, RECT_PROPERTY_ROWS,
        &BuildRectDescriptorRamps, &CAppearanceRampDescriptor::CommonTexFrameRamp,
        &g_PoolRect, &g_RectDrawContext, BATCH_LIST_RECT, false};
    const BillboardClass PERP_CLASS = {
        PERP_FLAGS, CountOf(PERP_FLAGS),
        PERP_SINGLE_RAMPS, CountOf(PERP_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS),
        0, PERP_PROPERTY_ROWS,
        &BuildPerpDescriptorRamps, &CAppearanceRampDescriptor::AxisOverrideRamp,
        &g_PoolPerp, &g_PerpDrawContext, BATCH_LIST_PERP, false};
    const BillboardClass ORIENTED_CLASS = {
        ORIENTED_FLAGS, CountOf(ORIENTED_FLAGS),
        ORIENTED_SINGLE_RAMPS, CountOf(ORIENTED_SINGLE_RAMPS),
        COMMON_TEX_FRAME_ANIMATED_RAMPS, CountOf(COMMON_TEX_FRAME_ANIMATED_RAMPS),
        ORIENTED_PARTICLE_TRANSFORM_HASH, ORIENTED_PROPERTY_ROWS,
        &BuildOrientedDescriptorRamps, &CAppearanceRampDescriptor::CommonTexFrameRamp,
        &g_PoolOriented, &g_OrientedDrawContext, BATCH_LIST_NONE, false};
    const BillboardClass DUST_CLASS = {
        DUST_FLAGS, CountOf(DUST_FLAGS),
        PERP_SINGLE_RAMPS, CountOf(PERP_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS),
        0, DUST_PROPERTY_ROWS,
        &BuildPerpDescriptorRamps, &CAppearanceRampDescriptor::AxisOverrideRamp,
        &g_PoolDust, &g_DustDrawContext, BATCH_LIST_NONE, true};
    const BillboardClass BEAM_CLASS = {
        BEAM_FLAGS, CountOf(BEAM_FLAGS),
        BEAM_SINGLE_RAMPS, CountOf(BEAM_SINGLE_RAMPS),
        AXIS_OVERRIDE_ANIMATED_RAMPS, CountOf(AXIS_OVERRIDE_ANIMATED_RAMPS),
        BEAM_TRANSFORM_HASH, BEAM_PROPERTY_ROWS,
        &BuildBeamDescriptorRamps, nullptr,
        &g_PoolBeam, &g_BeamDrawContext, BATCH_LIST_BEAM, false};

    // The name every texture key and the TexName getter hand out.
    const char TEX_NAME_UNKNOWN[] = "???";

    // ---- CFXBillboardPropertySet ----

    CFXBillboardPropertySet::CFXBillboardPropertySet(const BillboardClass* billboardClass)
        : m_Class(billboardClass)
    {
    }

    // The first row with the hash wins; the setter tests the value's low byte. A row with
    // mask 0 reads 0 and ignores a set.
    // Retail: 0x06215930
    Genresult DACOM_API CFXBillboardPropertySet::GetPropBool(unsigned long hash, unsigned char* out)
    {
        for (unsigned long index = 0; index < m_Class->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_Class->Flags[index];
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
        for (unsigned long index = 0; index < m_Class->FlagCount; ++index)
        {
            const DescriptorFlagBit& row = m_Class->Flags[index];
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
        for (unsigned long index = 0; index < m_Class->SingleRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_Class->SingleRamps[index];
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
        for (unsigned long index = 0; index < m_Class->AnimatedRampCount; ++index)
        {
            const BillboardRampSlot& slot = m_Class->AnimatedRamps[index];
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
        if (m_Class->LocalTransformHash != 0 && hash == m_Class->LocalTransformHash)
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
        return WalkPropertyRows(m_Class->Rows, callback, context);
    }

    // ---- CFXBillboardAppearance ----

    CFXBillboardAppearance::CFXBillboardAppearance(const char* primaryIID, const char* factoryName,
                                                   const BillboardClass* billboardClass)
        : CGenericFXObjectBase(primaryIID, factoryName), m_Class(billboardClass)
    {
    }

    // The draws read the set through m_Descriptor, the creators' cache of the set pointer.
    void CFXBillboardAppearance::OnPropertySetChanged()
    {
        m_Descriptor = static_cast<CAppearanceRampDescriptor*>(m_PropertySet);
    }

    // The Retail lines of the node functions below name basic's copy.

    // Retail: 0x06215e80
    void CFXBillboardAppearance::CreatePropertySet()
    {
        CFXBillboardPropertySet* const set = new CFXBillboardPropertySet(m_Class);
        m_Class->BuildDescriptor(*set);
        AdoptPropertySet(set);
    }

    // The new node shares the property set of this one.
    // Retail: 0x06215d80
    Genresult DACOM_API CFXBillboardAppearance::CloneNode(IDAComponent** out)
    {
        CFXBillboardAppearance* const node = NewNode();
        if (node == nullptr)
            return GR_OUT_OF_MEMORY;
        node->InitAppearanceFromArchetype(this);
        node->m_Descriptor = m_Descriptor;
        *out = node;
        return GR_OK;
    }

    // Retail: 0x06215f40
    Genresult DACOM_API CFXBillboardAppearance::SpawnParticle(const ParticleSpawn* spawn, float age, float duration)
    {
        SpawnListParticle(m_Class->Pool, spawn, age, duration);
        return GR_OK;
    }

    // The fields act on the particles before they move.
    // Retail: 0x06216420
    Genresult DACOM_API CFXBillboardAppearance::UpdateNode(float dt)
    {
        m_Age += dt;
        if (m_EmitterRefCount == 0 && m_InstanceListHead == nullptr)
            m_NodeFlags |= NODE_FLAG_LIFETIME_OVER;
        UpdateTexture(dt);
        ApplyFieldsToPool(this, false);
        IntegratePool(this, m_Class->Pool, dt);
        return GR_OK;
    }

    // Retail: 0x06217640
    Genresult DACOM_API CFXBillboardAppearance::DrawOrEnqueue()
    {
        if (m_InstanceListHead == nullptr)
            return GR_OK;

        if (g_Defaults.UseMaterialBatcher && m_Class->BatchList != BATCH_LIST_NONE)
        {
            EnqueueAppearanceToList(m_Class->BatchList, this);
            return GR_OK;
        }

        unsigned long vertCount = 0;
        unsigned long indexCount = 0;
        GetQueuedVertCount(&vertCount);
        GetQueuedIndexCount(&indexCount);
        if (BeginBatchedDraw(vertCount, indexCount) != GR_OK)
            return GR_OK;
        FillGeometry();
        EndBatchedDraw();
        return GR_OK;
    }

    // Retail: 0x06217940
    Genresult DACOM_API CFXBillboardAppearance::BeginBatchedDraw(unsigned long verts, unsigned long indices)
    {
        return m_Class->DrawContext->Begin(D3DPT_TRIANGLELIST, verts, indices) ? GR_OK : GR_GENERIC;
    }

    // Retail: 0x06217a60
    Genresult DACOM_API CFXBillboardAppearance::FillBatchedGeometry()
    {
        FillGeometry();
        return GR_OK;
    }

    // Nothing is drawn when the fill wrote no vertices.
    // Retail: 0x062193b0
    Genresult DACOM_API CFXBillboardAppearance::EndBatchedDraw()
    {
        if (m_Class->DrawContext->End() == 0)
            return GR_OK;
        ++g_DrawCounters[DRAW_COUNTER_BATCHES];
        ApplyDrawState();
        m_Class->DrawContext->Draw();
        return GR_OK;
    }

    void CFXBillboardAppearance::ApplyDrawState()
    {
        g_RenderPipeline->SetRenderState(D3DRS_SRCBLEND, (int)m_Descriptor->BlendInfo[0]);
        g_RenderPipeline->SetRenderState(D3DRS_DESTBLEND, (int)m_Descriptor->BlendInfo[1]);
        g_RenderPipeline->SetTextureStageTexture(0, m_Texture.GetFrame().Handle);

        Transform modelview;
        if (m_Class->CameraSpaceVertices)
            TransformSetIdentity(modelview);
        else
            modelview = MultiplyTransforms(*g_DrawCookie->GetViewTransform(), m_NodeWorldXform);
        g_RenderPipeline->SetModelview(&modelview);
    }

    // Retail: 0x06219520
    Genresult DACOM_API CFXBillboardAppearance::GetQueuedVertCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_VERTEX_COUNT;
        return GR_OK;
    }

    // Retail: 0x06219540
    Genresult DACOM_API CFXBillboardAppearance::GetQueuedIndexCount(unsigned long* out)
    {
        *out = m_LiveInstanceCount * QUAD_INDEX_COUNT;
        return GR_OK;
    }

    float CFXBillboardAppearance::GetLODScale() const
    {
        return (float)m_Descriptor->EffectScaleRamp->Eval(m_AppearanceOuterTime, m_LODInput);
    }

    Vector CFXBillboardAppearance::GetCameraInNodeSpace() const
    {
        Transform inverse;
        InvertAffineTransform(m_NodeWorldXform, inverse);
        return TransformPoint(inverse, *g_DrawCookie->GetPosition());
    }

    void CFXBillboardAppearance::UpdateTexture(float dt)
    {
        const NameKey key = {TEX_NAME_UNKNOWN, m_Descriptor->TextureCRC};
        m_Texture.SetTexture(&key);
        if (m_Texture.GetHandle() == FXTextureWrapper::NO_HANDLE)
            m_Texture.Resolve();
        if (m_Class->CommonFrameRamp == nullptr)
            return;

        if ((m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0)
        {
            if (m_Texture.GetFrameCount() != 1)
                m_Texture.Advance(dt);
            return;
        }

        // Common frames follow the node's age. Per-particle frames follow each particle's lifetime.
        const float position = (float)EvalRamp(m_Descriptor->*m_Class->CommonFrameRamp, m_Age);
        if (m_Texture.GetFrameCount() != 1 && m_Texture.GetHandle() != FXTextureWrapper::NO_HANDLE)
        {
            const int lastFrame = m_Texture.GetFrameCount() - 1;
            m_Texture.FetchFrame(g_TextureLibrary, (int)((double)lastFrame * position));
        }
    }

    bool CFXBillboardAppearance::UsesParticleFrames() const
    {
        return m_Texture.GetFrameCount() != 1 && (m_Descriptor->Flags & APP_FLAG_USE_COMMON_TEX_FRAME) == 0;
    }

    void CFXBillboardAppearance::LoadSpriteFrame(TextureFrame* frame) const
    {
        *frame = m_Texture.GetFrame();
        FlipFrame(m_Descriptor->Flags, frame);
    }

    bool CFXBillboardAppearance::UpdateParticleFrame(INestedSingleRamp* ramp, float lifeShare, int& lastIndex,
                                                    TextureFrame* frame)
    {
        const int index = (int)(EvalRamp(ramp, lifeShare) * (m_Texture.GetFrameCount() - 1));
        if (index == lastIndex)
            return false;

        lastIndex = index;
        m_Texture.LookupFrame(index, frame);
        FlipFrame(m_Descriptor->Flags, frame);
        return true;
    }

    unsigned long CFXBillboardAppearance::ParticleDiffuse(float lifeShare, float alpha) const
    {
        const unsigned long color = m_Descriptor->ColorRamp->EvalPacked(m_AppearanceOuterTime, lifeShare);
        return color | ((unsigned long)(int)((double)alpha * 255.0) << 24);
    }

} // namespace AlchemyImpl
