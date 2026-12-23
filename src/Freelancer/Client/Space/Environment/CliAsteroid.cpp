// The asteroid field on the client: the loading of its file, the update and the draw.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp (billboard part in
// SpaceTerrainRenderComp.cpp).

#include "CliAsteroid.h"
#include "CliAsteroidInternal.h"

#include "AsteroidBillboardBatch.h"
#include "CliDynamicAsteroidGameobj.h"
#include "CliAsteroidMed.h"
#include "NebulaEffect.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "DACOM/IIDs.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/INIColor.h"
#include "Core/GameOptions.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include <list>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

// SetMaxCliasteroidExclusionDistance with a distance in double.
struct CliAsteroidExclusionInline
{
    static void SetMaxCliDist(Exclusion::CAsteroidExclusionZoneMgr* mgr, double dist)
    {
        mgr->m_MaxCliDist = (float)(dist * dist);
    }
};

namespace
{
    // The scales at detail 0. At detail 1 they are 1.
    constexpr float FILL_SCALE_AT_ZERO_DETAIL = 0.65f;
    constexpr float DYNAMIC_SCALE_AT_ZERO_DETAIL = 0.5f;
    // In cubes beyond the fill distance: the end of the near fade of the billboards and the margin
    // of the near field.
    constexpr float CUBE_MARGIN_FACTOR = 1.25f;
    // Times the fill distance.
    constexpr float CLI_EXCLUSION_REACH_FACTOR = 1.25f;
    constexpr float DYNAMIC_EXCLUSION_DIST = 100.0f;
    // Seconds. The first update sorts the exclusion zones, because the timer starts above the
    // period.
    constexpr float EXCLUSION_SORT_PERIOD = 0.5f;
    constexpr float EXCLUSION_SORT_TIMER_EXPIRED = 100.0f;
    // Beyond the surface of the zone the exclusion bands fade out over this distance.
    constexpr float EXCLUSION_BAND_FADE_DIST = 1000.0f;
    // Values of the option GAME_OPT_ASTEROID_EXT.
    constexpr int ASTEROID_EXT_OFF = 0;
    constexpr int ASTEROID_EXT_NO_BILLBOARDS = 1;
    constexpr int ASTEROID_EXT_ALL = 2;
    constexpr int ASTEROID_EXT_COUNT = 3;
    constexpr float LIGHT_AROUND_RADIUS = 250.0f;
    // A cube at the edge of the zone or almost faded is not drawn.
    constexpr float MIN_CUBE_IMMERSION = 0.001f;
    constexpr float MIN_CUBE_ALPHA = 0.001f;
} // namespace

namespace
{
    float& AsteroidDetailScalar()
    {
        static float detail = 1.0f;
        return detail;
    }

    // [Asteroids] distance_scale: a factor for the fill distance of every field.
    float s_AsteroidDistanceScale = 1.0f;

