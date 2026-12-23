// The picture of a laser shot, from the sections [BeamSpear] and [BeamBolt].
//
// Retail: freelancer.exe, Client\space\Effect.cpp (class BeamEffect).

#pragma once

#include "EffectBase.h"
#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

#include <cstddef>

class INIReader;

// A section [BeamSpear] or [BeamBolt]. The members have the names of the keys.
struct BeamEffectArch
{
    // The section, which decides about the shape.
    enum SegmentModeType : int
    {
        SEGMENT_SPEAR = 0,     // a cross with a head
        SEGMENT_BOLT = 1,      // a tube with a head
    };

    // head_texture
    enum HeadTexture : int
    {
        HEAD_TEXTURE_STAR = 0,
        HEAD_TEXTURE_BALL = 1,
    };

    // trail_texture
    enum TrailTexture : int
    {
        TRAIL_TEXTURE_WIDE = 0,
        TRAIL_TEXTURE_THIN = 1,
    };

    char* Nickname = nullptr;  // from StringAlloc
    SegmentModeType SegmentMode = SEGMENT_SPEAR;
    HeadTexture HeadTextureKind = HEAD_TEXTURE_STAR;
    TrailTexture TrailTextureKind = TRAIL_TEXTURE_WIDE;
    ColorRGB TipColor = {1.0f, 1.0f, 1.0f};
    ColorRGB TailColor = {1.0f, 1.0f, 1.0f};
    ColorRGB CoreColor = {1.0f, 1.0f, 1.0f};
    ColorRGB SecCoreColor = {1.0f, 1.0f, 1.0f};
    ColorRGB OuterColor = {1.0f, 1.0f, 1.0f};    // outter_color
    ColorRGB SecOuterColor = {1.0f, 1.0f, 1.0f}; // sec_outter_color
    float HeadBrightness = 1.0f;
    float TrailBrightness = 1.0f;
    float TipLength = 1.0f;
    float TailLength = 1.0f;
    float CoreLength = 1.0f;
    float CoreWidth = 1.0f;
    float SecCoreWidth = 1.0f;
    float HeadWidth = 1.0f;
    float FlashSize = 1.0f;

    // The lengths are at least core_width, the brightness is between 0.01 and 1.
    void Clamp();
    // False for an unknown key.
    bool ParseValue(INIReader* reader);
};

// CBeamEffect::m_BeamFlags
enum BeamEffectFlag
{
    BEAM_FLAG_VISIBLE = 0x1,
    BEAM_FLAG_HIT = 0x2,         // the shot hit something
    BEAM_FLAG_HIT_PLAYER = 0x4,   // the shot hit the player
    BEAM_FLAG_USE_LOOK_DIR = 0x8   // a shot of the player
};

struct CBeamEffect : CEffectBase
{
    explicit CBeamEffect(unsigned typeID);
    bool Start(EffectArch* effectArch) override;
    void Kill() override;
    float GetWorldPos(Vector* out) override;
    bool IsAlive() override { return true; }
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override;
    bool BuildGeometry(CSpaceCamera* cam) override;
    ~CBeamEffect() override;

private:
    BeamEffectArch* m_Arch;         // not owned
    // BeamEffectFlag
    unsigned char m_BeamFlags;
    float m_CullRadius;              // metres, for the visibility test
    float m_Age;                     // seconds, BEAM_AGE_NOT_STARTED before the first tick
    float m_FadeTimeLeft;            // seconds, BEAM_NO_FADE while the beam does not end
    float m_ExtendTime;              // seconds until the beam has its full length

public:
    // [BeamSpear]. t: 0 to 1, how far the beam has grown.
    void BuildSingleSegment(Transform const* worldXform, float t, float intensity);

    // [BeamBolt]. t: 0 to 1, how far the beam has grown.
    void BuildMultiSegment(Transform const* worldXform, float t, float intensity);

    void SetProgressFromSpeed(float speed);

    void SetHitFlags(bool hit, bool hitPlayer);

    void SetUseLookDir(bool useLookDir)
    {
        if (useLookDir)
            m_BeamFlags |= BEAM_FLAG_USE_LOOK_DIR;
        else
            m_BeamFlags &= ~BEAM_FLAG_USE_LOOK_DIR;
    }
};

struct EffectArch;
struct CSpaceCamera;

extern int g_BeamEffectLiveCount;
// Null until the first beam.
struct TexShape;
extern TexShape const* g_BeamEffectTexture;
