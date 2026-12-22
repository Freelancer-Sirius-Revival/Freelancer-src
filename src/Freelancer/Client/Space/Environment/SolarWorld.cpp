// Creates the solars of a system, and the detail of the planets.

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

#include <algorithm>
#include <cstdarg>
#include <cstdint>

#include <cstdio>
#include <windows.h>

namespace
{
    // 7 to 10 steps of the sphere mesh and a distance scale of 3 to 1.
    constexpr double SPHERE_TESSELLATION_MIN = 7.0;
    constexpr double SPHERE_TESSELLATION_SPAN = 3.0;
    constexpr double SPHERE_LOD_SCALE_BASE = 3.5;
} // namespace

// Retail: 0x00548a20
bool SpawnWorldSolarFromObjectSection(INIReader& reader)
{
    // SolarReps::LoadObjectVibesFromSystemINI must have run, because ReadObj checks the reputation.

    // The client object reads the section a second time.
    INIReader::State sectionStart;
    reader.GetState(sectionStart);

    CSolar::CreateParms parms{};
    parms.VibeID = 0xffffffff;

    // The archetype decides about success, not the result of ReadObj.
    Archetype::CSolarArchetype* outArch = nullptr;
    CSolar::ReadObj(reader, outArch, parms);
    parms.ObjDB = GetClientObjDB();
    if (outArch == nullptr)
    {
        return false;
    }

    outArch->Load();

    CClientGameobj* const go = ClientGameobjCreateSolar();

    go->Create(outArch);

    CObject* const obj = go->GetObject();
    CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
    solar->Init(parms);

    outArch->Companion->Load(1);

    Archetype::LoadMountedEquipmentCompanions(&parms.Equipment, 1);
    Archetype::HookUpInstanceTreeMaterials(go->GetIndex());

    // The keys for the client: ring, burn_color, dock_script, voice, jump effect, star and nebula.
    reader.SetState(sectionStart);
    static_cast<CClientSolarGameobj*>(go)->ReadINI(reader);

    ClientObjDB_RegisterGameobj(go);

    outArch->Release();
    return true;
}

// 0 to 1. For the moons, planets and suns of the system.
// Retail: 0x005488a0
void SolarSpheresApplyDetail(float detail)
{
    // In double, because the results are truncated.
    double const t = std::clamp(detail * 2.0 - 1.0, 0.0, 1.0);

    int const tessellation = (int)(SPHERE_TESSELLATION_SPAN * t + SPHERE_TESSELLATION_MIN);
    int const level = (int)(SPHERE_LOD_SCALE_BASE - (t + t));

    ClientGameobjKind const solarKind = ClientGameobjKind::SOLAR;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&solarKind); go != nullptr;
         go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CSolar* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
        if (((unsigned char)solar->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) == 0)
            continue;

        ISphereMesh* sphere = nullptr;
        Genresult const result = DALib::g_Engine->QueryInstance(
            obj->GetIndex(),
            IID_ISphereMesh, reinterpret_cast<void**>(&sphere));
        if (result < 0)
        {
            if (sphere != nullptr)
                sphere->Release();
            continue;
        }

        sphere->SetMaxTessellationLevel(tessellation);
        sphere->SetLODDistanceScale((float)level);
        sphere->Release();
    }
}
