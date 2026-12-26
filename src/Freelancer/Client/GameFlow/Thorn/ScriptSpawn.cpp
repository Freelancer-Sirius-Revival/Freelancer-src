// Creates the Thorn objects for the entities of a script.
//
// Retail: freelancer.exe, Client\Gf\Script.cpp.

#include "Script.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "DACOM/DACOM.h"
#include "GameFlow/CharacterObject.h"
#include "GameFlow/ObjectShip.h"
#include "ThornCamera.h"
#include "ThornComponent.h"
#include "ThornCompound.h"
#include "ThornDeformable.h"
#include "ScriptLight.h"
#include "ThornMarker.h"
#include "ScriptPsys.h"
#include "ThornScene.h"
#include "ScriptSound.h"
#include "NeuroNet/NNArrivalText.h"
#include "GameFlow/ObjectProp.h"
#include "GameFlow/RoomControl.h"
#include "Thorn/Thorn.h"
#include "Decomp/TextOrEmpty.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>

namespace
{
    constexpr int ALL_AUDIO_PROPS = -1;
} // namespace

namespace
{
    const ThornEntitySnap* EntitySnap(IScriptEngine* engine, int index)
    {
        return engine->GetEntityDesc(index);
    }

    void SetGeoPose(CThornComponent* object, const Vector* pos, const Matrix* orient)
    {
        object->SetPosition(pos);
        object->SetOrientation(orient);
    }

} // namespace

