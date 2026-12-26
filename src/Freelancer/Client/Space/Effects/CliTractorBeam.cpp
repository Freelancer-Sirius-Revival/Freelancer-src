// The picture of the tractor beam.
//
// Retail: freelancer.exe, the tractor beam effect (Client\space; no source path survives).

#include "CliTractorBeam.h"

#include "ClientEquipFX.h"
#include "Common/UtilityEquip.h"
#include "EffectTypes.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Equip.h"
#include "Common/Archetype.h"
#include "Common/CliArch.h"
#include "Common/Object.h"
#include "Common/Loot.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace
{
    constexpr float BYTE_TO_UNIT = 1.0f / 255.0f;

    constexpr unsigned TRACTOR_BEAM_EFFECT_TYPE = EFT_TRACTORBEAM;

    constexpr float LINE_JITTER_SCALE = 0.2f;
    constexpr float BEAM_WIDTH = 5.0f;
    constexpr float LOOT_RADIUS_SCALE = 0.2f;
    constexpr float END_JITTER = 0.5f;
    constexpr float SPARK_SPREAD_SCALE = 0.8f * PI_FLOAT;
    constexpr float SPARK_PULL_BACK = 0.3f;
    // Where a beam reaches the loot.
    constexpr int SPARKS_PER_ARM = 5;
    constexpr float SPARK_WIDTH = 1.0f;
    // Further beams are not drawn. The test runs before a beam, so there can be one more.
    constexpr int ARM_DRAW_LIMIT = 10;

    constexpr float RAND_UNIT = 1.0f / RAND_MAX;

    // Retail: 0x0053ebe0
    float RandomScaled(float scale)
    {
        return (float)rand() * RAND_UNIT * scale;
    }

    // The owner is always a tractor.
    CETractor* BeamTractor(const CCliTractorBeam* self)
    {
        return static_cast<CETractor*>(self->GetOwner()->GetEquip());
    }
} // namespace

// Retail: 0x005133b0
float CCliTractorBeam::GetWorldPos(Vector* out)
{
    // The radius is max_length.
    const CETractor* const tractor = BeamTractor(this);
    const Vector source = tractor->GetSourcePos();
    *out = source;
    return tractor->TractorArch()->MaxLength;
}

// Retail: 0x005133f0
bool CCliTractorBeam::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    return InCameraView(cam);
}

// A beam to every piece of loot, with sparks when it reaches the loot.
// Retail: 0x00512da0
bool CCliTractorBeam::BuildGeometry(CSpaceCamera* cam)
{
    const CETractor* const tractor = BeamTractor(this);
    if (!tractor->IsFunctioning())
        return false;

    const Vector source = tractor->GetSourcePos();
    Win3DFuzzyLine line = {};
    line.Color.r = m_Color.r;
    line.Color.g = m_Color.g;
    line.Color.b = m_Color.b;
    line.Texture = m_LineShape->Texture;
    line.JitterScale = LINE_JITTER_SCALE;
    const Vector* const eye = AsCamera(cam)->GetPosition();
    line.EyePos = *eye;
    line.SideScale = 1.0f;

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DApplyCamera(AsCamera(cam));

    int drawn = 0;
    for (const TractorArm& arm : tractor->GetTractorArms())
    {
        if (drawn > ARM_DRAW_LIMIT)
            break;

        // The loot is gone.
        if (arm.TargetWatch.Target() == nullptr)
            continue;
        const CLoot* const loot = arm.GetTarget();
        if (loot == nullptr)
            continue;

        const Vector tip = arm.GetTipPos();
        const Vector toTip = tip - source;
        const Vector lootPos = loot->GetPosition();
        const Vector toLoot = lootPos - source;

        // The beam ends on a sphere around the loot. excess: how far it would go beyond.
        Vector radiusCentre;
        const float radius = loot->GetPhysicalRadiusR(radiusCentre) * LOOT_RADIUS_SCALE;
        const float reach = Length(toLoot) - radius;
        const float excess = Length(toTip) - reach;

        // Trembles a little.
        Vector endPoint = excess > 0.0f ? source + Normalize(toLoot) * reach : tip;
        endPoint.x += RandomScaled(END_JITTER);
        endPoint.y += RandomScaled(END_JITTER);

        line.Curved = false;
        line.Start = source;
        line.End = endPoint;
        line.Width = BEAM_WIDTH;
        Win3DDrawFuzzyLine(&line);

        if (excess > 0.0f)
        {
            // Wider the longer the beam holds the loot.
            const float spread = excess / radius * SPARK_SPREAD_SCALE;
            const Matrix look = LookMatrixYup(toLoot);

            const Vector centre = lootPos - Normalize(toTip) * SPARK_PULL_BACK;

            for (int spark = 0; spark < SPARKS_PER_ARM; ++spark)
            {
                // On a cone around the beam.
                const float theta = RandomScaled(TWO_PI_FLOAT);
                const Vector local = RotateVector(
                    look, {cosf(theta) * sinf(spread), sinf(theta) * sinf(spread), cosf(spread)});

                // A curve from the end of the beam around the loot.
                line.End = centre + local;
                line.Control = centre;
                line.Start = endPoint;
                line.Width = SPARK_WIDTH;
                line.Curved = true;
                Win3DDrawFuzzyLine(&line);
            }
        }

        ++drawn;
    }

    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_BLEND);
    return true;
}

CCliTractorBeam::CCliTractorBeam() : CEffectBase(TRACTOR_BEAM_EFFECT_TYPE)
{
    m_Owner = nullptr;
    m_Color.r = 0.0f;
    m_Color.g = 0.0f;
    m_Color.b = 0.0f;
    m_LineShape = nullptr;
}

// Retail: 0x00512be0
bool CCliTractorBeam::Init(CClientEquip* owner)
{
    this->m_Owner = owner;

    // In bytes.
    const unsigned char* const color =
        static_cast<const Archetype::CCliTractorArchetype*>(owner->GetEquip()->EquipArch()->Companion)
            ->GetColor();
    m_Color.r = (float)color[0] * BYTE_TO_UNIT;
    m_Color.g = (float)color[1] * BYTE_TO_UNIT;
    m_Color.b = (float)color[2] * BYTE_TO_UNIT;

    m_LineShape = g_EffectShapeDB.Find("line");
    if (m_LineShape == nullptr)
        return false;

    // Only tested, not used.
    if (g_EffectShapeDB.Find("bulb") == nullptr)
        return false;

    LinkToTypeList();
    return true;
}
