// Creation of a world solar from a system ini [Object] section, and the planet sphere detail
// setting.
//
// The declarations are in SolarWorld.h.

#include "SolarWorld.h"

#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Space/Objects/ClientSolarGameobj.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientObjDB.h"

#include "Common/Archetype.h"
#include "Common/Object.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"

#include <cstdarg>
#include <cstdint>

#include <cstdio>
#include <cstring>
#include <new>
#include <windows.h>

// Constants local to this file.
namespace
{
    // SolarSpheresApplyDetail: with t the detail mapped to [0, 1], the sphere tessellation is
    // int(SPHERE_TESSELLATION_SPAN * t + SPHERE_TESSELLATION_MIN), 7 to 10, and the LOD
    // distance scale int(SPHERE_LOD_SCALE_BASE - 2t), 3 to 1.
    constexpr double SPHERE_TESSELLATION_MIN = 7.0;
    constexpr double SPHERE_TESSELLATION_SPAN = 3.0;
    constexpr double SPHERE_LOD_SCALE_BASE = 3.5;
} // namespace

// The anim-name list CSolar::ReadObj fills ("anim" keys) is CSolar::CreateParms::ContinualAnims,
// a std::list member: Parms' destructor frees it on both exits.
// Retail: 0x00548a20
bool SpawnWorldSolarFromObjectSection(INIReader& reader)
{
    // Vibe::Verify in ReadObj is seeded by
    // SolarReps::LoadObjectVibesFromSystemINI during Universe::LoadSystemFile.

    // The reader's position at the section start, restored before the client half re-reads
    // the section.
    INIReader::State sectionStart;
    reader.GetState(sectionStart);

    // The CSimple head holds its defaults and the costume is reset next. Value-initialisation
    // zeroes the other fields; ReadObj fills the rest.
    CSolar::CreateParms parms{};
    parms.DockingBaseID = 0;
    parms.VibeID = 0xffffffff;
    parms.SpaceCostume.PartIDs[COSTUME_HEAD] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_BODY] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_LEFT_HAND] = 0;
    parms.SpaceCostume.PartIDs[COSTUME_RIGHT_HAND] = 0;
    parms.SpaceCostume.AccessoryCount = 0;
    parms.VoiceID = 0;
    parms.NicknameSrc.Clear();
    parms.VisitValue = 0;
    parms.ParentNicknameID = 0;                    // IDString::Clear
    parms.Destructible = 0;
    parms.Dynamic = 0;
    parms.DestSystem = 0;
    parms.DestGateID = 0;                          // IDString::Clear
    parms.PrevRing = 0;
    parms.NextRing = 0;
    parms.TradelaneSpaceNameID = 0;
    parms.AtmosphereRange = 0.0f;
    parms.DockWithBaseID = 0;

    // ReadObj's bool is not looked at -- the archetype it returned is. Parms.ObjDB is set
    // before that test.
    Archetype::CSolarArchetype* outArch = nullptr;
    CSolar::ReadObj(reader, outArch, parms);
    parms.ObjDB = GetClientObjDB();
    if (outArch == nullptr)
    {
        return false;
    }

    outArch->Load();

    // There is no failure path after the allocation.
    CClientGameobj* const go = ClientGameobjCreateSolar();

    // Create returns nothing.
    go->Create(outArch);

    // Narrowed to a CSolar, then CSolar::Init.
    CObject* const obj = go->GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    solar->Init(parms);

    outArch->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    // The client half reads ring / burn_color / dock_script / voice / the jump effect / star,
    // then the nebula.
    reader.SetState(sectionStart);
    static_cast<CClientSolarGameobj*>(go)->ReadINI(reader);

    ClientObjDB_RegisterGameobj(go);

    outArch->Release();
    return true;
}

// Apply tessellation and LOD distance settings to loaded moons, planets and suns.
// Retail: 0x005488a0
void SolarSpheresApplyDetail(float detail)
{
    // The whole computation stays on the x87 stack (extended precision), so it is done in
    // double here. An unordered t passes both clamps.
    double t = (double)detail + (double)detail - 1.0;
    if (t > 1.0)
        t = 1.0;
    else if (t < 0.0)
        t = 0.0;

    int const tessellation = (int)(SPHERE_TESSELLATION_SPAN * t + SPHERE_TESSELLATION_MIN);
    int const level = (int)(SPHERE_LOD_SCALE_BASE - (t + t));

    int const solarKind = (int)ClientGameobjKind::SOLAR;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
         go = go->GetListNext())
    {
        // Solar buckets only hold solars, so the null is never read.
        CObject* const obj = go->GetObject();
        CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
        if (((unsigned char)solar->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) == 0)
            continue;

        // The engine instance queried for its ISphereMesh.
        CObject* simple = nullptr;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            simple = obj;
        ISphereMesh* sphere = nullptr;
        Genresult const result = DALib::g_Engine->QueryInstance(
            simple->GetIndex(),
            IID_ISphereMesh, reinterpret_cast<void**>(&sphere));
        if (result < 0)
        {
            // A failed query still releases whatever came back.
            if (sphere != nullptr)
                sphere->Release();
            continue;
        }

        sphere->SetMaxTessellationLevel(tessellation);
        sphere->SetLODDistanceScale((float)level);
        if (sphere != nullptr)
            sphere->Release();
    }
}
