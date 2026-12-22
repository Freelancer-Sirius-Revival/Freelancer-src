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
#include <cstring>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    constexpr float BYTE_TO_UNIT = 1.0f / 255.0f;

    // The tractor effect's type bucket, EFT_TRACTORBEAM.
    constexpr unsigned TRACTOR_BEAM_EFFECT_TYPE = EFT_TRACTORBEAM;

    // The beam draw's constants: LOOT_RADIUS_SCALE and SPARK_SPREAD_SCALE (0.8 pi) are
    // doubles.
    constexpr float LINE_JITTER_SCALE = 0.2f;
    constexpr float BEAM_WIDTH = 5.0f;
    constexpr double LOOT_RADIUS_SCALE = 0.2;
    constexpr float END_JITTER = 0.5f;
    constexpr double SPARK_SPREAD_SCALE = 2.5132741928100586;
    constexpr float SPARK_PULL_BACK = 0.3f;
    // The sparks drawn where an arm meets the loot, and their width.
    constexpr int SPARKS_PER_ARM = 5;
    constexpr float SPARK_WIDTH = 1.0f;
    // The drawn-arm count past which the draw stops; it is tested before each arm, so one more
    // arm than this is drawn at most.
    constexpr int ARM_DRAW_LIMIT = 10;

    // 1/RAND_MAX as a float.
    constexpr float RAND_UNIT = 1.0f / RAND_MAX;

    // The beam draw's 3DMathEngine, acquired on first use.
    CI3DMathEngine* s_TractorBeamMath = nullptr;

    // `rand() * scale * RAND_UNIT`, unrounded.
    // Retail: 0x0053ebe0
    double RandomScaled(float scale)
    {
        return (double)rand() * scale * RAND_UNIT;
    }

    // The wrapper's equipment, used as the CETractor without a type test.
    CETractor* BeamTractor(CCliTractorBeam const* self)
    {
        return static_cast<CETractor*>(self->GetOwner()->GetEquip());
    }

    // The point on the line from source along toLoot, `reach` away from source -- unscaled when
    // |toLoot|^2 is exactly 0. z keeps its product unrounded into the sum; x and y are rounded
    // first.
    Vector PointOnLootShell(Vector const& source, float const (&toLoot)[3], float reach)
    {
        double const lootDistanceSq = (double)toLoot[1] * toLoot[1] +
                                      (double)toLoot[2] * toLoot[2] +
                                      (double)toLoot[0] * toLoot[0];
        float shellX = toLoot[0];
        float shellY = toLoot[1];
        double shellZ = toLoot[2];
        if (lootDistanceSq != 0.0)
        {
            double const scale = reach / sqrt(lootDistanceSq);
            shellX = (float)(toLoot[0] * scale);
            shellY = (float)(toLoot[1] * scale);
            shellZ = toLoot[2] * scale;
        }
        Vector point;
        point.x = shellX + source.x;
        point.y = shellY + source.y;
        point.z = (float)(shellZ + source.z);
        return point;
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
    std::vector<TractorArm> const& arms = tractor->GetTractorArms();
    int drawn = 0;
    for (size_t armIndex = 0; armIndex < arms.size(); ++armIndex)
    {
        if (drawn > ARM_DRAW_LIMIT)
            break;
        TractorArm const& arm = arms[armIndex];

        // The watcher's target and the CLoot that holds it (GetTarget); either null skips the
        // arm without counting it.
        if (arm.TargetWatch.Target() == nullptr)
            continue;
        CLoot* const loot = arm.GetTarget();
        if (loot == nullptr)
            continue;

        // The source -> tip distance (rounded to float) and the unit direction.
        Vector const tip = arm.GetTipPos();
        float const toTip[3] = {tip.x - source.x, tip.y - source.y, tip.z - source.z};
        float const tipDistance = (float)(
            sqrt((double)toTip[1] * toTip[1] +
                 (double)toTip[2] * toTip[2] +
                 (double)toTip[0] * toTip[0]));
        double const invTipDistance = 1.0 / tipDistance;
        float const tipDir[3] = {(float)(toTip[0] * invTipDistance),
                                 (float)(toTip[1] * invTipDistance),
                                 (float)(toTip[2] * invTipDistance)};

        Vector const lootPos = loot->GetPosition();
        float const toLoot[3] = {lootPos.x - source.x, lootPos.y - source.y,
                                 lootPos.z - source.z};
        float const lootDistance = (float)(
            sqrt((double)toLoot[1] * toLoot[1] +
                 (double)toLoot[2] * toLoot[2] +
                 (double)toLoot[0] * toLoot[0]));

        // reach = distance to the loot's shell (0.2 x its physical radius), excess = how far the
        // tip is beyond it.
        Vector radiusCentre;
        float const radius =
            (float)(loot->GetPhysicalRadiusR(radiusCentre) * LOOT_RADIUS_SCALE);
        float const reach = lootDistance - radius;
        Vector endPoint = {tip.x, tip.y, tip.z};
        float const excess = tipDistance - reach;

        // Strictly past the shell (not NaN) the end stops on it.
        if (excess > 0.0f)
            endPoint = PointOnLootShell(source, toLoot, reach);

        // Two draws: the first (rounded) moves y, the second (unrounded) moves x.
        float const jitterY = (float)RandomScaled(END_JITTER);
        double const jitterX = RandomScaled(END_JITTER);
        endPoint.x = (float)(endPoint.x + jitterX);
        endPoint.y = endPoint.y + jitterY;

        // The straight beam, source -> end.
        line.Curved = false;
        line.Start = source;
        line.End = endPoint;
        line.Width = BEAM_WIDTH;
        Win3DDrawFuzzyLine(&line);

        // The same excess test again for the sparks.
        if (excess > 0.0f)
        {
            // The spread excess / radius * 0.8 pi.
            float const spread = (float)((double)excess / radius *
                                                    SPARK_SPREAD_SCALE);
            Vector lookDir = {toLoot[0], toLoot[1], toLoot[2]};
            Matrix const look = LookMatrixYup(lookDir);
            Matrix lookMatrix;
            for (int row = 0; row < 3; ++row)
            {
                for (int col = 0; col < 3; ++col)
                    lookMatrix.e[row][col] = look.e[row][col];
            }

            // The spark centre, 0.3f back along the beam from the loot; x and y subtract the
            // unrounded product, z the rounded one.
            float const centre[3] = {
                (float)(lootPos.x - (double)tipDir[0] * SPARK_PULL_BACK),
                (float)(lootPos.y - (double)tipDir[1] * SPARK_PULL_BACK),
                lootPos.z - tipDir[2] * SPARK_PULL_BACK};

            // sin kept as a double, cos rounded to float.
            double const sinSpread = sin((double)spread);
            float const cosSpread = (float)cos((double)spread);

            for (int spark = 0; spark < SPARKS_PER_ARM; ++spark)
            {
                // A direction on the cone about the look axis.
                double const theta = RandomScaled(TWO_PI_FLOAT);
                Vector coneDir;
                coneDir.x = (float)(cos(theta) * sinSpread);
                coneDir.y = (float)(sin(theta) * sinSpread);
                coneDir.z = cosSpread;

                Vector local;
                MathEngineCached(s_TractorBeamMath)->TransformMatrix(local, lookMatrix, coneDir);

                // The arc from the beam end to centre + local, bent about centre.
                line.End.x = local.x + centre[0];
                line.End.y = local.y + centre[1];
                line.End.z = local.z + centre[2];
                line.Control = {centre[0], centre[1], centre[2]};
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

CCliTractorBeam* CliTractorBeamCreate()
{
    CCliTractorBeam* const beam = static_cast<CCliTractorBeam*>(EffectAlloc(sizeof(CCliTractorBeam)));
    if (beam == nullptr)
        return nullptr;
    ::new (beam) CCliTractorBeam();
    return beam;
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