    const DecompExtended::Key ASTEROID_DISTANCE_KEYS[] = {
        DecompExtended::Float("Asteroids", "distance_scale", &s_AsteroidDistanceScale, 1.0f,
                              DecompExtended::SIDE_CLIENT, "factor",
                              "Factor on the fill_dist of every asteroid field, on top of the "
                              "asteroid detail option. Above 1 static asteroids and billboards "
                              "reach farther and cost frame rate. Multiplayer advantage: "
                              "asteroids drawn farther away.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_AsteroidDistanceKeysRegistration(ASTEROID_DISTANCE_KEYS);

    // The fields of the system. Not a static variable inside a function: the list must be
    // constructed before WinMain registers ClientAtExitTeardown with atexit. That function destroys
    // the fields, and the list would otherwise be destroyed before it runs.
    std::list<CliAsteroid*> s_CliAsteroidFields;

    // Retail: 0x005201d0
    std::list<CliAsteroid*>& Registry()
    {
        return s_CliAsteroidFields;
    }
} // namespace

int FloatToIntTrunc(float v)
{
    return (int)v;
}

// A field without its file only stores the scale.
// Retail: 0x00524880
void CliAsteroid::ApplyDetail(float detail)
{
    // Asteroids with a collision surface exist within this distance.
    double const oneMinusDetail = 1.0 - detail;
    m_FillDetailScale = (float)(
        (oneMinusDetail * FILL_SCALE_AT_ZERO_DETAIL + detail) * s_AsteroidDistanceScale);
    if (!m_Loaded || m_CmnField == nullptr)
        return;

    double const fillDist = (double)m_FillDist * m_FillDetailScale;
    m_CmnField->SetFillDist((int)fillDist);

    if (m_HasBillboards)
    {
        float const fadeNear = m_FillDist * m_FillDetailScale;
        m_Billboard.SetFadePlanes(fadeNear, fadeNear + m_CubeSize * CUBE_MARGIN_FACTOR);
        m_Billboard.SetQuality(detail);
    }

    if (m_ExclusionMgr != nullptr)
        CliAsteroidExclusionInline::SetMaxCliDist(m_ExclusionMgr, fillDist * CLI_EXCLUSION_REACH_FACTOR);

    // The dynamic asteroids are created again in the new number.
    float const dynDetail = (float)(
        (double)(1.0f - detail) * DYNAMIC_SCALE_AT_ZERO_DETAIL + detail);
    float const invDyn = 1.0f / dynDetail;
    for (std::unique_ptr<CliDynamicAsteroid> const& manager : m_DynamicAsteroids)
    {
        manager->ReleaseSlots();
        manager->ResizeSlots(dynDetail, invDyn);
    }
}

// Retail: 0x005201e0
CliAsteroid::CliAsteroid()
{
    m_DiffuseColor = {1.0f, 1.0f, 1.0f};
    m_AmbientColor = {1.0f, 1.0f, 1.0f};

    CmnAsteroid::AsteroidField* field =
        CmnAsteroid::CreateAsteroidField(StarSysGetActiveSystemID());
    m_CmnField = field;
    if (field != nullptr)
    {
        field->AddRef();
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "NO cmn field created for client asteroid field");
    }

    m_CubeSize = 400;
    m_FillDist = 1200;
    m_MaxAlpha = 1.0f;
    m_FillDetailScale = s_AsteroidDistanceScale;
    m_Loaded = false;
    m_ContainsFogZone = false;
    m_EmptyCubeFreq = 0.0f;
    m_AmbientIncrease0 = 0;
    m_AmbientIncrease1 = 0;
    m_AmbientIncrease2 = 0;

    m_ExclusionMgr = nullptr;
    m_FogNebula = nullptr;
    m_ExclusionSortTimer = EXCLUSION_SORT_TIMER_EXPIRED;

    m_ExclusionPieceCount = 0;

    Zone = nullptr;
    m_HasBand = false;
    m_HasExclusionBands = false;
    m_HasBillboards = false;
    m_NebulaLookupPending = true;
}

// [Field]
void CliAsteroid::ParseFieldSection(INIReader& reader, int& lod)
{
    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("cube_size"))
        {
            CmnAsteroid::ReadCubeSize(reader, m_CubeSize);
        }
        else if (reader.IsValue("fill_dist"))
        {
            m_FillDist = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("LOD"))
        {
            // MergeCubeMesh limits it to the levels that a mesh has.
            lod = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("tint_field"))
        {
            m_DiffuseColor = ReadColor255(reader);
            m_AmbientColor = m_DiffuseColor;
        }
        else if (reader.IsValue("diffuse_color"))
        {
            m_DiffuseColor = ReadColor255(reader);
        }
        else if (reader.IsValue("ambient_color"))
        {
            m_AmbientColor = ReadColor255(reader);
        }
        else if (reader.IsValue("ambient_increase"))
        {
            m_AmbientIncrease0 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(0));
            m_AmbientIncrease1 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(1));
            m_AmbientIncrease2 = (unsigned char)FloatToIntTrunc(reader.GetValueFloat(2));
        }
        else if (reader.IsValue("empty_cube_frequency"))
        {
            m_EmptyCubeFreq = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_alpha"))
        {
            m_MaxAlpha = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("test_asteroid_placement"))
        {
            m_TestPlacement = true;
        }
        else if (reader.IsValue("contains_fog_zone"))
        {
            m_ContainsFogZone = true;
        }
    } while (reader.ReadValue());
}

void CliAsteroid::TintBand(AsteroidBand& band)
{
    band.ApplyTints(&m_DiffuseColor, &m_AmbientColor);
    ColorRGB const increase = {(float)m_AmbientIncrease0, (float)m_AmbientIncrease1,
                               (float)m_AmbientIncrease2};
    band.SetAmbientIncrease(increase * (1.0f / 255.0f));
}

// [ExclusionBand]
void CliAsteroid::LoadExclusionBandSection(INIReader& reader)
{
    INIReader::State exState;
    reader.GetState(exState);

    m_ExclusionBands.emplace_back();
    AsteroidBand& band = m_ExclusionBands.back();
    band.ParseINI(reader, &m_Shapes);

    // The section is read a second time for the zone.
    reader.SetState(exState);
    while (reader.ReadValue())
    {
        if (!reader.IsValue("zone"))
            continue;
        char const* nick = reader.GetValueString();
        Universe::IZone const* z = Universe::GetZone(nick);
        if (z == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Exband (exclusion zone band) linked to "
                  "missing Zone (%s)",
                  __FILE__, __LINE__,
                  nick);
        }
        else
        {
            band.SetZone(const_cast<Universe::IZone*>(z));
        }
    }
}

