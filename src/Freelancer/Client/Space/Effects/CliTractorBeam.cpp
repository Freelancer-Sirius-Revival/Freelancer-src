// The tractor beam effect: construction, visibility test and the beam geometry draw.
//
// The class is declared in CliTractorBeam.h.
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

// Helpers local to this file.
namespace
{
    constexpr float BYTE_TO_UNIT = 1.0f / 255.0f;

    // The tractor effect's type bucket, EFT_TRACTORBEAM.
    constexpr unsigned TRACTOR_BEAM_EFFECT_TYPE = EFT_TRACTORBEAM;

    // The beam draw's constants.
    constexpr float LINE_JITTER_SCALE = 0.2f;
    constexpr float BEAM_WIDTH = 5.0f;
    constexpr float LOOT_RADIUS_SCALE = 0.2f;
    constexpr float END_JITTER = 0.5f;
    constexpr float SPARK_SPREAD_SCALE = 0.8f * PI_FLOAT;
    constexpr float SPARK_PULL_BACK = 0.3f;
    // The sparks drawn where an arm meets the loot, and their width.
    constexpr int SPARKS_PER_ARM = 5;
    constexpr float SPARK_WIDTH = 1.0f;
    // The drawn-arm count past which the draw stops; it is tested before each arm, so one more
    // arm than this is drawn at most.
    constexpr int ARM_DRAW_LIMIT = 10;

    // 1/RAND_MAX as a float.
    constexpr float RAND_UNIT = 1.0f / RAND_MAX;

    // A random number between 0 and scale.
    // Retail: 0x0053ebe0
    float RandomScaled(float scale)
    {
        return (float)rand() * RAND_UNIT * scale;
    }

    // The wrapper's equipment, used as the CETractor without a type test.
    CETractor* BeamTractor(CCliTractorBeam const* self)
    {
        return static_cast<CETractor*>(self->GetOwner()->GetEquip());
    }
} // namespace

// Retail: 0x005133b0
float CCliTractorBeam::GetWorldPos(Vector* out)
{
    CCliTractorBeam* const self = this;
    // The source position; the radius is the arch's max_length.
    CETractor* const tractor = BeamTractor(self);
    Vector const source = tractor->GetSourcePos();
    *out = source;
    return tractor->TractorArch()->MaxLength;
}

// Retail: 0x005133f0
bool CCliTractorBeam::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    CCliTractorBeam* const self = this;
    return self->InCameraView(cam);
}

// Draw one beam per tracked arm and add five curved sparks when its tip passes the loot shell.
// Retail: 0x00512da0
bool CCliTractorBeam::BuildGeometry(CSpaceCamera* cam)
{
    CCliTractorBeam* const self = this;
    CETractor* const tractor = BeamTractor(self);
    if (!tractor->IsFunctioning())
        return false;

    // The line record's fixed fields. The rest of the record is value-initialised; each draw
    // fills it.
    Vector const source = tractor->GetSourcePos();
    Win3DFuzzyLine line = {};
    line.Color.r = self->m_Color.r;
    line.Color.g = self->m_Color.g;
    line.Color.b = self->m_Color.b;
    line.Texture = self->m_LineShape->Texture;
    line.JitterScale = LINE_JITTER_SCALE;
    const Vector* const eye = AsCamera(cam)->GetPosition();
    line.EyePos = *eye;
    line.SideScale = 1.0f;

    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DApplyCamera(AsCamera(cam));

    // The drawn-arm count is tested against ARM_DRAW_LIMIT before every arm.
    int drawn = 0;
    for (TractorArm const& arm : tractor->GetTractorArms())
    {
        if (drawn > ARM_DRAW_LIMIT)
            break;

        // The watcher's target and the CLoot that holds it (GetTarget); either null skips the
        // arm without counting it.
        if (arm.TargetWatch.Target() == nullptr)
            continue;
        CLoot* const loot = arm.GetTarget();
        if (loot == nullptr)
            continue;

        Vector const tip = arm.GetTipPos();
        Vector const toTip = tip - source;
        Vector const lootPos = loot->GetPosition();
        Vector const toLoot = lootPos - source;

        // reach = distance to the loot's shell (0.2 x its physical radius), excess = how far the
        // tip is beyond it.
        Vector radiusCentre;
        float const radius = loot->GetPhysicalRadiusR(radiusCentre) * LOOT_RADIUS_SCALE;
        float const reach = Length(toLoot) - radius;
        float const excess = Length(toTip) - reach;

        // Past the shell the end stops on it.
        Vector endPoint = excess > 0.0f ? source + Normalize(toLoot) * reach : tip;
        endPoint.x += RandomScaled(END_JITTER);
        endPoint.y += RandomScaled(END_JITTER);

        // The straight beam, source -> end.
        line.Curved = false;
        line.Start = source;
        line.End = endPoint;
        line.Width = BEAM_WIDTH;
        Win3DDrawFuzzyLine(&line);

        // The same excess test again for the sparks.
        if (excess > 0.0f)
        {
            // The angle of the sparks to the beam grows with the excess.
            float const spread = excess / radius * SPARK_SPREAD_SCALE;
            Matrix const look = LookMatrixYup(toLoot);

            // The spark centre, 0.3f back along the beam from the loot.
            Vector const centre = lootPos - Normalize(toTip) * SPARK_PULL_BACK;

            for (int spark = 0; spark < SPARKS_PER_ARM; ++spark)
            {
                // A direction on the cone about the look axis.
                float const theta = RandomScaled(TWO_PI_FLOAT);
                Vector const local = RotateVector(
                    look, {cosf(theta) * sinf(spread), sinf(theta) * sinf(spread), cosf(spread)});

                // The arc from the beam end to centre + local, bent about centre.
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

    // The tractor companion's colour bytes (no tests), scaled by 1/255.
    unsigned char const* const color =
        static_cast<Archetype::CCliTractorArchetype const*>(owner->GetEquip()->EquipArch()->Companion)
            ->GetColor();
    m_Color.r = (float)color[0] * BYTE_TO_UNIT;
    m_Color.g = (float)color[1] * BYTE_TO_UNIT;
    m_Color.b = (float)color[2] * BYTE_TO_UNIT;

    // The ShapeDB find FDUMPs a miss.
    m_LineShape = g_EffectShapeDB.Find("line");
    if (m_LineShape == nullptr)
        return false;

    // The "bulb" record is only required.
    if (g_EffectShapeDB.Find("bulb") == nullptr)
        return false;

    LinkToTypeList();
    return true;
}