// An entity whose "priority" is disabled in the graphics options gets no object. References and
// background sounds do not get the values of the entity.
// Retail: 0x0044ed90
void GFScript::Spawn()
{
    const int count = (int)m_Engine->GetEntityCount();
    m_Spawned.assign((size_t)count, nullptr);

    CThornScene* lastScene = nullptr;
    for (int index = 0; index < count; ++index)
    {
        const ThornEntitySnap* const snap = EntitySnap(m_Engine, index);
        const bool reference = (snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0;
        const bool litAmbient = (snap->Flags & THORN_ENTITY_FLAG_LIT_AMBIENT) != 0;
        const bool litDynamic = (snap->Flags & THORN_ENTITY_FLAG_LIT_DYNAMIC) != 0;
        bool fog = true;
        if (ThornGetUserString(m_Engine, index, "nofog") != nullptr)
            fog = false;
        bool runningLights = false;
        if (ThornGetUserString(m_Engine, index, "running_lights") != nullptr)
            runningLights = true;
        const char* const priorityName = ThornGetUserString(m_Engine, index, "priority");
        if (priorityName != nullptr && !RtcSlider::IsEnabled(priorityName))
            continue;

        CThornComponent* object = nullptr;
        switch (snap->Type)
        {
        case THORN_ENTITY_SCENE:
        {
            ApplySceneUserStrings(index);
            lastScene = SpawnScene(snap); // can be null
            object = lastScene;
            break;
        }
        case THORN_ENTITY_MARKER:
            object = SpawnMarker(snap);
            break;
        case THORN_ENTITY_SOUND:
            if (reference)
                object = SpawnSoundReference(snap);
            else if (_stricmp(snap->TemplateName, "PlayerShipSound") != 0)
                object = SpawnSound(index, snap);
            else
                object = SpawnPlayerEngineSound(snap);
            break;
        case THORN_ENTITY_DEFORMABLE:
            object = SpawnDeformable(index, snap);
            break;
        case THORN_ENTITY_COMPOUND:
            object = SpawnCompound(index, snap);
            break;
        case THORN_ENTITY_MONITOR:
            object = SpawnMonitor(snap);
            break;
        case THORN_ENTITY_CAMERA:
            object = reference ? SpawnCameraReference(snap) : SpawnCamera(snap);
            break;
        case THORN_ENTITY_LIGHT:
            object = reference ? SpawnLightReference(snap) : SpawnLight(snap);
            break;
        case THORN_ENTITY_PSYS:
        {
            // Without a "priority" the option "script_particles" decides.
            if (priorityName == nullptr && !RtcSlider::IsEnabled("script_particles"))
                break;
            const char* const templateObject = snap->TemplateName;
            if (_stricmp(templateObject, "PlayerShipEngines") == 0)
            {
                object = SpawnPlayerEnginePsys(snap);
                break;
            }
            // The hover effect needs the ship.
            if (_stricmp(templateObject, "PlayerShipHover") == 0 && GFObjectShip() == nullptr)
                break;
            object = SpawnPsys(snap);
            break;
        }
        default:
            // No object for the other types.
            break;
        }

        if (object != nullptr)
            object->SetFlags(litAmbient, litDynamic, fog, runningLights);
        m_Spawned[index] = object;
    }

    for (CThornComponent* const object : m_Spawned)
    {
        if (object == nullptr)
            continue;
        object->SetScene(lastScene);
        object->SetSpawnTable(m_Spawned.data(), count);
    }

    for (int index = 0; index < count; ++index)
    {
        if (m_Spawned[index] == nullptr)
            continue;
        // CThornComponent has several IDAComponent bases.
        m_Engine->AttachEntity(index, static_cast<ICompoundControl*>(m_Spawned[index]));
    }

    for (int index = 0; index < count; ++index)
    {
        CThornComponent* const object = m_Spawned[index];
        if (object == nullptr)
            continue;
        const ThornEntitySnap* const snap = EntitySnap(m_Engine, index);
        const bool reference = (snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0;
        if (object->IsBackgroundSound() || reference)
            continue;

        ApplySnapshot(snap, object);
    }
}

// Shows the arrival text of a SCENE entity and takes its "priority" for the cameras.
void GFScript::ApplySceneUserStrings(int index)
{
    float textStart = 0.0f;
    int textString = 0;
    const bool hasStart = ThornGetUserFloat(m_Engine, index, "TextStart", &textStart);
    const bool hasString = ThornGetUserInt(m_Engine, index, "TextString", &textString);
    if (hasStart && hasString)
        NNArrivalTextShowRaw(textStart, (uintptr_t)textString);
    const char* const scenePriority = ThornGetUserString(m_Engine, index, "priority");
    if (scenePriority != nullptr)
        m_Settings.Priority = MsvcrtAtoi(scenePriority);
}

void GFScript::ApplySnapshot(const ThornEntitySnap* snap, CThornComponent* object)
{
    const int type = snap->Type;
    if (type == THORN_ENTITY_CAMERA)
    {
        object->SetFov(&snap->Camera.Fovh);
        object->SetNear(&snap->Camera.NearPlane);
        object->SetFar(&snap->Camera.FarPlane);
    }
    else if (type == THORN_ENTITY_SOUND)
    {
        object->SetAudioProps(&snap->Audio, ALL_AUDIO_PROPS);
    }

    if (m_Settings.ApplySpatial)
    {
        if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE ||
            type == THORN_ENTITY_CAMERA || type == THORN_ENTITY_SOUND || type == THORN_ENTITY_PSYS)
        {
            SetGeoPose(object, &snap->Pos, &snap->Orient);
        }
        if (type == THORN_ENTITY_DEFORMABLE)
            object->SetFloorHeight(snap->FloorHeight);
    }

    if (type == THORN_ENTITY_MARKER)
    {
        ApplySpecialMarker(snap, object);
    }
    else if (type == THORN_ENTITY_CAMERA)
    {
        float cameraProps[3];
        cameraProps[0] = snap->Camera.Fovh;
        cameraProps[1] = snap->Camera.NearPlane;
        cameraProps[2] = snap->Camera.FarPlane;
        ApplySpecialCamera(snap, object, cameraProps);
    }
}

// Retail: 0x0044d630
CThornScene* GFScript::SpawnScene(const ThornEntitySnap* snap)
{
    return new CThornScene(m_Frame, this, snap);
}

// A marker "special/<segment>" goes to a setpoint of the room: the one whose name has the
// properties of the script's name, with this segment. "special/p" also sets the floor height of the
// player's character.
// Retail: 0x0044d6a0
void GFScript::ApplySpecialMarker(const ThornEntitySnap* snap, CThornComponent* obj)
{
    const char* const entityName = snap->Name;
    const size_t prefixLength = strlen("special/");
    if (_strnicmp(entityName, "special/", prefixLength) != 0)
        return;
    const char* const segment = entityName + prefixLength;

    SetpointProperties props;
    props.ExtractFromName(m_Name);
    props.SetSegment(segment);
    const char* const mapped = props.CombineToName();
    // Null if the name of the script is no setpoint name.
    const SetpointInfo* const info =
        mapped != nullptr ? m_Room->GetRoom()->FindSetpointGeneric(mapped, m_ScriptFile) : nullptr;
    if (info == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Generic script %s applied on trigger %s uses special marker %s "
              "mapping to %s which not exist in setpoint layer\n",
              __FILE__, __LINE__, m_ScriptFile, m_Name, entityName, TextOrEmpty(mapped));
        return;
    }

    const Csys local = m_Frame.TransToFrame(info->Frame);
    SetGeoPose(obj, &local.Pos, &local.Orient);
    if (_stricmp(entityName, "special/p") != 0)
        return;
    CCharacterObject* const player = m_Room->PlayerCharacter();
    if (player != nullptr)
        player->SetFloorHeight(local.Pos.y);
}