// [DynamicAsteroids]
void CliAsteroid::LoadDynamicAsteroidsSection(INIReader& reader)
{
    INIReader::State savedDyn;
    reader.GetState(savedDyn);

    m_DynamicAsteroids.push_back(std::make_unique<CliDynamicAsteroid>(m_CmnField));
    CliDynamicAsteroid* const dyn = m_DynamicAsteroids.back().get();

    double const detail = AsteroidDetailScalar();
    double const detailScale = (1.0 - detail) * DYNAMIC_SCALE_AT_ZERO_DETAIL + detail;
    dyn->SetDetailScale((float)detailScale);
    dyn->InvDetailScale = (float)(1.0 / detailScale);

    dyn->ParseINI(reader);

    // The section is read a second time for the zone. Without one the rocks belong to the zone of
    // the field.
    reader.SetState(savedDyn);
    bool zoneSet = false;
    while (reader.ReadValue())
    {
        if (!reader.IsValue("zone"))
            continue;

        char const* nick = reader.GetValueString();
        Universe::IZone* z = const_cast<Universe::IZone*>(
            Universe::GetZone(nick));
        if (z == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: DynamicAsteroids, linked to missing "
                  "Zone (%s)",
                  __FILE__, __LINE__, nick);
        }
        else
        {
            dyn->SetZone(z);
            zoneSet = true;
        }
    }
    if (!zoneSet && Zone != nullptr)
        dyn->SetZone(Zone);

    dyn->ApplyParentTints(this);
}

// The exclusion zones can ask for more billboards than the field. m_DensityScale hides the surplus
// elsewhere.
void CliAsteroid::RaiseBillboardCount()
{
    if (m_ExclusionMgr == nullptr)
    {
        m_Billboard.m_DensityScale = 1.0f;
        return;
    }

    int use = m_Billboard.m_Count;
    int const maxBb = m_ExclusionMgr->GetMaxBillboardCount();
    if (use < maxBb)
        use = maxBb;
    int const oldCount = m_Billboard.m_Count;
    m_Billboard.m_Count = use;
    m_Billboard.m_DensityScale = (float)oldCount / (float)use;
    m_ExclusionMgr->NormalizeBillboardDensity(use);
}

// The common field reads the same file again, before the meshes are built.
// Retail: 0x00520850
void CliAsteroid::LoadFieldINI(char const* fieldINIRel)
{
    INIReader reader;

    char fieldINIPath[MAX_PATH] = {};
    GetFileSysPath(fieldINIPath, fieldINIRel, DALib::g_DataFileSystem);

    m_CubeSize = ASTEROID_DEFAULT_CUBE_SIZE;
    m_EmptyCubeFreq = 0.0f;
    int lod = 0;
    m_MaxAlpha = 1.0f;
    m_HasBand = false;
    m_HasBillboards = false;
    m_HasExclusionBands = false;
    m_TestPlacement = false;

    if (Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Asteroid field (%s) must be hooked up to a zone",
              __FILE__, __LINE__, fieldINIRel);
    }

    m_ExclusionBands.clear();
    m_DynamicAsteroids.clear();

    if (!reader.Open(fieldINIPath, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: asteroid field ini file (%s) could not be opened",
              __FILE__, __LINE__, fieldINIRel);
    }
    else
    {
        m_Loaded = true;

        INIReader::State saved;
        reader.GetState(saved);

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (!reader.IsValue("file"))
                        continue;
                    char const* rel = reader.GetValueString();
                    char const* full = GetFullFilename(rel);
                    m_Shapes.Load(full, nullptr);
                }
            }
            else if (reader.IsHeader("Field"))
            {
                ParseFieldSection(reader, lod);
            }
            else if (reader.IsHeader("Band"))
            {
                m_HasBand = true;
                this->m_Band.ParseINI(reader, &m_Shapes);
                TintBand(m_Band);
            }
            else if (reader.IsHeader("ExclusionBand"))
            {
                LoadExclusionBandSection(reader);
            }
            else if (reader.IsHeader("AsteroidBillboards"))
            {
                m_HasBillboards = true;
                m_Billboard.SetQuality(AsteroidDetailScalar());
                m_Billboard.ParseINI(reader, &m_Shapes);
                m_Billboard.ApplyTints(&m_DiffuseColor, &m_AmbientColor);
            }
            else if (reader.IsHeader("DynamicAsteroids"))
            {
                LoadDynamicAsteroidsSection(reader);
            }
        }

        // The common field reads the file from the start.
        if (m_CmnField != nullptr)
        {
            reader.SetState(saved);
            m_CmnField->Load(reader, m_CubeSize);
            m_CmnField->SetFillDist((int)(
                (double)m_FillDist * m_FillDetailScale));
            m_CmnField->SetEmptyFreq(m_EmptyCubeFreq);
            m_ExclusionMgr = m_CmnField->GetExclusionMgr();
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: client asteroid field (%s) must be connected to common "
                  "asteroid field before calling load",
                  __FILE__, __LINE__, fieldINIRel);
        }

        if (m_HasBillboards)
            RaiseBillboardCount();
    }

    // The pieces are numbered through all bands, the one of the field first.
    int pieceCursor = 0;
    if (m_HasBand)
    {
        this->m_Band.SetZone(Zone);
        this->m_Band.BuildExclusionRings();
        pieceCursor = this->m_Band.GetRenderParts();
    }
    m_ExclusionPieceCount = 0;
    if (!m_ExclusionBands.empty())
        m_HasExclusionBands = true;
    for (AsteroidBand& band : m_ExclusionBands)
    {
        TintBand(band);
        band.BuildExclusionRings();
        band.FirstPiece = pieceCursor;
        int const pieceCount = band.GetRenderParts();
        pieceCursor += pieceCount;
        m_ExclusionPieceCount += (unsigned)pieceCount;
    }

    if (m_HasBillboards)
    {
        m_Billboard.m_ZoneRef = Zone;
        m_Billboard.EnsureRocks();
        float const fadeNear = m_FillDist * m_FillDetailScale;
        m_Billboard.SetFadePlanes(fadeNear, fadeNear + m_CubeSize * CUBE_MARGIN_FACTOR);
    }

    if (m_ExclusionMgr != nullptr)
    {
        CliAsteroidExclusionInline::SetMaxCliDist(
            m_ExclusionMgr, (double)m_FillDist * m_FillDetailScale * CLI_EXCLUSION_REACH_FACTOR);
        m_ExclusionMgr->SetMaxDynamicasteroidExclusionDistance(DYNAMIC_EXCLUSION_DIST);
    }

    MergeCubeMesh(lod, fieldINIRel);
}

