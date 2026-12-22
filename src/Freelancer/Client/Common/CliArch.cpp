// The client's part of the archetypes. The material cache is in Graphics/MaterialLib.cpp, the
// choice of the detail level in Graphics/ArchLod.cpp.
//
// Retail: freelancer.exe, Client\cmn\CliArch.cpp.

#include "CliArch.h"

#include "Common/EquipDesc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/FLIDMaker.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Common/Graphics/VisEffectArch.h"

#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include <windows.h>

// The range of the camera's turn angles.
namespace
{
    const float MIN_TURN_ANGLE_DEGREES = 0.0f;
    const float MAX_TURN_ANGLE_DEGREES = 90.0f;

    // Stands for no detail levels.
    const float NO_LOD_DISTANCE = -1.0f;

    float ShipCameraClampTurnAngle(float degrees)
    {
        if (degrees < MIN_TURN_ANGLE_DEGREES)
            return MIN_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS_FLOAT;
        if (degrees > MAX_TURN_ANGLE_DEGREES)
            return MAX_TURN_ANGLE_DEGREES * DEGREES_TO_RADIANS_FLOAT;
        return degrees * DEGREES_TO_RADIANS_FLOAT;
    }
} // namespace

namespace Archetype
{
    // Types and helpers local to this file.
    namespace
    {
        // The bits of m_StateFlags.
        enum CliObjStateFlags : unsigned char
        {
            CLI_OBJ_FLAG_CACHE_BUILT = 0x01,
            CLI_OBJ_FLAG_MATERIALS_REALIZED = 0x02,
            CLI_OBJ_FLAG_ENGINE_SIDE = 0x04,
            CLI_OBJ_FLAG_HIT_EFFECTS_LOADED = 0x08,
            CLI_OBJ_FLAG_LOD_PICK_DONE = 0x10,
        };

        CCliShipArchetype* AsCliShip(ICliObj* companion)
        {
            return static_cast<CCliShipArchetype*>(companion);
        }

        CCliSolarArchetype* AsCliSolar(ICliObj* companion)
        {
            return static_cast<CCliSolarArchetype*>(companion);
        }

        // Selects every detail level in turn, from the last to the first, because the engine hooks
        // up the materials of the selected level only.
        void HookUpMeshMaterials(ArchetypeIndex handle)
        {
            int lodCount = 0;
            DALib::g_Renderer->GetArchetypeLODCount(handle, &lodCount);
            for (int index = 0; index < lodCount; ++index)
            {
                DALib::g_Renderer->SetArchetypeLOD(handle, lodCount - index - 1);

                void* matHook = nullptr;
                Genresult const qi = DALib::g_Engine->QueryEngineComponent(
                    (int)handle,
                    IID_IMatHookUp, &matHook);
                if (qi >= 0)
                {
                    IMatHookUp* const hook = static_cast<IMatHookUp*>(matHook);
                    hook->HookUpMaterials();
                    hook->Release();
                }
            }
        }

        // A compound archetype has its meshes in its children.
        // Retail: 0x00425330
        void HookUpEngineMaterials(long engineIndex)
        {
            const ArchetypeIndex handle = engineIndex;
            if (DALib::g_Engine->IsCompoundArchetype(handle))
            {
                DALib::g_Engine->EnumerateArchetypeChildren(
                    handle,
                    [](ArchetypeIndex, ArchetypeIndex childHandle, int, void*) -> int {
                        HookUpMeshMaterials(childHandle);
                        return 1;
                    },
                    nullptr);
                return;
            }
            HookUpMeshMaterials(handle);
        }

        // Null when there is none.
        EffectArch* PickRandomEffect(std::vector<EffectArch*> const& effects)
        {
            int const count = (int)effects.size();
            if (count == 0)
                return nullptr;
            return effects[rand() * count / (RAND_MAX + 1)];
        }

        void ReleaseEffects(std::vector<EffectArch*>& effects)
        {
            for (EffectArch* const effect : effects)
                effect->Release();
            effects.clear();
        }

        // An id without an effect is skipped.
        void ResolveEffects(std::vector<unsigned> const& effectIDs, unsigned param1,
                            std::vector<EffectArch*>& effects)
        {
            ReleaseEffects(effects);
            effects.reserve(effectIDs.size());
            for (unsigned const effectID : effectIDs)
            {
                EffectArch* const effect = FindEffectArch(&effectID);
                if (effect == nullptr)
                    continue;
                effect->AddRef(param1);
                effects.push_back(effect);
            }
        }

        // A distance, then the names of the effects.
        void ReadHitEffects(INIReader* reader, std::vector<CliDistanceRecord>& records)
        {
            CliDistanceRecord record;
            record.DistanceThreshold = reader->GetValueFloat(0);
            for (unsigned valueIndex = 1; !reader->IsValueEmpty(valueIndex); ++valueIndex)
                record.EffectIDs.push_back(CreateID(reader->GetValueString(valueIndex)));
            records.push_back(record);
        }
    } // namespace

    // Retail: 0x00555810
    EffectArch* CliDistanceRecord::Activate()
    {
        return PickRandomEffect(LiveEffects);
    }

    // Retail: 0x005559c0
    void CliDistanceRecord::ClearLiveEffects()
    {
        ReleaseEffects(LiveEffects);
    }

    // Retail: 0x00555860
    void CliDistanceRecord::Apply(unsigned param1)
    {
        ResolveEffects(EffectIDs, param1, LiveEffects);
    }

    // Retail: 0x004068d0
    CCliObjArchetype::CCliObjArchetype()
        : m_LODHead(nullptr)
        , m_DistanceRender(NO_LOD_DISTANCE)
        , m_LODPick(NO_LOD_DISTANCE)
        , m_BoundRoot(nullptr)
        , m_RefCount(0)
        , m_PendingLoad(nullptr)
        , m_StateFlags(0)
    {
        m_EnvmapMaterial.Clear();
    }

    // Helpers local to this file.
    namespace
    {
        LODNode* CloneLODList(LODNode const* head)
        {
            LODNode* first = nullptr;
            LODNode** tail = &first;
            for (LODNode const* node = head; node != nullptr; node = node->Next)
            {
                LODNode* copy = new LODNode(*node);
                copy->Next = nullptr;
                *tail = copy;
                tail = &copy->Next;
            }
            return first;
        }
    } // namespace

    // Retail: 0x00406b80
    CCliObjArchetype::~CCliObjArchetype()
    {
        FreeLODList(m_LODHead);
    }

    void CCliObjArchetype::AddRef()
    {
        m_RefCount += 1;
    }

    // Retail: 0x00406b60
    void CCliObjArchetype::Release()
    {
        m_RefCount -= 1;
        if (m_RefCount == 0)
        {
            ReleaseResources();
            delete this;
        }
    }