// A reference to a marker that no script created gets the setpoint of this name, or the pose of the
// entity when the room has none.
// Retail: 0x0044d810
CThornComponent* GFScript::SpawnMarker(const ThornEntitySnap* snap)
{
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) == 0)
    {
        CThornMarker* const marker = new CThornMarker(m_Frame, this, snap);
        SetGeoPose(marker, &snap->Pos, &snap->Orient);
        return marker;
    }

    CThornComponent* const found = g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_MARKER, snap->Name);
    if (found != nullptr)
    {
        CThornMarkerReference* const reference = new CThornMarkerReference(m_Frame, this, snap);
        reference->SetTarget(found);
        return reference;
    }

    CThornMarker* const marker = new CThornMarker(m_Frame, this, snap);
    const SetpointInfo* const info =
        m_Room->GetRoom()->FindSetpoint(snap->Name, m_ScriptFile);
    if (info != nullptr)
    {
        const Csys local = m_Frame.TransToFrame(info->Frame);
        SetGeoPose(marker, &local.Pos, &local.Orient);
    }
    else
    {
        SetGeoPose(marker, &snap->Pos, &snap->Orient);
    }
    return marker;
}

// A MONITOR entity can become the active camera.
// Retail: 0x0044d9b0
CThornComponent* GFScript::SpawnMonitor(const ThornEntitySnap* snap)
{
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
        return nullptr;
    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Settings.Priority, true);
    return camera;
}

// A camera "camera/<segment>" goes to a camera of the room: the one whose name has the properties
// of the script's name, with this segment. cameraProps3 is the field of view, near and far plane.
// Retail: 0x0044da40
void GFScript::ApplySpecialCamera(const ThornEntitySnap* snap, CThornComponent* obj,
                                   const float* cameraProps3)
{
    const char* const entityName = snap->Name;
    const size_t prefixLength = strlen("camera/");
    if (_strnicmp(entityName, "camera/", prefixLength) != 0)
        return;
    const char* const segment = entityName + prefixLength;

    SetpointProperties props;
    props.ExtractFromName(m_Name);
    props.SetSegment(segment);
    const char* const mapped = props.CombineToName();
    // Null if the name of the script is no setpoint name.
    const RoomCameraInfo* const info =
        mapped != nullptr ? m_Room->GetRoom()->FindCameraGeneric(mapped, m_ScriptFile) : nullptr;
    if (info == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot find remapped special camera %s implied by special "
              "camera name %s and character hardpoint name %s\n",
              __FILE__, __LINE__, TextOrEmpty(mapped), entityName, m_Name);
        return;
    }

    const Csys local = m_Frame.TransToFrame(info->Frame);
    SetGeoPose(obj, &local.Pos, &local.Orient);
    obj->SetFov(&cameraProps3[0]);
    obj->SetNear(&cameraProps3[1]);
    obj->SetFar(&cameraProps3[2]);
}