// False without the zone; the field is then destroyed. A field without its file stays.
// Retail: 0x0051ff50
bool CliAsteroidCreateAndLoad(char const* fieldINIRel, char const* zoneNickname)
{
    CliAsteroid* const obj = new CliAsteroid;
    Registry().push_back(obj);

    Universe::IZone* zone = Universe::GetNonConstZone(zoneNickname);
    if (zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: AsteroidField (%s) linked to missing Zone (%s); the field is "
                "left out\n",
                __FILE__, __LINE__, fieldINIRel,
                zoneNickname);
        Registry().pop_back();
        delete obj;
        return false;
    }

    // Other shapes are loaded all the same.
    unsigned const shape = zone->GetShape();
    if (shape != Universe::ZONE_SHAPE_SPHERE && shape != Universe::ZONE_SHAPE_ELLIPSOID)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Asteroid field (%s) hooked up to zone (%s) which is not a "
              "valid shape",
              __FILE__, __LINE__, fieldINIRel,
              zoneNickname);
    }

    obj->Zone = zone;
    if (obj->GetCmnField() != nullptr)
        obj->GetCmnField()->SetZone(zone);

    obj->ApplyDetail(AsteroidDetailScalar());
    obj->LoadFieldINI(fieldINIRel);
    return true;
}

// Retail: 0x005201c0
unsigned CliAsteroidRegistryCount()
{
    return (unsigned)Registry().size();
}

// Retail: 0x00520130
void CliAsteroidUpdateFields(CSpaceCamera* camera, float dt)
{
    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;
    for (CliAsteroid* const field : Registry())
        field->Update(camera, dt);
}

// Retail: 0x005200b0
void CliAsteroidDestroyAll()
{
    for (CliAsteroid* const field : Registry())
        delete field;
    Registry().clear();
}

// Retail: 0x005205d0
CliAsteroid::~CliAsteroid()
{
    if (m_CmnField != nullptr)
    {
        m_CmnField->Release();
        m_CmnField = nullptr;
    }
    m_Shapes.Clear();
}

// Retail: 0x005267f0
void CliAsteroidApplyGlobalDetail(float detail)
{
    AsteroidDetailScalar() = detail;
    CSpaceApp::RaiseActiveCameraCut(); // new places for the billboards
    for (CliAsteroid* const field : Registry())
        field->ApplyDetail(detail);
}

// Retail: 0x00524730
int CliAsteroid::PieceCount()
{
    return m_Band.GetRenderParts() + (int)m_ExclusionPieceCount;
}