    // False for a key that the base class does not know.
    // Retail: 0x00406dc0
    bool CCliObjArchetype::Read(INIReader* reader)
    {
        if (reader->IsValue("material_library"))
        {
            unsigned sizeLimit = DEFAULT_TEXTURE_SIZE_LIMIT;
            if (!reader->IsValueEmpty(2))
                sizeLimit = (unsigned)reader->GetValueInt(2);
            char const* path = StringAlloc(reader->GetValueString(), true);
            m_MaterialPaths.push_back({path, sizeLimit});
            return true;
        }

        if (ReadLODValue(reader, &m_LODHead))
            return true;

        if (reader->IsValue("distance_render"))
        {
            m_DistanceRender = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("envmap_material"))
        {
            m_EnvmapMaterial.Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (!reader->IsValue("surface_hit_effects"))
            return false;

        ReadHitEffects(reader, m_DistanceRecords);
        return true;
    }

    // Retail: 0x00407030
    void CCliObjArchetype::ReadLODSection(INIReader* reader)
    {
        ApplyLODSection(&m_LODHead, reader);
    }

    // Retail: 0x00407050
    void CCliObjArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        m_DistanceRender = src->m_DistanceRender;

        if (m_LODHead == nullptr)
        {
            m_LODPick = NO_LOD_DISTANCE;
            return;
        }

        // Keeps the old m_LODPick while the archetype is not loaded.
        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);
        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, nullptr, solarOrShip);
    }

    void CCliObjArchetype::Bind(CRootArchetype* record)
    {
        m_BoundRoot = record;
    }

    // Retail: 0x00406d10
    void CCliObjArchetype::FreeResources()
    {
        ReleaseResources();
    }

    // Retail: 0x004086c0
    void CCliObjArchetype::AssignRootMembers(CCliObjArchetype const* src)
    {
        // Each companion frees its own LOD list.
        if (m_LODHead != src->m_LODHead)
        {
            FreeLODList(m_LODHead);
            m_LODHead = CloneLODList(src->m_LODHead);
        }
        m_DistanceRender = src->m_DistanceRender;
        m_LODPick = src->m_LODPick;
        m_EnvmapMaterial.Value = src->m_EnvmapMaterial.Value;
        m_BoundRoot = src->m_BoundRoot;
        m_RefCount = src->m_RefCount;
        m_PendingLoad = src->m_PendingLoad;

        m_MaterialPaths = src->m_MaterialPaths;
        m_ResolvedEntries = src->m_ResolvedEntries;
        m_DistanceRecords = src->m_DistanceRecords;

        m_StateFlags = src->m_StateFlags;
    }

    // Retail: 0x00406970
    void CCliObjArchetype::Inherit(ICliObj* donor)
    {
        CCliObjArchetype* src = static_cast<CCliObjArchetype*>(donor);
        int savedRef = m_RefCount;

        // CopyLODChain leaves the list empty.
        AssignRootMembers(src);

        m_RefCount = savedRef;

        CopyLODChain(&m_LODHead, src->m_LODHead);
    }

    // Retail: 0x00406c50
    void CCliObjArchetype::RecomputeLODPick(float const* blendSource)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = NO_LOD_DISTANCE;
            return;
        }

        if (!m_BoundRoot->IsLoaded())
            return;

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR);
        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, blendSource, solarOrShip);
    }

    // Retail: 0x00406cd0
    void CCliObjArchetype::RecomputeLODPickExplicit(long engineIndex, float const* blendSource,
                                           bool solarOrShip)
    {
        if (m_LODHead == nullptr)
        {
            m_LODPick = NO_LOD_DISTANCE;
            return;
        }

        m_LODPick = ComputeLODPick(engineIndex, m_LODHead, blendSource, solarOrShip);
    }

    // In the order of the ini file, then the archetype's own mesh. A second call does nothing.
    // Retail: 0x00407100
    bool CCliObjArchetype::BuildMaterialCache(bool applyNow)
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
            return true;

        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_CACHE_BUILT);

        bool const forceApply = applyNow;

        for (CliMaterialPathPair const& pair : m_MaterialPaths)
        {
            CliMaterialEntry* entry =
                ResolveMaterialEntry(pair.Path, forceApply, pair.TextureSizeLimit);
            if (entry != nullptr)
                m_ResolvedEntries.push_back(entry);
        }

        char const* archPath = m_BoundRoot->DAArchetype.Value;
        CliMaterialEntry* rootEntry =
            ResolveMaterialEntry(archPath, forceApply, DEFAULT_TEXTURE_SIZE_LIMIT);
        if (rootEntry != nullptr)
            m_ResolvedEntries.push_back(rootEntry);

        if (applyNow)
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);

        return true;
    }

    // Works only once. The materials of an archetype that is not loaded are never hooked up.
    // Retail: 0x00407320
    void CCliObjArchetype::RealizeMaterials()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_MATERIALS_REALIZED) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_MATERIALS_REALIZED);
            for (CliMaterialEntry* const entry : m_ResolvedEntries)
                ForceRealizeMaterialEntry(entry);
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_ENGINE_SIDE) == 0)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_ENGINE_SIDE);
            if (m_BoundRoot->IsLoaded())
                HookUpEngineMaterials(m_BoundRoot->EngineIndex);
        }
    }

    // Keeps the paths and ids, so that Load can bring everything back.
    // Retail: 0x00406d20
    void CCliObjArchetype::ReleaseResources()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0)
        {
            for (CliMaterialEntry*& entry : m_ResolvedEntries)
                ReleaseMaterialEntrySlot(&entry);
            m_ResolvedEntries.clear();
            m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_CACHE_BUILT | CLI_OBJ_FLAG_MATERIALS_REALIZED));
        }

        ReleaseHitEffects();
        m_StateFlags = (unsigned char)(m_StateFlags & ~(CLI_OBJ_FLAG_ENGINE_SIDE | CLI_OBJ_FLAG_LOD_PICK_DONE));
    }

    // Retail: 0x004074f0
    void CCliObjArchetype::LoadHitEffects(unsigned param1)
    {
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
        for (CliDistanceRecord& record : m_DistanceRecords)
            record.Apply(param1);
    }

    // Retail: 0x00407530
    void CCliObjArchetype::ReleaseHitEffects()
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            return;

        for (CliDistanceRecord& record : m_DistanceRecords)
            record.ClearLiveEffects();
        m_StateFlags = (unsigned char)(m_StateFlags & ~CLI_OBJ_FLAG_HIT_EFFECTS_LOADED);
    }

    // Helpers local to this file.
    namespace
    {
        // Uses the last record whose threshold is not above distance. Null when there is none.
        EffectArch* PickRecordByDistance(std::vector<CliDistanceRecord>& records, float distance)
        {
            CliDistanceRecord* band = nullptr;
            for (CliDistanceRecord& record : records)
            {
                if (distance < record.DistanceThreshold)
                    break;
                band = &record;
            }
            return band != nullptr ? band->Activate() : nullptr;
        }
    } // namespace

    // Retail: 0x00407450
    EffectArch* CCliObjArchetype::PickDistanceRecord(float distance)
    {
        return PickRecordByDistance(m_DistanceRecords, distance);
    }

    // Retail: 0x00409f10
    EffectArch* CCliShieldGeneratorArchetype::PickShieldHitEffect(float distance)
    {
        return PickRecordByDistance(m_ShieldHitEffects, distance);
    }

    // Retail: 0x00407380
    unsigned long CCliObjArchetype::Load(int)
    {
        if ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) == 0)
        {
            if (BuildMaterialCache(true))
                RealizeMaterials();
        }

        if ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) == 0)
            LoadHitEffects(0);

        if ((m_StateFlags & CLI_OBJ_FLAG_LOD_PICK_DONE) != 0)
            return 1;

        if (!m_BoundRoot->IsLoaded())
        {
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        if (m_LODHead == nullptr)
        {
            m_LODPick = NO_LOD_DISTANCE;
            m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
            return 1;
        }

        AClassType classType = m_BoundRoot->GetClassType();
        bool solarOrShip = false;
        if (classType == A_CLASS_SHIP || classType == A_CLASS_SOLAR)
            solarOrShip = true;

        m_LODPick = ComputeLODPick(m_BoundRoot->EngineIndex, m_LODHead, nullptr, solarOrShip);
        m_StateFlags = (unsigned char)(m_StateFlags | CLI_OBJ_FLAG_LOD_PICK_DONE);
        return 1;
    }

    CCliShipArchetype::CCliShipArchetype()
        : CameraOffsetX(0.0f)
        , CameraOffsetY(0.0f)
    {
        BayDoorsOpenSnd.Clear();
        BayDoorsCloseSnd.Clear();
        CockpitINI.Clear();
        PilotMesh.Clear();
        CamAngularAccel = 0.07f;
        CamAngularSlerp = 0.04f;
        CamHorizontalTurnAngle = 0.2f;
        CamVerticalTurnUpAngle = 0.2f;
        CamVerticalTurnDownAngle = 0.2f;
        CamTurnLookAhead = 0.5f;
    }

    // Retail: 0x00407560
    bool CCliShipArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("bay_doors_open_snd"))
        {
            BayDoorsOpenSnd.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("bay_doors_close_snd"))
        {
            BayDoorsCloseSnd.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cockpit"))
        {
            CockpitINI.Value = StringAlloc(reader->GetValueString(), true);
            return true;
        }

        if (reader->IsValue("pilot_mesh"))
        {
            PilotMesh.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("camera_offset"))
        {
            CameraOffsetX = reader->GetValueFloat(0);
            CameraOffsetY = reader->GetValueFloat(1);
            return true;
        }

        if (reader->IsValue("camera_angular_slerp_multiplier"))
        {
            CamAngularSlerp = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_angular_acceleration"))
        {
            CamAngularAccel = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("camera_horizontal_turn_angle"))
        {
            CamHorizontalTurnAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_up_angle"))
        {
            CamVerticalTurnUpAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_vertical_turn_down_angle"))
        {
            CamVerticalTurnDownAngle = ShipCameraClampTurnAngle(reader->GetValueFloat(0));
            return true;
        }

        if (reader->IsValue("camera_turn_look_ahead_slerp_amount"))
        {
            CamTurnLookAhead = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Keeps the cockpit and the pilot.
    // Retail: 0x00407830
    void CCliShipArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliShipArchetype* src = AsCliShip(donor);
        BayDoorsOpenSnd.ID = src->BayDoorsOpenSnd.ID;
        BayDoorsCloseSnd.ID = src->BayDoorsCloseSnd.ID;
        CamAngularSlerp = src->CamAngularSlerp;
        CamAngularAccel = src->CamAngularAccel;
        CamHorizontalTurnAngle = src->CamHorizontalTurnAngle;
        CamVerticalTurnUpAngle = src->CamVerticalTurnUpAngle;
        CamVerticalTurnDownAngle = src->CamVerticalTurnDownAngle;
        CamTurnLookAhead = src->CamTurnLookAhead;
        if (src->CameraOffsetX != CameraOffsetX || src->CameraOffsetY != CameraOffsetY)
        {
            CameraOffsetX = src->CameraOffsetX;
            CameraOffsetY = src->CameraOffsetY;
        }
    }

    // Retail: 0x00407990
    void CCliShipArchetype::Inherit(ICliObj* donor)
    {
        CCliShipArchetype* donorShip = AsCliShip(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorShip);

        BayDoorsOpenSnd.ID = donorShip->BayDoorsOpenSnd.ID;
        BayDoorsCloseSnd.ID = donorShip->BayDoorsCloseSnd.ID;
        CockpitINI.Value = donorShip->CockpitINI.Value;
        PilotMesh.ID = donorShip->PilotMesh.ID;
        CameraOffsetX = donorShip->CameraOffsetX;
        CameraOffsetY = donorShip->CameraOffsetY;
        CamAngularAccel = donorShip->CamAngularAccel;
        CamAngularSlerp = donorShip->CamAngularSlerp;
        CamHorizontalTurnAngle = donorShip->CamHorizontalTurnAngle;
        CamVerticalTurnUpAngle = donorShip->CamVerticalTurnUpAngle;
        CamVerticalTurnDownAngle = donorShip->CamVerticalTurnDownAngle;
        CamTurnLookAhead = donorShip->CamTurnLookAhead;

        m_RefCount = savedRef;
    }

    CCliSolarArchetype::CCliSolarArchetype()
        : m_IDsInfo(0)
        , m_AnimatedTextures(false)
    {
        m_OpenSound.Clear();
        m_CloseSound.Clear();
        memset(m_ShapeNameText, 0, sizeof(m_ShapeNameText));

        char const* src = "DEFAULT_TEXTURE";
        unsigned len = 0;
        while (src[len] != '\0')
            len += 1;
        if (len > sizeof(m_ShapeNameText) - 1)
            len = sizeof(m_ShapeNameText) - 1;
        memcpy(m_ShapeNameText, src, len);
        m_ShapeNameText[len] = '\0';
    }

    // An empty shape_name replaces the default.
    // Retail: 0x00407bd0
    bool CCliSolarArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("shape_name"))
        {
            char const* text = reader->GetValueString();
            if (text == nullptr)
            {
                m_ShapeNameText[0] = '\0';
                return true;
            }

            unsigned len = 0;
            while (text[len] != '\0' && len < sizeof(m_ShapeNameText) - 1)
                len += 1;
            memcpy(m_ShapeNameText, text, len);
            m_ShapeNameText[len] = '\0';
            return true;
        }

        if (reader->IsValue("infocard_ids") || reader->IsValue("ids_info"))
        {
            m_IDsInfo = (unsigned)reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("open_sound"))
        {
            m_OpenSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("close_sound"))
        {
            m_CloseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("animated_textures"))
        {
            m_AnimatedTextures = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // Retail: 0x00407d20
    void CCliSolarArchetype::Inherit(ICliObj* donor)
    {
        CCliSolarArchetype* donorSolar = AsCliSolar(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(donorSolar);

        m_OpenSound = donorSolar->m_OpenSound;
        m_CloseSound = donorSolar->m_CloseSound;

        unsigned len = 0;
        while (len < sizeof(m_ShapeNameText) - 1 && donorSolar->m_ShapeNameText[len] != '\0')
            len += 1;
        memcpy(m_ShapeNameText, donorSolar->m_ShapeNameText, len);
        m_ShapeNameText[len] = '\0';

        m_IDsInfo = donorSolar->m_IDsInfo;
        m_AnimatedTextures = donorSolar->m_AnimatedTextures;

        m_RefCount = savedRef;
    }

    // Helpers local to this file.
    namespace
    {
        void AdoptCompanion(ICliObj** out, CCliObjArchetype* obj)
        {
            *out = obj;
            obj->AddRef();
        }

        template <typename T>
        T* NewCompanion(ICliObj** out)
        {
            T* obj = new T();
            AdoptCompanion(out, obj);
            return obj;
        }
    } // namespace

    CCliProjArchetype::CCliProjArchetype()
    {
        m_ConstEffectDelay = 0.0f;
        m_ConstEffect.Clear();
        m_OneShotSound.Clear();
    }

    // Retail: 0x00407e60
    bool CCliProjArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("const_effect_delay"))
        {
            m_ConstEffectDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("const_effect"))
        {
            m_ConstEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("one_shot_sound"))
        {
            m_OneShotSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Keeps the one-shot sound.
    // Retail: 0x00407f00
    void CCliProjArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(donor);
        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
    }

    // Retail: 0x00407fc0
    void CCliProjArchetype::Inherit(ICliObj* donor)
    {
        CCliProjArchetype* src = static_cast<CCliProjArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
        m_OneShotSound.ID = src->m_OneShotSound.ID;

        m_RefCount = savedRef;
    }

    CCliEQAttachedFXArchetype::CCliEQAttachedFXArchetype()
    {
        m_Particles.Clear();
        m_UseThrottle = false;
    }

    // Retail: 0x0040b6d0
    bool CCliEQAttachedFXArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("use_throttle"))
        {
            m_UseThrottle = reader->GetValueBool(0);
            return true;
        }

        return false;
    }

    // Retail: 0x0040b740
    void CCliEQAttachedFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        m_Particles.ID = src->m_Particles.ID;
        m_UseThrottle = src->m_UseThrottle;
    }

    // Retail: 0x0040b7f0
    void CCliEQAttachedFXArchetype::Inherit(ICliObj* donor)
    {
        CCliEQAttachedFXArchetype* src = static_cast<CCliEQAttachedFXArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);
        m_Particles.ID = src->m_Particles.ID;
        m_UseThrottle = src->m_UseThrottle;

        m_RefCount = savedRef;
    }

    // Retail: 0x00408ae0
    void CCliAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliAsteroidArchetype* src = static_cast<CCliAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_RefCount = savedRef;
    }

    CCliDynamicAsteroidArchetype::CCliDynamicAsteroidArchetype()
    {
        m_ParticleEffect.ID = CreateID(nullptr);
        m_HasParticleEffect = false;
    }

    // Retail: 0x00408cd0
    bool CCliDynamicAsteroidArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particle_effect"))
        {
            m_ParticleEffect.ID = CreateID(reader->GetValueString());
            m_HasParticleEffect = true;
            return true;
        }

        return false;
    }

    // Retail: 0x00408d20
    void CCliDynamicAsteroidArchetype::Inherit(ICliObj* donor)
    {
        CCliDynamicAsteroidArchetype* src = static_cast<CCliDynamicAsteroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ParticleEffect.ID = src->m_ParticleEffect.ID;
        m_HasParticleEffect = src->m_HasParticleEffect;
        m_RefCount = savedRef;
    }

    CCliTractorArchetype::CCliTractorArchetype()
    {
        m_OperatingEffect.Clear();
        m_CompleteSound.Clear();
        m_Color[2] = 0xff;
        m_Color[1] = 0xff;
        m_Color[0] = 0xff;
    }

    // Retail: 0x0040b320
    bool CCliTractorArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("color"))
        {
            m_Color[0] = (unsigned char)(int)reader->GetValueFloat(0);
            m_Color[1] = (unsigned char)(int)reader->GetValueFloat(1);
            m_Color[2] = (unsigned char)(int)reader->GetValueFloat(2);
            return true;
        }

        if (reader->IsValue("operating_effect"))
        {
            m_OperatingEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("tractor_complete_snd"))
        {
            m_CompleteSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Keeps the effect and the sound.
    // Retail: 0x0040b3f0
    void CCliTractorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        if (src->m_Color[0] != m_Color[0] || src->m_Color[1] != m_Color[1] || src->m_Color[2] != m_Color[2])
        {
            m_Color[0] = src->m_Color[0];
            m_Color[1] = src->m_Color[1];
            m_Color[2] = src->m_Color[2];
        }
    }

    // Retail: 0x0040b4c0
    void CCliTractorArchetype::Inherit(ICliObj* donor)
    {
        CCliTractorArchetype* src = static_cast<CCliTractorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Color[0] = src->m_Color[0];
        m_Color[1] = src->m_Color[1];
        m_Color[2] = src->m_Color[2];
        m_OperatingEffect.ID = src->m_OperatingEffect.ID;
        m_CompleteSound.ID = src->m_CompleteSound.ID;
        m_RefCount = savedRef;
    }

    CCliEQThrusterArchetype::CCliEQThrusterArchetype()
    {
        m_Particles.Clear();
        m_HPParticles.Clear();
    }

    // Retail: 0x0040a060
    bool CCliEQThrusterArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("particles"))
        {
            m_Particles.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("hp_particles"))
        {
            m_HPParticles.Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    // Retail: 0x0040a0e0
    void CCliEQThrusterArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        m_Particles.ID = src->m_Particles.ID;
        m_HPParticles.Value = src->m_HPParticles.Value;
    }

    // Keeps the shape name and the infocard.
    // Retail: 0x0040a0e0
    void CCliSolarArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliSolarArchetype* src = static_cast<CCliSolarArchetype*>(donor);
        m_OpenSound.ID = src->m_OpenSound.ID;
        m_CloseSound.ID = src->m_CloseSound.ID;
    }

    // Retail: 0x0040a190
    void CCliEQThrusterArchetype::Inherit(ICliObj* donor)
    {
        CCliEQThrusterArchetype* src = static_cast<CCliEQThrusterArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_Particles.ID = src->m_Particles.ID;
        m_HPParticles.Value = src->m_HPParticles.Value;
        m_RefCount = savedRef;
    }

    // Retail: 0x0040a9e0
    CCliEQLightArchetype::CCliEQLightArchetype()
    {
        AvgDelay = 0.0f;
        Intensity = 0.0f;
        BulbSize = 1.0f;
        GlowSize = 1.0f;
        MinColor.r = 0.0f;
        MinColor.g = 0.0f;
        MinColor.b = 0.0f;
        GlowColor.r = 0.0f;
        GlowColor.g = 0.0f;
        GlowColor.b = 0.0f;
        Color.r = 0.0f;
        Color.g = 0.0f;
        Color.b = 0.0f;
        FlareConeCos[0] = -1.0f;
        FlareConeCos[1] = -1.0f;
        BlinkDuration = 0.3f;
        LightsourceCone = 180.0f;
    }

    // Retail: 0x0040ab30
    bool CCliEQLightArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("color"))
        {
            Color = ReadColor255(*reader);
            // glow_color takes this colour unless it was given before.
            if (GlowColor.r == 0.0f && GlowColor.g == 0.0f && GlowColor.b == 0.0f)
                GlowColor = Color;
            return true;
        }

        if (reader->IsValue("glow_color"))
        {
            GlowColor = ReadColor255(*reader);
            return true;
        }

        if (reader->IsValue("min_color"))
        {
            MinColor = ReadColor255(*reader);
            return true;
        }

        if (reader->IsValue("avg_delay"))
        {
            AvgDelay = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("intensity"))
        {
            Intensity = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("bulb_size"))
        {
            BulbSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("glow_size"))
        {
            GlowSize = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("blink_duration"))
        {
            BlinkDuration = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("flare_cone"))
        {
            // The values are stored in reverse order.
            float v0 = reader->GetValueFloat(0);
            float v1 = reader->GetValueFloat(1);
            FlareConeCos[0] = cosf(v1 * DEGREES_TO_RADIANS_FLOAT);
            FlareConeCos[1] = cosf(v0 * DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (reader->IsValue("lightsource_cone"))
        {
            LightsourceCone = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Retail: 0x0040ae70
    void CCliEQLightArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        if (!(src->Color.r == Color.r) || !(src->Color.g == Color.g) ||
            !(src->Color.b == Color.b))
        {
            Color.r = src->Color.r;
            Color.g = src->Color.g;
            Color.b = src->Color.b;
        }
        if (!(src->GlowColor.r == GlowColor.r) || !(src->GlowColor.g == GlowColor.g) ||
            !(src->GlowColor.b == GlowColor.b))
        {
            GlowColor.r = src->GlowColor.r;
            GlowColor.g = src->GlowColor.g;
            GlowColor.b = src->GlowColor.b;
        }
        if (!(src->MinColor.r == MinColor.r) || !(src->MinColor.g == MinColor.g) ||
            !(src->MinColor.b == MinColor.b))
        {
            MinColor.r = src->MinColor.r;
            MinColor.g = src->MinColor.g;
            MinColor.b = src->MinColor.b;
        }
        if (!(src->AvgDelay == AvgDelay))
            AvgDelay = src->AvgDelay;
        if (!(src->Intensity == Intensity))
            Intensity = src->Intensity;
        if (!(src->BulbSize == BulbSize))
            BulbSize = src->BulbSize;
        if (!(src->GlowSize == GlowSize))
            GlowSize = src->GlowSize;
        if (!(src->BlinkDuration == BlinkDuration))
            BlinkDuration = src->BlinkDuration;
        if (!(src->FlareConeCos[0] == FlareConeCos[0]) ||
            !(src->FlareConeCos[1] == FlareConeCos[1]))
        {
            FlareConeCos[0] = src->FlareConeCos[0];
            FlareConeCos[1] = src->FlareConeCos[1];
        }
        if (!(src->LightsourceCone == LightsourceCone))
            LightsourceCone = src->LightsourceCone;
    }

    // Retail: 0x0040b0a0
    void CCliEQLightArchetype::Inherit(ICliObj* donor)
    {
        CCliEQLightArchetype* src = static_cast<CCliEQLightArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        Color.r = src->Color.r;
        Color.g = src->Color.g;
        Color.b = src->Color.b;
        GlowColor.r = src->GlowColor.r;
        GlowColor.g = src->GlowColor.g;
        GlowColor.b = src->GlowColor.b;
        MinColor.r = src->MinColor.r;
        MinColor.g = src->MinColor.g;
        MinColor.b = src->MinColor.b;
        BulbSize = src->BulbSize;
        GlowSize = src->GlowSize;
        AvgDelay = src->AvgDelay;
        BlinkDuration = src->BlinkDuration;
        Intensity = src->Intensity;
        FlareConeCos[0] = src->FlareConeCos[0];
        FlareConeCos[1] = src->FlareConeCos[1];
        LightsourceCone = src->LightsourceCone;
        m_RefCount = savedRef;
    }

    CCliInternalFXArchetype::CCliInternalFXArchetype()
    {
        m_UseSound.Clear();
        m_InsideSoundCone = 360.0f;
        m_OutsideSoundCone = 360.0f;
        m_OutsideConeAttenuation = 0.0f;
    }

    // Retail: 0x0040b9f0
    bool CCliInternalFXArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("use_sound"))
        {
            m_UseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        return false;
    }

    // Retail: 0x0040bab0
    void CCliInternalFXArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        m_UseSound.ID = src->m_UseSound.ID;
        if (!(src->m_InsideSoundCone == m_InsideSoundCone))
            m_InsideSoundCone = src->m_InsideSoundCone;
        if (!(src->m_OutsideSoundCone == m_OutsideSoundCone))
            m_OutsideSoundCone = src->m_OutsideSoundCone;
        if (!(src->m_OutsideConeAttenuation == m_OutsideConeAttenuation))
            m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
    }

    // Retail: 0x0040bb90
    void CCliInternalFXArchetype::Inherit(ICliObj* donor)
    {
        CCliInternalFXArchetype* src = static_cast<CCliInternalFXArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_UseSound.ID = src->m_UseSound.ID;
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RefCount = savedRef;
    }

    // Retail: 0x004083a0
    bool CCliMunitionArchetype::Read(INIReader* reader)
    {
        if (CCliProjArchetype::Read(reader))
            return true;

        if (reader->IsValue("munition_hit_effect"))
        {
            m_HitEffectIDs.push_back(CreateID(reader->GetValueString()));
            return true;
        }

        if (reader->IsValue("HP_trail_parent"))
        {
            m_HPTrailParent.Value = StringAlloc(reader->GetValueString(), false);
            return true;
        }

        return false;
    }

    CCliMunitionArchetype::CCliMunitionArchetype()
    {
        m_HPTrailParent.Clear();
    }

    void CCliMunitionArchetype::ReleaseLiveEffects()
    {
        ReleaseEffects(m_LiveEffects);
    }

    void CCliMunitionArchetype::RebuildLiveEffects(unsigned param1)
    {
        ResolveEffects(m_HitEffectIDs, param1, m_LiveEffects);
    }

    // Retail: 0x00408a70
    EffectArch* CCliMunitionArchetype::PickLiveEffect()
    {
        return PickRandomEffect(m_LiveEffects);
    }

    // Retail: 0x004089a0
    void CCliMunitionArchetype::ReleaseResources()
    {
        ReleaseLiveEffects();
        CCliObjArchetype::ReleaseResources();
    }

    // The hit effects are found again unless everything was loaded before.
    // Retail: 0x004081c0
    unsigned long CCliMunitionArchetype::Load(int loadMode)
    {
        bool skipEffectRebuild =
            ((m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0) &&
            ((m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0);

        unsigned long result = CCliObjArchetype::Load(loadMode);

        if (!skipEffectRebuild)
            RebuildLiveEffects((unsigned)loadMode);

        return result;
    }

    // Keeps the one-shot sound.
    // Retail: 0x004084b0
    void CCliMunitionArchetype::Redefine(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);

        CopyLODChain(&m_LODHead, src->m_LODHead);
        m_DistanceRender = src->m_DistanceRender;
        RecomputeLODPick(nullptr);

        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
        m_HPTrailParent.Value = src->m_HPTrailParent.Value;
    }

    // The live effects are copied without references of their own.
    // Retail: 0x00408520
    void CCliMunitionArchetype::Inherit(ICliObj* donor)
    {
        CCliMunitionArchetype* src = static_cast<CCliMunitionArchetype*>(donor);
        int savedRef = m_RefCount;

        AssignRootMembers(src);

        m_ConstEffectDelay = src->m_ConstEffectDelay;
        m_ConstEffect.ID = src->m_ConstEffect.ID;
        m_OneShotSound.ID = src->m_OneShotSound.ID;
        m_HPTrailParent.Value = src->m_HPTrailParent.Value;

        m_HitEffectIDs = src->m_HitEffectIDs;
        m_LiveEffects = src->m_LiveEffects;

        m_RefCount = savedRef;
    }

    // The materials of a shield are never applied.
    // Retail: 0x00401e90
    void CCliEQShieldArchetype::RealizeMaterials()
    {
    }

    CCliRepairDroidArchetype::CCliRepairDroidArchetype()
    {
        m_ActiveEffect.Clear();
    }

    // Retail: 0x0040c810
    bool CCliRepairDroidArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("active_effect"))
        {
            m_ActiveEffect.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Retail: 0x00409bd0
    void CCliRepairDroidArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        m_ActiveEffect.ID = src->m_ActiveEffect.ID;
    }

    // Retail: 0x0040c860
    void CCliRepairDroidArchetype::Inherit(ICliObj* donor)
    {
        CCliRepairDroidArchetype* src = static_cast<CCliRepairDroidArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_ActiveEffect.ID = src->m_ActiveEffect.ID;
        m_RefCount = savedRef;
    }

    CCliShieldGeneratorArchetype::CCliShieldGeneratorArchetype()
    {
        m_CollapseParticle.Clear();
        m_CollapseSound.Clear();
        m_RebuiltSound.Clear();
    }

    // Retail: 0x004098b0
    bool CCliShieldGeneratorArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("shield_collapse_particle"))
        {
            m_CollapseParticle.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_collapse_sound"))
        {
            m_CollapseSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("shield_rebuilt_sound"))
        {
            m_RebuiltSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (!reader->IsValue("shield_hit_effects"))
            return false;

        ReadHitEffects(reader, m_ShieldHitEffects);
        return true;
    }

    // Keeps the sounds and the hit effects.
    // Retail: 0x00409bd0
    void CCliShieldGeneratorArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        m_CollapseParticle.ID = src->m_CollapseParticle.ID;
    }

    // Retail: 0x00409c80
    void CCliShieldGeneratorArchetype::Inherit(ICliObj* donor)
    {
        CCliShieldGeneratorArchetype* src = static_cast<CCliShieldGeneratorArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_CollapseParticle.ID = src->m_CollapseParticle.ID;
        m_CollapseSound.ID = src->m_CollapseSound.ID;
        m_RebuiltSound.ID = src->m_RebuiltSound.ID;
        m_ShieldHitEffects = src->m_ShieldHitEffects;
        m_RefCount = savedRef;
    }

    // Retail: 0x00409fb0
    void CCliShieldGeneratorArchetype::LoadHitEffects(unsigned param1)
    {
        CCliObjArchetype::LoadHitEffects(param1);
        for (CliDistanceRecord& record : m_ShieldHitEffects)
            record.Apply(param1);
    }

    // Retail: 0x0040a010
    void CCliShieldGeneratorArchetype::ReleaseHitEffects()
    {
        CCliObjArchetype::ReleaseHitEffects();
        for (CliDistanceRecord& record : m_ShieldHitEffects)
            record.ClearLiveEffects();
    }

    CCliLauncherArchetype::CCliLauncherArchetype()
    {
        FlashParticle.Clear();
        FlashRadius = 4.0f;
        LightAnimLength = 0;
        LightAnim[0] = 0;
        DryFireSound.Clear();
    }

    void CCliLauncherArchetype::AssignLightAnim(char const* text)
    {
        if (text == nullptr)
        {
            LightAnimLength = 0;
            LightAnim[0] = 0;
            return;
        }

        unsigned len = (unsigned)strlen(text);
        if (len >= sizeof(LightAnim))
            len = sizeof(LightAnim) - 1;
        memcpy(LightAnim, text, len);
        LightAnim[len] = 0;
        LightAnimLength = len;
    }

    // Retail: 0x0040a4d0
    bool CCliLauncherArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("flash_radius"))
        {
            FlashRadius = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("light_anim"))
        {
            AssignLightAnim(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("flash_particle_name"))
        {
            FlashParticle.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("dry_fire_sound"))
        {
            DryFireSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Keeps the sounds, also for a gun.
    // Retail: 0x0040a5e0
    void CCliLauncherArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        if (!(src->FlashRadius == FlashRadius))
            FlashRadius = src->FlashRadius;
        if (strcmp(src->LightAnim, LightAnim) != 0)
            AssignLightAnim(src->LightAnim);
        FlashParticle.ID = src->FlashParticle.ID;
    }

    // Retail: 0x0040a720
    void CCliLauncherArchetype::Inherit(ICliObj* donor)
    {
        CCliLauncherArchetype* src = static_cast<CCliLauncherArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        FlashParticle.ID = src->FlashParticle.ID;
        FlashRadius = src->FlashRadius;
        AssignLightAnim(src->LightAnim);
        DryFireSound.ID = src->DryFireSound.ID;
        m_RefCount = savedRef;
    }

    // Also loads the projectile, unless this launcher was loaded before.
    // Retail: 0x0040a3b0
    unsigned long CCliLauncherArchetype::Load(int loadMode)
    {
        bool const wasLoaded = (m_StateFlags & CLI_OBJ_FLAG_CACHE_BUILT) != 0 &&
                                (m_StateFlags & CLI_OBJ_FLAG_HIT_EFFECTS_LOADED) != 0;

        unsigned long const result = CCliObjArchetype::Load(loadMode);
        if (wasLoaded)
            return result;

        CLauncherArchetype const* launcherArch = static_cast<CLauncherArchetype const*>(m_BoundRoot);
        if (launcherArch->ProjectileArchetype.IsEmpty())
            return result;

        CEquipmentArchetype* projectile = GetEquipment(launcherArch->ProjectileArchetype.ID);
        if (projectile == nullptr)
            return result;

        return projectile->Companion->Load(loadMode);
    }

    CCliGunArchetype::CCliGunArchetype()
    {
        m_TurretSound.Clear();
    }

    // Retail: 0x0040a850
    bool CCliGunArchetype::Read(INIReader* reader)
    {
        if (CCliLauncherArchetype::Read(reader))
            return true;

        if (reader->IsValue("turret_sound"))
        {
            m_TurretSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Retail: 0x0040a8a0
    void CCliGunArchetype::Inherit(ICliObj* donor)
    {
        CCliGunArchetype* src = static_cast<CCliGunArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        FlashParticle.ID = src->FlashParticle.ID;
        FlashRadius = src->FlashRadius;
        AssignLightAnim(src->LightAnim);
        DryFireSound.ID = src->DryFireSound.ID;
        m_TurretSound.ID = src->m_TurretSound.ID;
        m_RefCount = savedRef;
    }

    IDString CCliEngineArchetype::* const CCliEngineArchetype::SOUND_CUES[] = {
        &CCliEngineArchetype::m_RumbleSound,
        &CCliEngineArchetype::m_CharacterStartSound,
        &CCliEngineArchetype::m_CharacterLoopSound,
        &CCliEngineArchetype::m_EngineKillSound,
        &CCliEngineArchetype::m_CruiseStartSound,
        &CCliEngineArchetype::m_CruiseLoopSound,
        &CCliEngineArchetype::m_CruiseStopSound,
        &CCliEngineArchetype::m_CruiseDisruptSound,
        &CCliEngineArchetype::m_CruiseBackfireSound,
    };

    // Retail: 0x00408f20
    CCliEngineArchetype::CCliEngineArchetype()
    {
        m_InsideSoundCone = 0;
        m_OutsideSoundCone = 360;
        m_OutsideConeAttenuation = 0.0f;
        m_RumbleSound.Clear();
        m_RumblePitchRange[0] = 0;
        m_RumblePitchRange[1] = 0;
        m_RumbleAttenRange[0] = 0;
        m_RumbleAttenRange[1] = 0;
        m_CharacterStartSound.Clear();
        m_CharacterLoopSound.Clear();
        m_CharacterPitchRange[0] = 0;
        m_CharacterPitchRange[1] = 0;
        m_EngineKillSound.Clear();
        m_CruiseStartSound.Clear();
        m_CruiseLoopSound.Clear();
        m_CruiseStopSound.Clear();
        m_CruiseDisruptSound.Clear();
        m_CruiseBackfireSound.Clear();
        m_FlameEffect.Clear();
        m_TrailEffect.Clear();
        m_TrailEffectPlayer.Clear();
        m_CruiseDisruptEffect.Clear();
    }

    // Helpers local to this file.
    namespace
    {
        // The second value is at least the first.
        void ReadEngineRange(INIReader* reader, int* range)
        {
            range[0] = reader->GetValueInt(0);
            range[1] = reader->GetValueInt(1);
            if (range[0] > range[1])
                range[1] = range[0];
        }
    } // namespace

    // Retail: 0x00408ff0
    bool CCliEngineArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        if (reader->IsValue("flame_effect"))
        {
            m_FlameEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect"))
        {
            m_TrailEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("trail_effect_player"))
        {
            m_TrailEffectPlayer.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("cruise_disrupt_effect"))
        {
            m_CruiseDisruptEffect.ID = CreateID(reader->GetValueString(0));
            return true;
        }

        if (reader->IsValue("inside_sound_cone"))
        {
            m_InsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_sound_cone"))
        {
            m_OutsideSoundCone = reader->GetValueInt(0);
            return true;
        }

        if (reader->IsValue("outside_cone_attenuation"))
        {
            m_OutsideConeAttenuation = reader->GetValueFloat(0);
            return true;
        }

        if (reader->IsValue("rumble_sound"))
        {
            m_RumbleSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("rumble_pitch_range"))
        {
            ReadEngineRange(reader, m_RumblePitchRange);
            return true;
        }

        if (reader->IsValue("rumble_atten_range"))
        {
            ReadEngineRange(reader, m_RumbleAttenRange);
            return true;
        }

        if (reader->IsValue("character_start_sound"))
        {
            m_CharacterStartSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_loop_sound"))
        {
            m_CharacterLoopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("character_pitch_range"))
        {
            ReadEngineRange(reader, m_CharacterPitchRange);
            return true;
        }

        if (reader->IsValue("cruise_start_sound"))
        {
            m_CruiseStartSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_loop_sound"))
        {
            m_CruiseLoopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_stop_sound"))
        {
            m_CruiseStopSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_disrupt_sound"))
        {
            m_CruiseDisruptSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("cruise_backfire_sound"))
        {
            m_CruiseBackfireSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        if (reader->IsValue("engine_kill_sound"))
        {
            m_EngineKillSound.ID = CreateID(reader->GetValueString());
            return true;
        }

        return false;
    }

    // Only the three ranges follow the donor.
    // Retail: 0x004093e0
    void CCliEngineArchetype::Redefine(ICliObj* donor)
    {
        CCliObjArchetype::Redefine(donor);

        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        if (src->m_RumblePitchRange[0] != m_RumblePitchRange[0] ||
            src->m_RumblePitchRange[1] != m_RumblePitchRange[1])
        {
            m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
            m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        }
        if (src->m_RumbleAttenRange[0] != m_RumbleAttenRange[0] ||
            src->m_RumbleAttenRange[1] != m_RumbleAttenRange[1])
        {
            m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
            m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        }
        if (src->m_CharacterPitchRange[0] != m_CharacterPitchRange[0] ||
            src->m_CharacterPitchRange[1] != m_CharacterPitchRange[1])
        {
            m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
            m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        }
    }

    // Retail: 0x004094e0
    void CCliEngineArchetype::Inherit(ICliObj* donor)
    {
        CCliEngineArchetype* src = static_cast<CCliEngineArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        m_InsideSoundCone = src->m_InsideSoundCone;
        m_OutsideSoundCone = src->m_OutsideSoundCone;
        m_OutsideConeAttenuation = src->m_OutsideConeAttenuation;
        m_RumbleSound.ID = src->m_RumbleSound.ID;
        m_RumblePitchRange[0] = src->m_RumblePitchRange[0];
        m_RumblePitchRange[1] = src->m_RumblePitchRange[1];
        m_RumbleAttenRange[0] = src->m_RumbleAttenRange[0];
        m_RumbleAttenRange[1] = src->m_RumbleAttenRange[1];
        m_CharacterStartSound.ID = src->m_CharacterStartSound.ID;
        m_CharacterLoopSound.ID = src->m_CharacterLoopSound.ID;
        m_CharacterPitchRange[0] = src->m_CharacterPitchRange[0];
        m_CharacterPitchRange[1] = src->m_CharacterPitchRange[1];
        m_EngineKillSound.ID = src->m_EngineKillSound.ID;
        m_CruiseStartSound.ID = src->m_CruiseStartSound.ID;
        m_CruiseLoopSound.ID = src->m_CruiseLoopSound.ID;
        m_CruiseStopSound.ID = src->m_CruiseStopSound.ID;
        m_CruiseDisruptSound.ID = src->m_CruiseDisruptSound.ID;
        m_CruiseBackfireSound.ID = src->m_CruiseBackfireSound.ID;
        m_FlameEffect.ID = src->m_FlameEffect.ID;
        m_TrailEffect.ID = src->m_TrailEffect.ID;
        m_TrailEffectPlayer.ID = src->m_TrailEffectPlayer.ID;
        m_CruiseDisruptEffect.ID = src->m_CruiseDisruptEffect.ID;
        m_RefCount = savedRef;
    }

    // Retail: 0x0040bd90
    CCliTradeLaneArchetype::CCliTradeLaneArchetype()
    {
        PlayerEnter.Clear();
        PlayerTravel.Clear();
        PlayerSplash.Clear();
        PlayerExit.Clear();
        PlayerDisrupt.Clear();
        ShipEnter.Clear();
        ShipTravel.Clear();
        ShipSplash.Clear();
        ShipExit.Clear();
        ShipDisrupt.Clear();
        RingActive.Clear();
        RingShield.Clear();
        RingTube.Clear();
        RingActiveStart.Clear();
        RingActiveLoop.Clear();
        RingActiveEnd.Clear();
        SecsBeforeEnter = 1.0f;
        SecsBeforeSplash = 1.0f;
        SecsBeforeExit = 1.0f;
        ActivationEnd = 300.0f;
        ActivationStart = 600.0f;
        SpinAccel = 25.0f;
        SpinMax = 50.0f;
        EffectRefCount = 0;
        unsigned index = 0;
        while (index < EFFECT_COUNT)
        {
            Effects[index] = nullptr;
            index += 1;
        }
    }

    // Retail: 0x0040be90
    bool CCliTradeLaneArchetype::Read(INIReader* reader)
    {
        if (CCliObjArchetype::Read(reader))
            return true;

        struct IDKey
        {
            char const* Key;
            IDString CCliTradeLaneArchetype::* Field;
        };
        static IDKey const ID_KEYS[] = {
            { "tl_player_enter", &CCliTradeLaneArchetype::PlayerEnter },
            { "tl_player_travel", &CCliTradeLaneArchetype::PlayerTravel },
            { "tl_player_splash", &CCliTradeLaneArchetype::PlayerSplash },
            { "tl_player_exit", &CCliTradeLaneArchetype::PlayerExit },
            { "tl_player_disrupt", &CCliTradeLaneArchetype::PlayerDisrupt },
            { "tl_ship_enter", &CCliTradeLaneArchetype::ShipEnter },
            { "tl_ship_travel", &CCliTradeLaneArchetype::ShipTravel },
            { "tl_ship_splash", &CCliTradeLaneArchetype::ShipSplash },
            { "tl_ship_exit", &CCliTradeLaneArchetype::ShipExit },
            { "tl_ship_disrupt", &CCliTradeLaneArchetype::ShipDisrupt },
            { "tl_ring_active", &CCliTradeLaneArchetype::RingActive },
            { "tl_ring_shield", &CCliTradeLaneArchetype::RingShield },
            { "tl_ring_tube", &CCliTradeLaneArchetype::RingTube },
            { "tl_ring_active_start", &CCliTradeLaneArchetype::RingActiveStart },
            { "tl_ring_active_loop", &CCliTradeLaneArchetype::RingActiveLoop },
            { "tl_ring_active_end", &CCliTradeLaneArchetype::RingActiveEnd },
        };
        unsigned index = 0;
        while (index < sizeof(ID_KEYS) / sizeof(ID_KEYS[0]))
        {
            if (reader->IsValue(ID_KEYS[index].Key))
            {
                (this->*(ID_KEYS[index].Field)).ID = CreateID(reader->GetValueString());
                return true;
            }
            index += 1;
        }

        struct FloatKey
        {
            char const* Key;
            float CCliTradeLaneArchetype::* Field;
        };
        static FloatKey const FLOAT_KEYS[] = {
            { "secs_before_enter", &CCliTradeLaneArchetype::SecsBeforeEnter },
            { "secs_before_exit", &CCliTradeLaneArchetype::SecsBeforeExit },
            { "secs_before_splash", &CCliTradeLaneArchetype::SecsBeforeSplash },
            { "activation_start", &CCliTradeLaneArchetype::ActivationStart },
            { "activation_end", &CCliTradeLaneArchetype::ActivationEnd },
            { "spin_max", &CCliTradeLaneArchetype::SpinMax },
            { "spin_accel", &CCliTradeLaneArchetype::SpinAccel },
        };
        index = 0;
        while (index < sizeof(FLOAT_KEYS) / sizeof(FLOAT_KEYS[0]))
        {
            if (reader->IsValue(FLOAT_KEYS[index].Key))
            {
                this->*(FLOAT_KEYS[index].Field) = reader->GetValueFloat(0);
                return true;
            }
            index += 1;
        }

        return false;
    }

    // Logs every value that changes.
    // Retail: 0x0040c290
    void CCliTradeLaneArchetype::Redefine(ICliObj* donor)
    {
        if (donor == nullptr)
            return;

        CCliObjArchetype::Redefine(donor);

        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        if (!(src->SpinMax == SpinMax))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_max' changed to %f.", __FILE__, __LINE__, SpinMax, src->SpinMax);
            SpinMax = src->SpinMax;
        }
        if (!(src->SpinAccel == SpinAccel))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'spin_accel' changed to %f.", __FILE__, __LINE__, SpinAccel, src->SpinAccel);
            SpinAccel = src->SpinAccel;
        }
        if (!(src->SecsBeforeEnter == SecsBeforeEnter))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_enter' changed to %f.",
                  __FILE__, __LINE__, SecsBeforeEnter, src->SecsBeforeEnter);
            SecsBeforeEnter = src->SecsBeforeEnter;
        }
        if (!(src->SecsBeforeSplash == SecsBeforeSplash))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_splash' changed to %f.",
                  __FILE__, __LINE__, SecsBeforeSplash, src->SecsBeforeSplash);
            SecsBeforeSplash = src->SecsBeforeSplash;
        }
        if (src->SecsBeforeExit == SecsBeforeExit)
            return;

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %f: 'secs_before_exit' changed to %f.",
              __FILE__, __LINE__, SecsBeforeExit, src->SecsBeforeExit);
        SecsBeforeExit = src->SecsBeforeExit;
    }

    // The effects are copied without references of their own.
    // Retail: 0x0040c4d0
    void CCliTradeLaneArchetype::Inherit(ICliObj* donor)
    {
        CCliTradeLaneArchetype* src = static_cast<CCliTradeLaneArchetype*>(donor);
        int savedRef = m_RefCount;
        AssignRootMembers(src);
        PlayerEnter = src->PlayerEnter;
        PlayerTravel = src->PlayerTravel;
        PlayerSplash = src->PlayerSplash;
        PlayerExit = src->PlayerExit;
        PlayerDisrupt = src->PlayerDisrupt;
        ShipEnter = src->ShipEnter;
        ShipTravel = src->ShipTravel;
        ShipSplash = src->ShipSplash;
        ShipExit = src->ShipExit;
        ShipDisrupt = src->ShipDisrupt;
        RingActive = src->RingActive;
        RingShield = src->RingShield;
        RingTube = src->RingTube;
        RingActiveStart = src->RingActiveStart;
        RingActiveLoop = src->RingActiveLoop;
        RingActiveEnd = src->RingActiveEnd;
        SecsBeforeEnter = src->SecsBeforeEnter;
        SecsBeforeExit = src->SecsBeforeExit;
        SecsBeforeSplash = src->SecsBeforeSplash;
        ActivationStart = src->ActivationStart;
        ActivationEnd = src->ActivationEnd;
        SpinAccel = src->SpinAccel;
        SpinMax = src->SpinMax;
        EffectRefCount = src->EffectRefCount;
        for (int i = 0; i < EFFECT_COUNT; ++i)
            Effects[i] = src->Effects[i];
        m_RefCount = savedRef;
    }

    // A lane without an effect for the player uses the one for ships.
    // Retail: 0x0040c690
    void CCliTradeLaneArchetype::AddEffectRef()
    {
        if (EffectRefCount == 0)
        {
            static IDString CCliTradeLaneArchetype::* const PLAYER_IDS[EFFECT_COUNT] = {
                &CCliTradeLaneArchetype::PlayerEnter, &CCliTradeLaneArchetype::PlayerTravel,
                &CCliTradeLaneArchetype::PlayerSplash, &CCliTradeLaneArchetype::PlayerExit,
                &CCliTradeLaneArchetype::PlayerDisrupt,
            };
            static IDString CCliTradeLaneArchetype::* const SHIP_IDS[EFFECT_COUNT] = {
                &CCliTradeLaneArchetype::ShipEnter, &CCliTradeLaneArchetype::ShipTravel,
                &CCliTradeLaneArchetype::ShipSplash, &CCliTradeLaneArchetype::ShipExit,
                &CCliTradeLaneArchetype::ShipDisrupt,
            };
            unsigned slot = 0;
            while (slot < EFFECT_COUNT)
            {
                EffectArch* fx = FindEffectArch(&(this->*(PLAYER_IDS[slot])).ID);
                Effects[slot] = fx;
                if (fx == nullptr)
                {
                    fx = FindEffectArch(&(this->*(SHIP_IDS[slot])).ID);
                    Effects[slot] = fx;
                }
                if (Effects[slot] != nullptr)
                    Effects[slot]->AddRef(0);
                slot += 1;
            }
        }
        EffectRefCount += 1;
    }

    // Retail: 0x0040c7d0
    int CCliTradeLaneArchetype::ReleaseEffectRef()
    {
        EffectRefCount -= 1;
        if (EffectRefCount != 0)
            return EffectRefCount;

        unsigned slot = 0;
        while (slot < EFFECT_COUNT)
        {
            if (Effects[slot] != nullptr)
            {
                Effects[slot]->Release();
                Effects[slot] = nullptr;
            }
            slot += 1;
        }
        return EffectRefCount;
    }

    // typeID is an AClassType. The new companion has one reference.
    // Retail: 0x0040ca50
    void CCliObjFactoryArchetype::Create(int typeID, ICliObj** out)
    {
        switch (typeID)
        {
        case A_CLASS_SOLAR:
        {
            CCliSolarArchetype* solar = new CCliSolarArchetype();
            AdoptCompanion(out, solar);
            return;
        }

        case A_CLASS_SHIP:
        {
            CCliShipArchetype* ship = new CCliShipArchetype();
            AdoptCompanion(out, ship);
            return;
        }

        case A_CLASS_ASTEROID:
        {
            NewCompanion<CCliAsteroidArchetype>(out);
            return;
        }

        case A_CLASS_DYNAMIC_ASTEROID:
        {
            NewCompanion<CCliDynamicAsteroidArchetype>(out);
            return;
        }

        case A_CLASS_ENGINE:
        {
            NewCompanion<CCliEngineArchetype>(out);
            return;
        }

        case A_CLASS_SHIELD:
        {
            NewCompanion<CCliEQShieldArchetype>(out);
            return;
        }

        case A_CLASS_SHIELD_GENERATOR:
        {
            NewCompanion<CCliShieldGeneratorArchetype>(out);
            return;
        }

        case A_CLASS_THRUSTER:
        {
            NewCompanion<CCliEQThrusterArchetype>(out);
            return;
        }

        case A_CLASS_GUN:
        {
            NewCompanion<CCliGunArchetype>(out);
            return;
        }

        case A_CLASS_MINE_DROPPER:
        case A_CLASS_COUNTER_MEASURE_DROPPER:
        {
            NewCompanion<CCliLauncherArchetype>(out);
            return;
        }

        case A_CLASS_LIGHT:
        {
            NewCompanion<CCliEQLightArchetype>(out);
            return;
        }

        case A_CLASS_TRACTOR:
        {
            NewCompanion<CCliTractorArchetype>(out);
            return;
        }

        case A_CLASS_ATTACHED_FX:
        {
            NewCompanion<CCliEQAttachedFXArchetype>(out);
            return;
        }

        case A_CLASS_INTERNAL_FX:
        {
            NewCompanion<CCliInternalFXArchetype>(out);
            return;
        }

        case A_CLASS_REPAIR_DROID:
        {
            NewCompanion<CCliRepairDroidArchetype>(out);
            return;
        }

        case A_CLASS_TRADE_LANE:
        {
            NewCompanion<CCliTradeLaneArchetype>(out);
            return;
        }

        case A_CLASS_MUNITION:
        {
            NewCompanion<CCliMunitionArchetype>(out);
            return;
        }

        case A_CLASS_MINE:
        case A_CLASS_COUNTER_MEASURE:
        {
            NewCompanion<CCliProjArchetype>(out);
            return;
        }

        default:
        {
            // The archetypes without keys of their own.
            CCliObjArchetype* simple = new CCliObjArchetype();
            AdoptCompanion(out, simple);
            return;
        }
        }
    }

    CCliObjFactoryArchetype g_CliObjFactory;

    // Retail: 0x00407310
    bool CliObjPreloadMaterials(ICliObj* companion, bool deferApply)
    {
        return static_cast<CCliObjArchetype*>(companion)->PreloadMaterials(!deferApply);
    }

    void CliTradeLaneAddEffectRef(ICliObj* companion)
    {
        static_cast<CCliTradeLaneArchetype*>(companion)->AddEffectRef();
    }

    int CliTradeLaneReleaseEffectRef(ICliObj* companion)
    {
        return static_cast<CCliTradeLaneArchetype*>(companion)->ReleaseEffectRef();
    }

    EffectArch* CliObjPickDistanceRecord(ICliObj* companion, float distance)
    {
        return static_cast<CCliObjArchetype*>(companion)->PickDistanceRecord(distance);
    }

    EffectArch* CliShieldGeneratorPickHitEffect(ICliObj* companion, float distance)
    {
        return static_cast<CCliShieldGeneratorArchetype*>(companion)
            ->PickShieldHitEffect(distance);
    }

    EffectArch* CliMunitionPickLiveEffect(ICliObj* companion)
    {
        return static_cast<CCliMunitionArchetype*>(companion)->PickLiveEffect();
    }

    IDString const* CliShipBayDoorSound(ICliObj* companion, bool open)
    {
        CCliShipArchetype* const ship = static_cast<CCliShipArchetype*>(companion);
        return open ? &ship->BayDoorsOpenSnd : &ship->BayDoorsCloseSnd;
    }

    IDString const* CliSolarDoorSound(ICliObj* companion, bool open)
    {
        return static_cast<CCliSolarArchetype*>(companion)->DoorSound(open);
    }

    IDString const* CliEngineFlameEffect(ICliObj* companion)
    {
        return &static_cast<CCliEngineArchetype*>(companion)->GetFlameEffect();
    }

    IDString const* CliEngineRumbleSound(ICliObj* companion)
    {
        return &static_cast<CCliEngineArchetype*>(companion)->GetRumbleSound();
    }

    IDString const* CliEngineCharacterLoopSound(ICliObj* companion)
    {
        return &static_cast<CCliEngineArchetype*>(companion)->GetCharacterLoopSound();
    }

    char const* CliObjEnvmapMaterial(ICliObj* companion)
    {
        return static_cast<CCliObjArchetype*>(companion)->GetEnvmapMaterial().Value;
    }

    std::vector<CliMaterialPathPair> const* CliObjMaterialPaths(ICliObj* companion)
    {
        return &static_cast<CCliObjArchetype*>(companion)->GetMaterialPaths();
    }

    char const* CliSolarShapeName(ICliObj* companion)
    {
        return static_cast<CCliSolarArchetype*>(companion)->ShapeName();
    }

    void CliObjRecomputeLODPickExplicit(ICliObj* companion, long engineIndex,
                                        float const* blendSource, bool solarOrShip)
    {
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPickExplicit(engineIndex, blendSource,
                                                                   solarOrShip);
    }

    // Retail: 0x005595a0
    void CliObjRecomputeInstanceLODPick(ICliObj* companion, long engineIndex)
    {
        if (engineIndex == INVALID_ARCHETYPE_INDEX)
            return;
        CliObjRecomputeLODPickExplicit(companion, engineIndex, nullptr, false);
    }

    void CliObjRecomputeLODPick(ICliObj* companion, float const* blendSource)
    {
        static_cast<CCliObjArchetype*>(companion)->RecomputeLODPick(blendSource);
    }

    IDString const* CliProjConstEffect(ICliObj* companion)
    {
        return &static_cast<CCliProjArchetype*>(companion)->GetConstEffect();
    }

    float CliProjConstEffectDelay(ICliObj* companion)
    {
        return static_cast<CCliProjArchetype*>(companion)->GetConstEffectDelay();
    }

    char const* CliMunitionHPTrailParent(ICliObj* companion)
    {
        return static_cast<CCliMunitionArchetype*>(companion)->GetHPTrailParent().Value;
    }

    bool CliDynamicAsteroidHasParticleEffect(ICliObj* companion)
    {
        return static_cast<CCliDynamicAsteroidArchetype*>(companion)
            ->HasParticleEffect();
    }

    IDString const* CliDynamicAsteroidParticleEffect(ICliObj* companion)
    {
        return &static_cast<CCliDynamicAsteroidArchetype*>(companion)
                    ->GetParticleEffect();
    }

    // Retail: 0x004252d0
    void LoadMountedEquipmentCompanions(EquipDescVector const* items, int loadMode)
    {
        for (EquipDesc const& item : *items)
        {
            CEquipmentArchetype* const arch = GetEquipment(item.ArchID);
            if (arch == nullptr)
                continue;
            if (item.IsInternal())
                continue;
            if (!item.Equipped)
                continue;
            arch->Companion->Load(loadMode);
        }
    }

    // Helpers local to this file.
    namespace
    {
        // Selects every detail level in turn, from the last to the first, because the engine hooks
        // up the materials of the selected level only.
        void HookUpInstanceMaterials(InstanceIndex instance)
        {
            int count = 0;
            DALib::g_Renderer->GetInstanceLODCount(instance, &count);
            for (int index = 0; index < count; ++index)
            {
                DALib::g_Renderer->SetInstanceLOD(instance, count - index - 1);
                void* hook = nullptr;
                if (DALib::g_Engine->QueryInstance(instance, IID_IMatHookUp, &hook) >= 0)
                {
                    IMatHookUp* const matHook = static_cast<IMatHookUp*>(hook);
                    matHook->HookUpMaterials();
                    matHook->Release();
                }
            }
        }
    } // namespace

    // Retail: 0x00425480
    void HookUpInstanceTreeMaterials(long engineIndex)
    {
        const InstanceIndex instance = engineIndex;
        HookUpInstanceMaterials(instance);
        InstanceIndex related = DALib::g_Engine->GetRelatedInstance(
            instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
        while (related != INVALID_INSTANCE_INDEX)
        {
            HookUpInstanceMaterials(related);
            related = DALib::g_Engine->GetRelatedInstance(instance, RELATED_CHILDREN, related);
        }
    }
}