// Never becomes the active camera.
// Retail: 0x0044dba0
CThornComponent* GFScript::SpawnCamera(const ThornEntitySnap* snap)
{
    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Settings.Priority, false);
    return camera;
}

// A reference to a camera that no script created gets the camera of the room with this name. Its
// pose is used without the script frame.
// Retail: 0x0044dc20
CThornComponent* GFScript::SpawnCameraReference(const ThornEntitySnap* snap)
{
    CThornComponent* const found = g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_CAMERA, snap->Name);
    if (found != nullptr)
    {
        CThornCameraReference* const reference = new CThornCameraReference(m_Frame, this, snap);
        reference->SetTarget(found);
        return reference;
    }

    const RoomCameraInfo* const info =
        m_Room->GetRoom()->FindCamera(snap->Name, m_ScriptFile);
    if (info == nullptr)
    {
        CThornCameraReference* const reference = new CThornCameraReference(m_Frame, this, snap);
        reference->SetTarget(nullptr);
        return reference;
    }

    CThornCamera* const camera = new CThornCamera(m_Frame, this, snap);
    camera->Register(GetRoomRuntimeRoomCamera(m_Room), m_Settings.Priority, false);
    float fov;
    float nearValue;
    float farValue;
    fov = snap->Camera.Fovh;
    nearValue = snap->Camera.NearPlane;
    farValue = snap->Camera.FarPlane;
    SetGeoPose(camera, &info->Frame.Pos, &info->Frame.Orient);
    camera->SetFov(&fov);
    camera->SetNear(&nearValue);
    camera->SetFar(&farValue);
    return camera;
}

// No object when the player's ship is missing. A missing prop gives an object that moves nothing.
// Retail: 0x0044dd80
CThornComponent* GFScript::SpawnCompound(int index, const ThornEntitySnap* snap)
{
    const PetalCategory petalCategory = PetalInterfaceDatabase::GetCategory(
        ThornGetUserString(m_Engine, index, "category"));
    if (petalCategory == PETAL_CATEGORY_SPACESHIP && _stricmp(snap->TemplateName, "PlayerShip") == 0 &&
        GFObjectShip() == nullptr)
    {
        return nullptr;
    }

    CRoomObject* object = nullptr;
    long instance = INVALID_INSTANCE_INDEX;
    void* animScript = nullptr;
    Csys offset;
    bool useScene = false;
    ResolveCompoundTarget(index, &object, &instance, &animScript, &offset, &useScene);

    CThornCompound* const compound = new CThornCompound(m_Frame, offset, this, snap);
    compound->SetObject(object);
    compound->SetInstance(instance);
    compound->SetAnimScript(animScript);
    compound->SetUseScene(useScene);
    if (object == nullptr)
        return compound;

    object->LightGroup = snap->LtGrp;
    object->Layer = snap->SrtGrp;
    object->RenderMode = (RoomRenderMode)ThornGetRenderType(
        static_cast<const ThornEntity*>(snap));
    return compound;
}

// The player's pose is saved before the script changes it.
// Retail: 0x0044ded0
CThornComponent* GFScript::SpawnDeformable(int index, const ThornEntitySnap* snap)
{
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
        return nullptr;

    const char* const actorValue = ThornGetUserString(m_Engine, index, "Actor");
    std::string actor = TextOrEmpty(actorValue);
    _strlwr(actor.data());

    CCharacterObject* const character =
        ResolveCharacter(snap, actorValue != nullptr ? actor.c_str() : nullptr);
    if (character == nullptr)
        return nullptr;

    CThornDeformable* const deformable = new CThornDeformable(m_Frame, this, snap);
    deformable->SetCharacter(character);
    character->LightGroup = snap->LtGrp;
    character->Layer = snap->SrtGrp;
    character->RenderMode = ROOM_RENDER_MESH;
    deformable->SetActorName(snap->Name);
    if (actor == "player")
    {
        m_PlayerActor = true;
        m_PlayerCharacter = character;
        m_PlayerCsys = deformable->GetCharacterCsys();
        m_PlayerFloorHeight = character->GetFloorHeight();
        m_PlayerDeformInstance = deformable->GetDeformInstance();
    }
    return deformable;
}