// The common field has moved its cubes before.
// Retail: 0x00522070
void CliAsteroid::Update(CSpaceCamera* cam, float dt)
{
    if (m_NebulaLookupPending && Zone != nullptr)
    {
        m_FogNebula = StarSysFindNebula(&Zone->GetPos(), nullptr, nullptr);
    }
    m_NebulaLookupPending = false;

    const Vector* const pos3 = AsCamera(cam)->GetPosition();
    Vector camPos = *pos3;

    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;

    m_ExclusionSortTimer += dt;
    if (m_ExclusionSortTimer > EXCLUSION_SORT_PERIOD || cam->Cut)
    {
        m_ExclusionSortTimer = 0.0f;
        if (m_ExclusionMgr != nullptr)
            m_ExclusionMgr->Sort(&camPos);
    }

    if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && m_CmnField != nullptr)
    {
        CliAsteroidCubeMap& cubes = m_Cubes;

        for (CmnAsteroid::AsteroidMarker* event = m_CmnField->GetChanges();
             event != nullptr; event = event->Next)
        {
            CliAsteroidCubeMap::iterator it = cubes.find(event->CubeID);
            if (it == cubes.end())
            {
                it = cubes.insert(std::pair<unsigned long const, CliAsteroidCube>(
                                      event->CubeID, CliAsteroidCube()))
                         .first;
                CliAsteroidCube& value = it->second;
                // The place of the cube.
                CmnAsteroid::AsteroidCube* const cube = m_CmnField->FindCube(event->CubeID);
                if (cube != nullptr)
                {
                    value.CubeID = cube->GetID();
                    value.Orient = cube->Orient;
                    value.Pos = cube->Pos;
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                          __FILE__, __LINE__,
                          "no cmn cube found");
                }
            }
            it->second.ApplyEvent(event);
        }

        CliAsteroidCubeMap::iterator cubeIt = cubes.begin();
        while (cubeIt != cubes.end())
        {
            if (cubeIt->second.Asteroids.size() == 0)
                cubeIt = cubes.erase(cubeIt);
            else
                ++cubeIt;
        }

        for (std::unique_ptr<CliDynamicAsteroid> const& manager : m_DynamicAsteroids)
            manager->Update(cam, dt, m_ExclusionMgr);
    }

    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || m_CmnField == nullptr)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) <= ASTEROID_EXT_OFF)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) >= ASTEROID_EXT_COUNT)
        return;

    if (m_HasBand)
        m_Band.Update(&camPos);

    // All exclusion bands fade together.
    if (!m_HasExclusionBands)
        return;
    float const fraction = m_CmnField->NearFieldFraction(camPos, EXCLUSION_BAND_FADE_DIST);
    for (AsteroidBand& band : m_ExclusionBands)
    {
        band.SetMaxAlpha(fraction);
        band.Update(&camPos);
    }
}

// Retail: 0x00524740
float* CliAsteroid::GetPiecePos(int pieceIndex, float* outXYZ)
{
    int const primary = this->m_Band.GetRenderParts();
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPiecePos(pieceIndex, outXYZ);

    for (AsteroidBand& band : m_ExclusionBands)
    {
        int const base = band.FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band.GetRenderParts())
            return band.GetPiecePos(pieceIndex, outXYZ);
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          __FILE__, __LINE__,
          "bad piece number supplied to get_piece_pos in asteroid field");
    outXYZ[0] = 0.0f;
    outXYZ[1] = 0.0f;
    outXYZ[2] = 0.0f;
    return outXYZ;
}

// Retail: 0x005247f0
float CliAsteroid::GetPieceRadius(int pieceIndex)
{
    int const primary = this->m_Band.GetRenderParts();
    if (pieceIndex < primary && pieceIndex >= 0)
        return this->m_Band.GetPieceRadius(pieceIndex);

    for (AsteroidBand& band : m_ExclusionBands)
    {
        int const base = band.FirstPiece;
        if (pieceIndex >= base && pieceIndex < base + band.GetRenderParts())
            return band.GetPieceRadius(pieceIndex);
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          __FILE__, __LINE__,
          "bad piece number supplied to get_piece_radius in asteroid field");
    return 1.0f;
}

void CliAsteroidForEach(CliAsteroidVisitFn fn, void* ctx)
{
    for (CliAsteroid* const field : Registry())
        fn(field, ctx);
}

// Bands lie beyond the far plane of the camera, so it is moved out during the draw.
// Retail: 0x00522850
void CliAsteroid::DrawFarPiece(CSpaceCamera* cam, int pieceIndex)
{
    if (!m_HasBand && !m_HasExclusionBands)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) == ASTEROID_EXT_OFF)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_ASTEROID_EXT) >= ASTEROID_EXT_COUNT)
        return;

    ICamera* const camera = AsCamera(cam);
    float const savedNear = camera->GetZNear();
    float const savedFar = camera->GetZFar();
    cam->ZNear = savedNear;
    cam->ZFar = g_DistantFarPlane;

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DEnable(WIN3D_BLEND);
    Win3DApplyCamera(camera);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

    int savedAlphaRef = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);

    int const primaryCount = m_Band.GetRenderParts();
    int const primaryBase = m_Band.FirstPiece;
    if (pieceIndex < primaryCount + primaryBase)
    {
        m_Band.DrawPiece(pieceIndex);
    }
    else
    {
        for (AsteroidBand& exBand : m_ExclusionBands)
        {
            int const exBase = exBand.FirstPiece;
            if (pieceIndex >= exBase && pieceIndex < exBase + exBand.GetRenderParts())
            {
                exBand.DrawPiece(pieceIndex);
                break;
            }
        }
    }

    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_CULL_FACE);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);

    cam->ZNear = savedNear;
    cam->ZFar = savedFar;
    Win3DApplyCamera(camera);
}

// Applies the lights near the point to the renderer and raises the ambient light by
// ambient_increase.
// Retail: 0x00522700
void CliAsteroid::LightAround(CSpaceCamera* cam, float distance)
{
    ICamera* const camera = AsCamera(cam);

    // A field with contains_fog_zone takes the fog of the nebula the camera is in.
    float fogFactor = 1.0f;
    if (m_ContainsFogZone)
    {
        CNebulaEffect* const controller = GetSpaceFieldController();
        if (controller != nullptr && GetSpaceFieldEnclosure() != FIELD_ENCLOSURE_NONE)
        {
            m_FogNebula = controller;
            fogFactor = controller->GetInsideFade();
        }
        else
        {
            m_FogNebula = nullptr;
        }
    }

    Vector const point =
        *camera->GetPosition() + GetMatrixColumn(*camera->GetOrientation(), 2) * distance;
    SpaceApplyObjectLighting(&point, LIGHT_AROUND_RADIUS, cam, m_FogNebula, fogFactor, true);

    unsigned char ambient[3];
    EngineLightGetAmbientRGBBytes(ambient);
    int r = (int)m_AmbientIncrease0 + (int)ambient[0];
    int g = (int)m_AmbientIncrease1 + (int)ambient[1];
    int b = (int)m_AmbientIncrease2 + (int)ambient[2];
    if (r > 0xff)
        r = 0xff;
    if (g > 0xff)
        g = 0xff;
    if (b > 0xff)
        b = 0xff;
    unsigned char raised[3];
    raised[0] = (unsigned char)r;
    raised[1] = (unsigned char)g;
    raised[2] = (unsigned char)b;
    EngineLightSetAmbientRGBBytes(raised);
}

// lod: the key LOD of [Field]. fieldINIRel is only for messages.
void CliAsteroid::MergeCubeMesh(int lod, char const* fieldINIRel)
{
    m_Mesh.Clear();

    if (m_CmnField != nullptr)
    {
        for (CmnAsteroid::AsteroidCubeArchEntry const& entry : m_CmnField->ArchList)
        {
            Archetype::CAsteroidArchetype* const arch = entry.Arch;
            IMeshRead* mesh = nullptr;
            IRenderableMesh* rMesh = nullptr;

            int const engineIndex = (int)arch->EngineIndex;
            if (DALib::g_Engine->QueryEngineComponent(engineIndex, IID_IMeshRead,
                                                    reinterpret_cast<void**>(&mesh)) < 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: IMeshRead query failed, on asteroid arch (%s)",
                      __FILE__, __LINE__,
                      arch->Nickname.GetLogString());
            }

            if (mesh != nullptr)
            {
                m_Mesh.TakeMaterial(mesh);

                // The limit of this mesh also applies to the next one.
                int lodCount = 0;
                DALib::g_Renderer->GetArchetypeLODCount(
                    (intptr_t)engineIndex, &lodCount);
                if (lod + 1 > lodCount)
                    lod = lodCount - 1;
                if (lod < 0)
                    lod = 0;
                DALib::g_Renderer->SetArchetypeLOD(
                    (intptr_t)engineIndex, lod);

                if (DALib::g_Engine->QueryEngineComponent(
                        engineIndex, IID_IRenderableMesh,
                        reinterpret_cast<void**>(&rMesh)) < 0)
                {
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: IRenderableMesh query failed, on asteroid arch "
                          "(%s)",
                          __FILE__, __LINE__,
                          arch->Nickname.GetLogString());
                }

                if (rMesh != nullptr)
                    m_Mesh.Append(rMesh, entry.Orient, entry.Extent);
            }

            if (rMesh != nullptr)
                rMesh->Release();
            if (mesh != nullptr)
                mesh->Release();
        }
    }

    if (!m_Mesh.HasMaterial())
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: no material found for asteroids in field (%s)",
              __FILE__, __LINE__, fieldINIRel);
    }
}

namespace
{
    // [Asteroids] draw_near_field
    bool s_DrawNearFieldAsteroids = true;

    const DecompExtended::Key ASTEROID_KEYS[] = {
        DecompExtended::Bool("Asteroids", "draw_near_field", &s_DrawNearFieldAsteroids, true,
                           DecompExtended::SIDE_CLIENT,
                           "Draw the static asteroids around the camera. Off, a field shows only "
                           "its dynamic asteroids, billboards and bands. Multiplayer advantage "
                           "when off: a clear view through asteroid fields."),
    };

    DecompExtended::Registration s_AsteroidKeysRegistration(ASTEROID_KEYS);
    // Pairs of a state and a value up to a state of 0.
    unsigned const RS_ASTEROID_CULL[] = {D3DRS_COLORVERTEX, 0, 0};

    // The coordinates are multiples of the cube size, apart from rounding.
    int AsteroidCubeCoord(float v)
    {
        return (int)(v > 0.0f ? v + 0.1f : v - 0.1f);
    }

    void AsteroidExtend(int v, int* minimum, int* maximum)
    {
        if (v < *minimum)
            *minimum = v;
        else if (v > *maximum)
            *maximum = v;
    }

} // namespace

int AsteroidFtol(double x)
{
    return (int)(long long)x;
}