// The name of a voice line comes after "VoiceProfile" and one separator.
// Retail: 0x0044e030
CThornComponent* GFScript::SpawnSound(int index, const ThornEntitySnap* snap)
{
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
        return nullptr;

    CThornSound* const sound = new CThornSound(m_Frame, this, snap);
    const bool spatial = (snap->Flags & THORN_ENTITY_FLAG_SOUND_SPATIAL) != 0;
    const char* templateObject = snap->TemplateName;
    bool voice = false;
    const size_t prefixLength = strlen("VoiceProfile");
    if (_strnicmp(templateObject, "VoiceProfile", prefixLength) == 0)
    {
        voice = true;
        templateObject += prefixLength;
        if (*templateObject != '\0')
        {
            ++templateObject;
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: template %s of sound %s in script %s has no voice line\n",
                    __FILE__, __LINE__, snap->TemplateName, snap->Name, m_ScriptFile);
        }
    }
    sound->BindTemplate(templateObject, voice);
    if (voice)
    {
        const char* const speaker = ThornGetUserString(m_Engine, index, "speaker");
        if (speaker == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Voice profile sound %s in script %s needs a speaker property",
                  __FILE__, __LINE__, snap->TemplateName, m_ScriptFile);
        }
        sound->SetSpeaker(speaker);
    }
    sound->SetUseScriptFade(m_Settings.SoundsUseFade);
    sound->SetSpatial(spatial);
    return sound;
}

// Retail: 0x0044e180
CThornComponent* GFScript::SpawnPlayerEngineSound(const ThornEntitySnap* snap)
{
    return new CThornPlayerEngineSound(m_Frame, this, snap);
}

// Retail: 0x0044e1f0
CThornComponent* GFScript::SpawnSoundReference(const ThornEntitySnap* snap)
{
    return new CThornSoundReference(m_Frame, this, snap);
}

// Retail: 0x0044e260
CThornComponent* GFScript::SpawnLight(const ThornEntitySnap* snap)
{
    return new CThornLight(m_Frame, this, snap);
}

// Retail: 0x0044e2d0
CThornComponent* GFScript::SpawnLightReference(const ThornEntitySnap* snap)
{
    return new CThornLightReference(m_Frame, this, snap);
}

// Retail: 0x0044e340
CThornComponent* GFScript::SpawnPsys(const ThornEntitySnap* snap)
{
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
        return nullptr;
    CThornPsys* const psys = new CThornPsys(m_Frame, this, snap);
    psys->BindVisEffect(snap->TemplateName);
    return psys;
}

// Retail: 0x0044e3c0
CThornComponent* GFScript::SpawnPlayerEnginePsys(const ThornEntitySnap* snap)
{
    return new CThornPlayerEnginePsys(m_Frame, this, snap);
}