// line: for the message when the lock fails.
bool CliAsteroid::UploadMesh(VertexMemoryLock* desc, int line)
{
    if (!m_Mesh.Upload(*desc))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, line,
              "Vertex buffer copy in asteroid field failed");
        return false;
    }
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    BillboardApplyRenderStates(pipe, RS_ASTEROID_CULL);
    if (m_MaxAlpha < 1.0f)
    {
        BillboardApplyRenderStates(pipe, RS_ASTEROID_BLEND);
        pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);
    }
    else
    {
        BillboardApplyRenderStates(pipe, RS_ASTEROID_OPAQUE);
        pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_OPAQUE);
    }
    return true;
}

// Also gives the share of empty cubes at this place.
bool CliAsteroid::IsCubeExcluded(Vector const& cubePos, float& outEmptyFreq) const
{
    outEmptyFreq = m_EmptyCubeFreq;
    if (m_ExclusionMgr == nullptr)
        return false;
    float dist = EXCLUSION_DIST_NONE;
    if (m_ExclusionMgr->IsExcluded(cubePos, Exclusion::EOT_CLI_ASTEROID, &dist))
        return true;
    if (dist >= 0.0f)
        outEmptyFreq = dist;
    return false;
}

// Draws the merged mesh in every cube in view. The cube around the camera is drawn also when the
// walk misses it.
// Retail: 0x00522a60
void CliAsteroid::DrawNearField(CSpaceCamera* cam)
{
    if (m_CmnField == nullptr)
        return;
    // Reported by CliAsteroidCreateAndLoad.
    if (Zone == nullptr)
        return;
    if (m_TestPlacement)
        return;
    ICamera* const camera = AsCamera(cam);
    CmnAsteroid::AsteroidField* const cmn = m_CmnField;

    Transform viewXform = *camera->GetViewTransform();

    float const fovY = camera->GetFovYDeg() * DEGREES_TO_RADIANS_FLOAT;
    // The side planes of the frustum, which is wider on a wide screen than GetHalfFovXDeg.
    float const tanY = tanf(fovY);
    float const tanX = tanY * camera->GetAspect();
    float const halfFovX = atanf(tanX);

    Matrix const& orientation = *camera->GetOrientation();
    Vector const camPos = *camera->GetPosition();
    Vector const right = GetMatrixColumn(orientation, 0);
    Vector const up = GetMatrixColumn(orientation, 1);
    Vector const forward = -GetMatrixColumn(orientation, 2);

    // Pointing inwards.
    Vector const rightNormal = forward * sinf(halfFovX) - right * cosf(halfFovX);
    Vector const leftNormal = forward * sinf(halfFovX) + right * cosf(halfFovX);
    Vector const topNormal = forward * sinf(fovY) - up * cosf(fovY);
    Vector const bottomNormal = forward * sinf(fovY) + up * cosf(fovY);

    float const margin = m_CubeSize * CUBE_MARGIN_FACTOR;
    Vector const nearPt = camPos - forward * margin;

    float const fill = m_FillDist * m_FillDetailScale;

    // The bounds of the cubes to visit, from the camera and the corners of the view at the fill
    // distance.
    int minX = 0;
    int maxX = 0;
    int minY = 0;
    int maxY = 0;
    int minZ = 0;
    int maxZ = 0;
    {
        Vector const seed = cmn->ClosestCubePos(camPos - forward * (float)m_CubeSize);
        minX = maxX = AsteroidCubeCoord(seed.x);
        minY = maxY = AsteroidCubeCoord(seed.y);
        minZ = maxZ = AsteroidCubeCoord(seed.z);
    }

    {
        Vector const ahead = forward * fill;
        Vector const toRight = right * (tanX * fill);
        Vector const toTop = up * (tanY * fill);
        Vector const corners[4] = {ahead + toRight + toTop, ahead + toRight - toTop,
                                   ahead - toRight - toTop, ahead - toRight + toTop};
        for (Vector const& corner : corners)
        {
            Vector const snapped = cmn->ClosestCubePos(camPos + corner);
            AsteroidExtend(AsteroidCubeCoord(snapped.x), &minX, &maxX);
            AsteroidExtend(AsteroidCubeCoord(snapped.y), &minY, &maxY);
            AsteroidExtend(AsteroidCubeCoord(snapped.z), &minZ, &maxZ);
        }
    }

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int savedAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);

    bool blendState = m_MaxAlpha < 1.0f;
    bool fading = m_MaxAlpha < 1.0f;

    // A transparent field has no lighting, only a white ambient light.
    int savedZWrite = 0;
    pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
    if (fading)
    {
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        CEngineLight::ClearRegisteredList();
        unsigned char const white[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(white);
    }

    D3DMATERIAL8 material = AsteroidMaterial(m_DiffuseColor, m_AmbientColor,
                                             GetGameOption(GAME_OPT_LIGHTING) != 0 && !fading);

    float const halfCube = m_CubeSize * 0.5f;
    float const reach = fill + margin;
    float const fadeStart = reach - halfCube;

    unsigned long const playerCubeID =
        CmnAsteroid::ComputeCubeID(cmn->ClosestCubePos(camPos));
    bool playerCubeSeen = false;
    bool first = true;
    VertexMemoryLock desc = {};

    for (int x = minX; x <= maxX; x += m_CubeSize)
    {
        for (int y = minY; y <= maxY; y += m_CubeSize)
        {
            for (int z = minZ; z <= maxZ; z += m_CubeSize)
            {
                Vector const cubePos = cmn->ClosestCubePos({(float)x, (float)y, (float)z});
                Vector const delta = cubePos - nearPt;

                float const depth = fabsf(Dot(forward, delta));
                if (depth > reach)
                    continue;

                // Outside the view to the side.
                float const sideX = Dot(delta, right);
                if (fabsf(sideX) > tanX * depth &&
                    Dot(sideX > 0.0f ? rightNormal : leftNormal, delta) < 0.0f)
                    continue;

                float const sideY = Dot(delta, up);
                if (fabsf(sideY) > tanY * depth &&
                    Dot(sideY > 0.0f ? topNormal : bottomNormal, delta) < 0.0f)
                    continue;

                if (!(Zone->GetImmersion(cubePos) > MIN_CUBE_IMMERSION))
                    continue;

                float freq = 0.0f;
                bool const excluded = IsCubeExcluded(cubePos, freq);

                unsigned long const cubeID = CmnAsteroid::ComputeCubeID(cubePos);
                if (cubeID == CmnAsteroid::NO_CUBE_ID)
                    continue;
                if (excluded)
                    continue;
                if (cubeID == playerCubeID)
                    playerCubeSeen = true;

                Matrix orient(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
                if (!CmnAsteroid::ComputeCubeOrientation(cubeID, &orient, cmn->GetRotations(),
                                                           freq))
                    continue;

                // One upload for all cubes.
                if (first)
                {
                    first = false;
                    if (!UploadMesh(&desc, __LINE__))
                        return;
                }

                Transform cubeXform;
                cubeXform.rotation = orient;
                cubeXform.translation = cubePos;
                SetAsteroidTransform(cubeXform, viewXform);

                // The last half cube fades out.
                if (fadeStart < depth)
                {
                    float const alpha = (reach - depth) / halfCube * m_MaxAlpha;
                    material.Diffuse.a = alpha;
                    if (alpha <= MIN_CUBE_ALPHA)
                        continue;
                }
                else
                {
                    material.Diffuse.a = m_MaxAlpha;
                }

                m_Mesh.Draw(desc, material, blendState);
            }
        }
    }

    // The cube around the camera does not fade.
    if (!playerCubeSeen && playerCubeID != 0)
    {
        Vector const playerPos = cmn->ClosestCubePos(camPos);
        if (Zone->GetImmersion(playerPos) > MIN_CUBE_IMMERSION)
        {
            float freq = 0.0f;
            bool const excluded = IsCubeExcluded(playerPos, freq);
            Matrix orient(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            if (!excluded &&
                CmnAsteroid::ComputeCubeOrientation(playerCubeID, &orient, cmn->GetRotations(),
                                                      freq))
            {
                if (first && !UploadMesh(&desc, __LINE__))
                    return;
                Transform cubeXform;
                cubeXform.rotation = orient;
                cubeXform.translation = playerPos;
                SetAsteroidTransform(cubeXform, viewXform);
                material.Diffuse.a = m_MaxAlpha;
                m_Mesh.Draw(desc, material, blendState);
            }
        }
    }

    pipe->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
}

// The parts share the lighting. A transparent near field changes it, so it is computed again.
// Retail: 0x005225d0
void CliAsteroid::Tick(CSpaceCamera* cam)
{
    bool ambientDone = false;
    const Vector* const pos3 = AsCamera(cam)->GetPosition();
    Vector camPos = *pos3;

    if (m_HasBillboards && GetGameOption(GAME_OPT_ASTEROID_EXT) > ASTEROID_EXT_NO_BILLBOARDS &&
        GetGameOption(GAME_OPT_EFFECTS_GROUP) != 0 &&
        m_Billboard.NearCamera(camPos))
    {
        LightAround(cam, ASTEROID_LIGHT_BEHIND);
        ambientDone = true;
        m_Billboard.Draw(cam, m_ExclusionMgr, Exclusion::EOT_BILLBOARD);
    }

    if (s_DrawNearFieldAsteroids && GetGameOption(GAME_OPT_ASTEROIDS) != 0 &&
        GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0 && m_CmnField != nullptr &&
        m_CmnField->NearField(camPos))
    {
        if (!ambientDone)
        {
            LightAround(cam, ASTEROID_LIGHT_BEHIND);
            ambientDone = true;
        }
        DrawNearField(cam);
        if (m_MaxAlpha < 1.0f)
            ambientDone = false;
    }

    for (std::unique_ptr<CliDynamicAsteroid> const& manager : m_DynamicAsteroids)
        manager->Draw(cam, &ambientDone, this);
}

// Retail: 0x00520170
void CliAsteroidTickFields(CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_ASTEROIDS) == 0)
        return;

    for (CliAsteroid* const field : Registry())
        field->Tick(cam);
}