// A reference uses the prop of the room with this name, the "PlayerShip" template the player's
// ship. Any other entity creates a prop, which the sequence or the room owns.
// Retail: 0x0044e430
void GFScript::ResolveCompoundTarget(int index, CRoomObject** outObject, long* outInstance,
                                      void** outAnimScript, Csys* outOffset,
                                      bool* outUseScene)
{
    *outObject = nullptr;
    *outInstance = INVALID_INSTANCE_INDEX;
    *outAnimScript = COMPOUND_NO_ANIM_SCRIPT;
    outOffset->SetIdentity();
    *outUseScene = false;

    const ThornEntitySnap* const snap = EntitySnap(m_Engine, index);
    if ((snap->Flags & THORN_ENTITY_FLAG_REFERENCE) != 0)
    {
        CObjectProp* const prop = m_Room->FindProp(snap->Name);
        if (prop == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot find referenced prop %s in the set layer",
                  __FILE__, __LINE__, snap->Name);
            return;
        }
        *outObject = prop;
        *outInstance = prop->GetEngineInstance();
        *outAnimScript = reinterpret_cast<void*>((uintptr_t)prop->GetMainScript());
        return;
    }

    const PetalCategory meshCategory = PetalInterfaceDatabase::GetCategory(
        ThornGetUserString(m_Engine, index, "category"));
    if (meshCategory == PETAL_CATEGORY_SPACESHIP && _stricmp(snap->TemplateName, "PlayerShip") == 0)
    {
        CObjectShip* const ship = GFObjectShip();
        if (ship == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "No player ship");
            return;
        }
        *outObject = ship;
        *outInstance = ship->GetEngineInstance();
        const InstanceIndex shipInstance = ship->GetEngineInstance();
        *outOffset = GFShipMountOffset(ship->GetHardpointSummary(), "HpMount", shipInstance);
        return;
    }

    *outUseScene = true;
    PropData data;
    data.TemplateObject = snap->TemplateName;
    data.Name = snap->Name;
    data.Type = meshCategory;
    data.Pos = snap->Pos;
    data.Orient = snap->Orient;
    const char* const loadout = ThornGetUserString(m_Engine, index, "loadout");
    data.Loadout = TextOrEmpty(loadout);

    CObjectProp* const prop = new CObjectProp(m_Room, data);
    *outObject = prop;
    *outInstance = prop->GetEngineInstance();
    *outAnimScript = reinterpret_cast<void*>((uintptr_t)prop->GetMainScript());
    if (!m_Settings.PropsToRoom)
        m_Sequence->AddProp(prop, data.Name.c_str());
    else
        m_Room->AddProp(prop);
}

// The player and the dealers come from the room. Other actors come from the mirror database, as
// m_Settings.BindMode says, or from the sequence; when both have none, a new character is created for the
// sequence.
// Retail: 0x0044e870
CCharacterObject* GFScript::ResolveCharacter(const ThornEntitySnap* snap, const char* actor)
{
    CCharacterObject* character = nullptr;
    bool player = false;
    bool role = false;
    if (actor != nullptr)
    {
        if (_stricmp(actor, "player") == 0)
            player = true;
        if (_stricmp(actor, "bartender") == 0 || _stricmp(actor, "trader") == 0 ||
            _stricmp(actor, "shipdealer") == 0 || _stricmp(actor, "equipment") == 0)
        {
            role = true;
        }
    }

    if (player)
    {
        character = m_Room->PlayerCharacter();
        if (character == nullptr)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "Player hardpoint is missing, so script cannot connect to the player.\n");
            return nullptr;
        }
        character->TakeOverForScript(m_Settings.OwnScript);
        return character;
    }
    if (role)
    {
        character = m_Room->FindCharacterByName(actor);
        if (character == nullptr)
            return nullptr;
        character->TakeOverForScript(m_Settings.OwnScript);
        return character;
    }

    if (m_Settings.BindMode == SCRIPT_BIND_MIRROR_FIRST)
    {
        character = m_Mirror->First();
    }
    else if (m_Settings.BindMode == SCRIPT_BIND_MIRROR_BY_NAME)
    {
        if (actor != nullptr)
            character = m_Mirror->Find(actor);
    }
    else if (m_Settings.BindMode != SCRIPT_BIND_SEQUENCE)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "Invalid character binding method\n");
    }
    if (character == nullptr)
        character = m_Sequence->FindCharacter(actor);

    if (character == nullptr)
    {
        CharacterProperties props;
        GetCostumeDescriptions()->GetCostume(snap->TemplateName, props.Cost);
        Csys characterFrame;
        characterFrame.Pos = snap->Pos;
        characterFrame.Orient = snap->Orient;
        character = CreateCharacterObject(props, nullptr, NO_CHARACTER_PLACEMENT, m_Room, true,
                                          characterFrame);
        if (character == nullptr)
            return nullptr;
        m_Sequence->AddCharacter(character, actor);
    }
    character->TakeOverForScript(m_Settings.OwnScript);
    return character;
}
