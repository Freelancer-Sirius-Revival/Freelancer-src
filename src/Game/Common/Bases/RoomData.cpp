// RoomData, the scene description of one room of a base.
//
// Retail: Common.dll, Common\RoomData.cpp.

#include "Common/RoomData.h"
#include "Decomp/MsvcrtCompat.h"
#include "Decomp/TextBuffer.h"
#include "Decomp/TextOrEmpty.h"
#include "Core/MsvcrtAtof.h"
#include "Thorn/Thorn.h"
#include "Common/Fuse.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"
#include <d3d9types.h>
#include "X86Math/X86Math.h"
#include "INI/CommonFileNames.h"

#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

// Constants local to this file.
namespace
{
    // "all", the kind, the script and the priority.
    constexpr int SCENE_VALUE_SLOTS = 4;

    // A name that older room files have. It is not read.
    struct ObsoleteName
    {
        char const* Name;
        char const* Hint;
        int Severity = FDUMP_WARNING;
    };

    ObsoleteName const OBSOLETE_HEADERS[] = {
        {"Cloud", ""},
        {"Fog", ", fog settings should be in scripts"},
        {"GoodsCartPlacement", ""},
        {"RepairRobotPlacement", ""},
        {"GoodsPilePlacement", ""},
        {"ShipPlacement", ""},
        {"MonitorPlacement", ""},
        {"Effect", ""},
        {"AvailableShip", ""},
        {"Billboard", ""},
        {"Light", ""},
        {"Lighting", ""},
    };

    // Of [Room] and [Room_Info].
    ObsoleteName const OBSOLETE_ROOM_KEYS[] = {
        {"mesh", ", use the setscript to specify the room mesh"},
        {"background_script", ", use scene"},
        {"background_script_oneshot", ", use scene"},
        {"mission_vendor_type", ""},
        {"goodscart_script_fighter", ", use goodscart_script"},
        {"goodscart_script_elite", ", use goodscart_script"},
        {"goodscart_script_freighter", ", use goodscart_script"},
        {"news_material", "", FDUMP_ERROR},
        {"is_outside", ""},
    };

    ObsoleteName const OBSOLETE_CAMERA_KEYS[] = {
        {"index", ", use a camera name"},
        {"near_plane", ", use a camera name"},
        {"far_plane", ", use a camera name"},
    };

    // Of [CharacterPlacement] and [Hotspot].
    ObsoleteName const OBSOLETE_ZOOM_KEYS[] = {
        {"zoom_in", "", FDUMP_ERROR},
        {"zoom_out", "", FDUMP_ERROR},
    };
} // namespace

// Helpers local to this file.
namespace
{
    void WarnObsolete(ObsoleteName const& obsolete, char const* format, char const* fileName)
    {
        char name[0x40];
        FormatToBuffer(name, format, obsolete.Name);
        g_Fdump(obsolete.Severity, "%s(%d) : *** %s: %s is obsolete in %s%s\n", __FILE__, __LINE__,
              obsolete.Severity == FDUMP_ERROR ? "ERROR" : "WARNING", name, fileName, obsolete.Hint);
    }

    // For a header that is not read. An unknown one gives no warning here.
    void WarnObsoleteHeader(INIReader& reader)
    {
        for (ObsoleteName const& obsolete : OBSOLETE_HEADERS)
        {
            if (reader.IsHeader(obsolete.Name))
                WarnObsolete(obsolete, "[%s]", reader.GetFileName());
        }
    }

    // For a key that is not read. An unknown one gives no warning here.
    template <size_t COUNT>
    void WarnObsoleteKey(INIReader& reader, ObsoleteName const (&obsoleteKeys)[COUNT])
    {
        for (ObsoleteName const& obsolete : obsoleteKeys)
        {
            if (reader.IsValue(obsolete.Name))
                WarnObsolete(obsolete, "%s", reader.GetFileName());
        }
    }

    // "id [, oneshot]"
    void ReadSoundLine(INIReader& reader, IDString& sound, bool& loop)
    {
        sound.ID = CreateNicknameID(reader.GetValueString(0));
        loop = reader.IsValueEmpty(1) || CallDacomStricmp(reader.GetValueString(1), "oneshot") != 0;
    }

    // Case does not matter.
    template <typename Record>
    Record* FindLastNamed(std::vector<Record*> const& records, char const* name)
    {
        Record* found = nullptr;
        for (Record* record : records)
        {
            if (CallDacomStricmp(name, record->Name.c_str()) == 0)
                found = record;
        }
        return found;
    }

    // Compares the generic parts of the names.
    template <typename Record>
    Record* FindLastGeneric(std::vector<Record*> const& records, std::string const& generic)
    {
        Record* found = nullptr;
        for (Record* record : records)
        {
            std::string const candidate = RoomData::MakeSetpointNameGeneric(record->Name.c_str());
            if (CallDacomStricmp(generic.c_str(), candidate.c_str()) == 0)
                found = record;
        }
        return found;
    }
} // namespace

void FlashLightSetInfo::ReadFlashLightKeys(INIReader& reader, bool acceptNumLights)
{
    // 1 / 255.
    const float BYTE_TO_UNIT = 0.003921568859368563f;

    while (reader.ReadValue())
    {
        if (reader.IsValue("color"))
        {
            m_Color = reader.GetVector();
        }
        else if (reader.IsValue("icolor"))
        {
            m_Color = reader.GetVector();
            m_Color *= BYTE_TO_UNIT;
        }
        else if (reader.IsValue("scale"))
        {
            m_Scale = reader.GetValueFloat(0);
        }
        // The second name is a typing error in a room of the original (CB-293).
        else if (reader.IsValue("gap") ||
                 reader.IsValue(":gap"))
        {
            m_Gap = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("blink"))
        {
            m_Blink = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("endpause"))
        {
            m_EndPause = reader.GetValueFloat(0);
        }
        else if ((reader.IsValue("hardpoint") || reader.IsValue("setpoint")) && m_NumLights >= LIGHT_SLOTS)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: a flashlight block has more than %d hardpoint and "
                  "setpoint lines; %s is left out\n",
                  __FILE__, __LINE__, reader.GetFileName(), (int)LIGHT_SLOTS,
                  reader.GetValueString());
        }
        else if (reader.IsValue("hardpoint"))
        {
            // A hardpoint and a setpoint take one slot each.
            m_HardpointNames[m_NumLights] = reader.GetValueString();
            m_NumLights += 1;
        }
        else if (reader.IsValue("setpoint"))
        {
            m_SetpointNames[m_NumLights] = reader.GetValueString();
            m_NumLights += 1;
        }
        else if (acceptNumLights && reader.IsValue("numlights"))
        {
            m_NumLineLights = (long)reader.ValueNum(0);
            if (m_NumLineLights > LIGHT_SLOTS)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: %s: [FlashlightLine] has numlights = %ld; the limit is %d\n",
                      __FILE__, __LINE__, reader.GetFileName(), m_NumLineLights, (int)LIGHT_SLOTS);
                m_NumLineLights = LIGHT_SLOTS;
            }
        }
    }
}

// Helpers local to this file.
namespace
{
    template <class RecordType>
    RecordType* AppendRoomRecord(std::vector<RecordType*>& records)
    {
        RecordType* const record = new RecordType();
        records.push_back(record);
        return record;
    }

    template <class RecordType>
    void DeleteRoomRecords(std::vector<RecordType*>& records)
    {
        for (RecordType* record : records)
            delete record;
        records.clear();
    }
} // namespace

// Retail: 0x06274150
RoomData::RoomData()
{
    Music.Clear();
    Ambient.Clear();
}

// Retail: 0x06274300
RoomData::~RoomData()
{
    DeleteRoomRecords(Cameras);
    DeleteRoomRecords(Lights);
    DeleteRoomRecords(Props);
    DeleteRoomRecords(Setpoints);
    DeleteRoomRecords(CharacterPlacements);
    DeleteRoomRecords(ShipPlacements);
    DeleteRoomRecords(Hotspots);
    DeleteRoomRecords(FlashLightSets);
    DeleteRoomRecords(AmbientScripts);
}

// Helpers local to this file.
namespace
{
    double const INV255_DOUBLE = 0.00392156862745098;

    float AmbientChannel(unsigned int raw)
    {
        int const value = (int)raw;
        return (float)(value * INV255_DOUBLE);
    }

    // blobDirection turned by the entity's orientation, with length 1.
    void TurnLightDirection(Csys const& frame, Vector const& blobDirection, Vector& out)
    {
        Vector const turned = RotateVector(frame.Orient, blobDirection);
        double const lengthSq = (double)turned.x * turned.x +
                                (double)turned.y * turned.y +
                                (double)turned.z * turned.z;
        double const invLength = 1.0 / sqrt(lengthSq);
        out.x = (float)(turned.x * invLength);
        out.y = (float)(turned.y * invLength);
        out.z = (float)(turned.z * invLength);
    }
} // namespace

// Sorts the entities of the script by type. Then each setpoint whose name follows the convention
// gets a character placement.
// Retail: 0x06274b40
void RoomData::ReadSetScript(char const* relPath)
{
    IScriptEngine* engine = ThornScriptLoad(relPath);
    if (engine == nullptr)
        return;

    int const entityCount = (int)engine->GetEntityCount();
    for (int index = 0; index < entityCount; ++index)
    {
        ThornEntitySnap const* const entity = engine->GetEntityDesc(index);
        Csys frame;
        CsysFromPosOrient(frame, entity->Pos, entity->Orient);
        char const* const name = entity->Name;
        int const type = entity->Type;

        if (type == THORN_ENTITY_COMPOUND)
        {
            AddSetScriptProp(engine, index, frame, relPath);
        }
        else if (type == THORN_ENTITY_CAMERA)
        {
            // A camera is a setpoint as well.
            AddSetScriptCamera(frame, name, entity->Camera);
            AddSetScriptSetpoint(frame, name);
        }
        else if (type == THORN_ENTITY_LIGHT)
        {
            ReadSetScriptLight(frame, entity);
        }
        else if (type == THORN_ENTITY_MARKER)
        {
            AddSetScriptSetpoint(frame, name);
        }
        else if (type == THORN_ENTITY_SCENE)
        {
            AmbientColor.x = AmbientChannel(entity->Scene.Ambient[0]);
            AmbientColor.y = AmbientChannel(entity->Scene.Ambient[1]);
            AmbientColor.z = AmbientChannel(entity->Scene.Ambient[2]);
        }
    }

    ThornScriptDestroy(&engine);

    for (SetpointInfo const* setpoint : Setpoints)
    {
        if (!setpoint->Props.Valid)
            continue;
        CharPlaceInfo* const place = AppendRoomRecord(CharacterPlacements);
        place->Name = setpoint->Name;
        place->Frame = setpoint->Frame;
        place->CharType = setpoint->Props.CharType;
        place->Posture = setpoint->Props.Posture;
        place->ZoneScript = setpoint->Props.ZoneScript;
    }
}

// Two lights have a name with a meaning. The others become lights of the room.
void RoomData::ReadSetScriptLight(Csys const& frame, ThornEntitySnap const* entity)
{
    ThornLightProps const& blob = entity->Light;
    Vector blobDirection = blob.Direction;
    int const lightType = blob.D3d.Type;
    Vector blobColor;
    blobColor.x = blob.D3d.Diffuse[0];
    blobColor.y = blob.D3d.Diffuse[1];
    blobColor.z = blob.D3d.Diffuse[2];
    if (CallDacomStricmp(entity->Name, "LtShadowSource") == 0)
    {
        ShadowLight = true;
    }
    else if (CallDacomStricmp(entity->Name, "LtGlareSource") == 0)
    {
        GlareLight = true;
        if (lightType == D3DLIGHT_DIRECTIONAL)
        {
            TurnLightDirection(frame, blobDirection, GlareLightDirection);
            GlareLightWorldSpaceDir = true;
        }
        else
        {
            GlareLightPosition = frame.Pos;
            GlareLightWorldSpaceDir = false;
        }
        GlareLightColor = blobColor;
    }
    else if (blob.On != 0)
    {
        AddSetScriptLight(frame, blob, entity->LtGrp);
    }
}

// Retail: 0x062770a0
void RoomData::ReadFromINI(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: room file %s cannot be opened; the room is black and has no buttons\n",
                __FILE__, __LINE__, relPath);
        return;
    }
    reader.WarnUnknownNames(ROOM_NAMES);

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Room") || reader.IsHeader("Room_Info"))
        {
            ReadRoomInfoBlock(&reader);
        }
        else if (reader.IsHeader("Room_Sound") || reader.IsHeader("Sound"))
        {
            ReadSoundBlock(&reader);
        }
        else if (reader.IsHeader("Camera"))
        {
            ReadCameraBlock(&reader);
        }
        else if (reader.IsHeader("CharacterPlacement"))
        {
            ReadCharacterPlacementBlock(&reader);
        }
        else if (reader.IsHeader("PlayerShipPlacement"))
        {
            ReadPlayerShipPlacementBlock(&reader);
        }
        else if (reader.IsHeader("ForSaleShipPlacement"))
        {
            ReadForSaleShipPlacementBlock(&reader);
        }
        else if (reader.IsHeader("Hotspot"))
        {
            ReadHotspotBlock(&reader);
        }
        else if (reader.IsHeader("FlashlightSet"))
        {
            ReadFlashLightSetBlock(&reader);
        }
        else if (reader.IsHeader("FlashlightLine"))
        {
            ReadFlashLightLineBlock(&reader);
        }
        else
        {
            WarnObsoleteHeader(reader);
        }
    }
    reader.Close();
}

// Retail: 0x06277c50
void RoomData::Load()
{
    if (!Loaded)
        ReadFromINI(FilePath.c_str());
    Loaded = true;
}

// The debug names give a fixed frame.
// Retail: 0x06275bb0
void RoomData::SetupCamera()
{
    Camera = RoomCameraInfo();

    if (CameraName.empty())
        return;

    if (CallDacomStricmp(CameraName.c_str(), "debug_detailtest") == 0)
    {
        Camera.Frame.Pos.x = -1.002f;
        Camera.Frame.Pos.y = 1.418f;
        Camera.Frame.Pos.z = 2.807f;
        Camera.Frame.Orient.e[0][0] = 0.985f;
        Camera.Frame.Orient.e[0][1] = -0.0308f;
        Camera.Frame.Orient.e[0][2] = 0.1696f;
        Camera.Frame.Orient.e[1][0] = -0.0013f;
        Camera.Frame.Orient.e[1][1] = 0.9826f;
        Camera.Frame.Orient.e[1][2] = 0.1853f;
        Camera.Frame.Orient.e[2][0] = -0.1724f;
        Camera.Frame.Orient.e[2][1] = -0.1828f;
        Camera.Frame.Orient.e[2][2] = 0.9679f;
        return;
    }

    if (CallDacomStricmp(CameraName.c_str(), "debug_straight_up") == 0)
    {
        Camera.Frame.Orient.e[0][0] = 1.0f;
        Camera.Frame.Orient.e[0][1] = 0.0f;
        Camera.Frame.Orient.e[0][2] = 0.0f;
        Camera.Frame.Orient.e[1][0] = 0.0f;
        Camera.Frame.Orient.e[1][1] = 0.0f;
        Camera.Frame.Orient.e[1][2] = -1.0f;
        Camera.Frame.Orient.e[2][0] = 0.0f;
        Camera.Frame.Orient.e[2][1] = 1.0f;
        Camera.Frame.Orient.e[2][2] = 0.0f;
        return;
    }

    if (CallDacomStricmp(CameraName.c_str(), "debug_anim") == 0)
    {
        Camera.Frame.Pos.x = -2.816f;
        Camera.Frame.Pos.y = 1.19f;
        Camera.Frame.Pos.z = 4.999f;
        Camera.Frame.Orient.e[0][0] = 0.040315f;
        Camera.Frame.Orient.e[1][0] = -0.10296f;
        Camera.Frame.Orient.e[2][0] = -0.99387f;
        Camera.Frame.Orient.e[0][1] = -0.17504f;
        Camera.Frame.Orient.e[1][1] = 0.97857f;
        Camera.Frame.Orient.e[2][1] = -0.10848f;
        Camera.Frame.Orient.e[0][2] = 0.98374f;
        Camera.Frame.Orient.e[1][2] = 0.17834f;
        Camera.Frame.Orient.e[2][2] = 0.021429f;
        return;
    }

    for (RoomCameraInfo const* candidate : Cameras)
    {
        if (CallDacomStricmp(CameraName.c_str(), candidate->Name.c_str()) == 0)
        {
            Camera = *candidate;
            return;
        }
    }
}

// Retail: 0x06277c10
void RoomData::Init(UniverseBaseID newBaseID, BaseRoomID newRoomID,
                    char const* newNickname, char const* newFile)
{
    BaseID = newBaseID;
    RoomID = newRoomID;
    Nickname = newNickname;
    FilePath = newFile;
    Loaded = false;
}

// Retail: 0x06277c70
void RoomData::Fixup(long instance)
{
    SetupCamera();
    CHardpointSummary hpSum;
    if (instance != INVALID_INSTANCE_INDEX)
        hpSum.AnalyzeInstance(instance);
    FixupFlashLightList(&hpSum);
}

// Retail: 0x06277d20
void RoomData::Unfixup()
{
    UnsetupCamera();
    UnfixupFlashLightList();
}

// Retail: 0x06277000
void RoomData::FixupFlashLightList(CHardpointSummary const* hpSum)
{
    for (FlashLightSetInfo* lightSet : FlashLightSets)
        lightSet->Fixup(hpSum, this);
}

// Retail: 0x06277050
void RoomData::UnfixupFlashLightList()
{
    for (FlashLightSetInfo* lightSet : FlashLightSets)
        lightSet->Unfixup();
}

// Retail: 0x06277960
void RoomData::EnumerateCharacterPlacementINI(
    void(__cdecl* callback)(int, INIReader*, void*), void* context) const
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, FilePath.c_str(), DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;

    int blockIndex = 0;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("CharacterPlacement"))
        {
            callback(blockIndex, &reader, context);
            ++blockIndex;
        }
    }
    reader.Close();
}

RoomCameraInfo const* RoomData::GetCameraInfo() const
{
    return &Camera;
}

// [Room] or [Room_Info].
// Retail: 0x06275490
void RoomData::ReadRoomInfoBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("set_script"))
        {
            ReadSetScript(reader->GetValueString());
        }
        else if ((reader->IsValue("animation") || reader->IsValue("animation_oneshot")) &&
                 Animations.size() >= ANIMATION_SLOTS)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: %s: [Room] block has more than %d animation lines; %s is "
                  "left out\n",
                  __FILE__, __LINE__, reader->GetFileName(), (int)ANIMATION_SLOTS,
                  reader->GetValueString());
        }
        else if (reader->IsValue("animation"))
        {
            Animations.push_back({reader->GetValueString(), true});
        }
        else if (reader->IsValue("animation_oneshot"))
        {
            Animations.push_back({reader->GetValueString(), false});
        }
        else if (reader->IsValue("goodscart_script"))
        {
            GoodscartScript = reader->GetValueString();
            GoodscartPriorityID = 0;
            if (!reader->IsValueEmpty(1))
                GoodscartPriorityID = CreateID(reader->GetValueString(1));
        }
        else if (reader->IsValue("scene"))
        {
            ReadAmbientScript(reader);
        }
        else
        {
            WarnObsoleteKey(*reader, OBSOLETE_ROOM_KEYS);
        }
    }
}

// One "scene = [all,] ambient|traffic|once, script.thn [, priority]" line.
// Retail: 0x062752b0
void RoomData::ReadAmbientScript(INIReader* reader)
{
    char values[SCENE_VALUE_SLOTS][0x100];
    int valueCount = 0;
    while (valueCount < SCENE_VALUE_SLOTS && !reader->IsValueEmpty(valueCount))
    {
        if (strlen(reader->GetValueString(valueCount)) >= sizeof(values[valueCount]))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Invalid scene = specification in [Room] block in file %s\n"
                  "A value is longer than %d characters\n",
                  __FILE__, __LINE__, reader->GetFileName(), (int)sizeof(values[0]) - 1);
            return;
        }
        CopyToBuffer(values[valueCount], reader->GetValueString(valueCount));
        ++valueCount;
    }

    int first = 0;
    if (valueCount >= 1 && CallDacomStricmp(values[0], "all") == 0)
        first = 1;
    valueCount -= first;
    if (valueCount != 2 && valueCount != 3)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid scene = specification in [Room] block in file %s\n"
              "Expecting: scene = ambient|traffic|once, script.thn, [priority]\n",
              __FILE__, __LINE__, reader->GetFileName());
        return;
    }

    char const* const typeName = values[first];
    char const* const scriptPath = values[first + 1];
    char const* priorityName = nullptr;
    if (valueCount == 3)
        priorityName = values[first + 2];

    int type = 0;
    if (CallDacomStricmp(typeName, "ambient") == 0)
    {
        type = AMBIENT_SCRIPT_AMBIENT;
    }
    else if (CallDacomStricmp(typeName, "traffic") == 0)
    {
        type = AMBIENT_SCRIPT_TRAFFIC;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: traffic ambient is obsolete in room .ini %s\n",
              __FILE__, __LINE__, reader->GetFileName());
    }
    else if (CallDacomStricmp(typeName, "once") == 0)
    {
        type = AMBIENT_SCRIPT_ONCE;
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Invalid scene = specification in [Room] block in file %s\n"
              "Expecting: scene = ambient|traffic|once, script.thn\n",
              __FILE__, __LINE__, reader->GetFileName());
        return;
    }

    unsigned priority = 0;
    if (priorityName != nullptr)
        priority = CreateID(priorityName);

    AmbientScriptInfo* const script = AppendRoomRecord(AmbientScripts);
    script->Type = type;
    script->Path = scriptPath;
    script->Priority = priority;
}

// Retail: 0x06275aa0
void RoomData::ReadCameraBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            CameraName = reader->GetValueString();
        else
            WarnObsoleteKey(*reader, OBSOLETE_CAMERA_KEYS);
    }
}

// [Sound] / [Room_Sound]: "music" / "ambient" = id [, oneshot].
// Retail: 0x06275860
void RoomData::ReadSoundBlock(INIReader* reader)
{
    while (reader->ReadValue())
    {
        if (reader->IsValue("music"))
            ReadSoundLine(*reader, Music, MusicLoop);
        else if (reader->IsValue("ambient"))
            ReadSoundLine(*reader, Ambient, AmbientLoop);
    }
}

// Gives an existing placement its start script. The placements come from the setpoints.
// Retail: 0x06276540
void RoomData::ReadCharacterPlacementBlock(INIReader* reader)
{
    std::string name;
    std::string startScript;
    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            name = reader->GetValueString();
        else if (reader->IsValue("start_script"))
            startScript = reader->GetValueString();
        else
            WarnObsoleteKey(*reader, OBSOLETE_ZOOM_KEYS);
    }

    if (name.empty())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: [CharacterPlacement] in file %s did not supply name\n",
              __FILE__, __LINE__, reader->GetFileName());
        return;
    }

    CharPlaceInfo* const found = FindCharacterPlacement(name.c_str());
    if (found != nullptr)
        found->StartScript = startScript;
    else
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: [CharacterPlacement] in file %s refers to setpoint %s which does "
              "not exist\n",
              __FILE__, __LINE__, reader->GetFileName(), name.c_str());
}

// "name" is a setpoint that gives the nickname and the frame. An empty block adds a placement too.
// Retail: 0x06276730
void RoomData::ReadPlayerShipPlacementBlock(INIReader* reader)
{
    ShipPlaceInfo* const place = AppendRoomRecord(ShipPlacements);
    place->ForPlayerShip = true;
    place->ForSaleShip = false;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            ApplySetpoint(reader->GetValueString(), &place->Nickname, &place->Frame, reader->GetFileName());
        else if (reader->IsValue("landing_script"))
            place->LandingScript = reader->GetValueString();
        else if (reader->IsValue("launching_script"))
            place->LaunchingScript = reader->GetValueString();
    }
}

// Retail: 0x062768b0
void RoomData::ReadForSaleShipPlacementBlock(INIReader* reader)
{
    ShipPlaceInfo* const place = AppendRoomRecord(ShipPlacements);
    place->ForPlayerShip = false;
    place->ForSaleShip = true;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            ApplySetpoint(reader->GetValueString(), &place->Nickname, &place->Frame, reader->GetFileName());
    }
}

// The state_read keys add their bits; the state_transition keys fill the slots in order.
// Retail: 0x062769d0
void RoomData::ReadHotspotBlock(INIReader* reader)
{
    static const OptionSpec HOTSPOT_BEHAVIORS[] = {
        {"ExitDoor", HOTSPOT_EXIT_DOOR},                 {"NewsVendor", HOTSPOT_NEWS_VENDOR},
        {"MissionVendor", HOTSPOT_MISSION_VENDOR},       {"Launch", HOTSPOT_LAUNCH},
        {"StartDealer", HOTSPOT_START_DEALER},           {"StartShipDealer", HOTSPOT_START_SHIP_DEALER},
        {"FrontDesk", HOTSPOT_FRONT_DESK},               {"StartEquipDealer", HOTSPOT_START_EQUIP_DEALER},
        {"MoveRight", HOTSPOT_MOVE_RIGHT},               {"MoveLeft", HOTSPOT_MOVE_LEFT},
        {"VirtualRoom", HOTSPOT_VIRTUAL_ROOM},           {"Repair", HOTSPOT_REPAIR},
    };

    RoomButtonInfo& button = *AppendRoomRecord(Hotspots);
    std::string behaviorName;

    while (reader->ReadValue())
    {
        if (reader->IsValue("name"))
            button.Name = reader->GetValueString();
        else if (reader->IsValue("behavior"))
        {
            behaviorName = reader->GetValueString();
            std::string text = behaviorName;
            button.Behavior = (int)SelectOptionFromString(
                text.data(), HOTSPOT_BEHAVIORS, (int)std::size(HOTSPOT_BEHAVIORS));
        }
        else if (reader->IsValue("room_switch"))
            button.RoomSwitch = reader->GetValueString();
        else if (reader->IsValue("virtual_room"))
            button.VirtualRoom = reader->GetValueString();
        else if (reader->IsValue("set_virtual_room"))
            button.TargetVirtualRoom = reader->GetValueString();
        // Through 64 bits, so that a value with the highest bit is kept.
        else if (reader->IsValue("state_read"))
            button.StateRead |= (unsigned int)(__int64)reader->ValueNum(0);
        else if (reader->IsValue("state_transition"))
        {
            for (std::string& transition : button.StateTransition)
            {
                if (transition.empty())
                {
                    transition = reader->GetValueString();
                    break;
                }
            }
        }
        else
        {
            WarnObsoleteKey(*reader, OBSOLETE_ZOOM_KEYS);
        }
    }

    if (button.Behavior == NO_HOTSPOT_BEHAVIOR && behaviorName.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Hotspot] %s has no behavior; the button is missing\n",
                __FILE__, __LINE__, reader->GetFileName(), button.Name.c_str());
    }
    else if (button.Behavior == NO_HOTSPOT_BEHAVIOR)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Hotspot] %s names behavior %s, which does not exist; the "
                "button is missing\n",
                __FILE__, __LINE__, reader->GetFileName(), button.Name.c_str(), behaviorName.c_str());
    }
}

// Retail: 0x06276c00
void RoomData::ReadFlashLightSetBlock(INIReader* reader)
{
    FlashLightSetInfo* const set = AppendRoomRecord(FlashLightSets);
    set->SetMode(FLASH_LIGHT_MODE_SET);
    set->ReadFlashLightKeys(*reader, false);
}

// Retail: 0x06276df0
void RoomData::ReadFlashLightLineBlock(INIReader* reader)
{
    FlashLightSetInfo* const set = AppendRoomRecord(FlashLightSets);
    set->SetMode(FLASH_LIGHT_MODE_LINE);
    set->ReadFlashLightKeys(*reader, true);
}

// Retail: 0x06275960
void RoomData::AddSetScriptLight(Csys const& frame, ThornLightProps const& props, unsigned char type)
{
    RoomLightInfo* const light = AppendRoomRecord(Lights);
    light->Frame = frame;
    light->Direction = props.Direction;
    light->D3d = props.D3d;
    light->Type = type;
}

// Retail: 0x062759b0
void RoomData::AddSetScriptProp(IScriptEngine* engine, int index, Csys const& frame, char const* relPath)
{
    ThornEntitySnap const* const entity = engine->GetEntityDesc(index);
    unsigned const flags = (unsigned)entity->Flags;

    char const* const categoryName = ThornGetUserString(engine, index, "category");
    if (categoryName == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Entity %s in hardpoint script %s does not have a "
              "category.\nIt might be incorrectly marked as a reference.",
              __FILE__, __LINE__, entity->Name, relPath);
        return;
    }
    PetalCategory const category = PetalInterfaceDatabase::GetCategory(categoryName);
    char const* const loadout = ThornGetUserString(engine, index, "loadout");
    char const* const priorityText = ThornGetUserString(engine, index, "priority");

    RoomPropInfo* const prop = AppendRoomRecord(Props);
    prop->TemplateName = TextOrEmpty(entity->TemplateName);
    prop->Name = TextOrEmpty(entity->Name);
    prop->Category = category;
    prop->Frame = frame;
    prop->LitAmbient = (flags & THORN_ENTITY_FLAG_LIT_AMBIENT) != 0;
    prop->LitDynamic = (flags & THORN_ENTITY_FLAG_LIT_DYNAMIC) != 0;
    prop->Fog = ThornGetUserString(engine, index, "nofog") == nullptr;
    prop->RoomMain = category == PETAL_CATEGORY_ROOM ||
                     ThornGetUserString(engine, index, "hardpoint") != nullptr;
    prop->LightGroup = entity->LtGrp;
    prop->Layer = (unsigned char)entity->SrtGrp;
    prop->RenderType = ThornGetRenderType(entity);
    prop->Loadout = TextOrEmpty(loadout);
    prop->PriorityID = priorityText != nullptr ? CreateID(priorityText) : 0;
    prop->RunningLights = ThornGetUserString(engine, index, "running_lights") != nullptr;
}

// Retail: 0x06275a50
void RoomData::AddSetScriptCamera(Csys const& frame, char const* name, ThornCameraProps const& props)
{
    RoomCameraInfo* const info = AppendRoomRecord(Cameras);
    info->Name = name;
    info->Frame = frame;
    info->Fov = props.Fovh;
    info->NearPlane = props.NearPlane;
    info->FarPlane = props.FarPlane;
}

// Retail: 0x06276180
void RoomData::AddSetScriptSetpoint(Csys const& frame, char const* name)
{
    SetpointInfo* const setpoint = AppendRoomRecord(Setpoints);
    setpoint->Name = name;
    setpoint->Frame = frame;
    setpoint->Props.ExtractFromName(name);
}

// Retail: 0x06275f30
void RoomData::UnsetupCamera()
{
    Camera = RoomCameraInfo();
}

// Retail: 0x06275fa0
RoomCameraInfo const* RoomData::FindCamera(char const* name, char const* scriptName) const
{
    RoomCameraInfo const* const found = FindLastNamed(Cameras, name);
    if (found == nullptr)
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: script %s calls for camera %s which does not exist in room "
              ".ini = %s\n",
              __FILE__, __LINE__, scriptName, name, FilePath.c_str());
    return found;
}

// Retail: 0x06276030
RoomCameraInfo const* RoomData::FindCameraGeneric(char const* pattern, char const* scriptName) const
{
    std::string const generic = MakeSetpointNameGeneric(pattern);

    RoomCameraInfo const* const found = FindLastGeneric(Cameras, generic);
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for a camera name matching */%s/*, but none "
              "exist in room .ini = %s\n",
              __FILE__, __LINE__, scriptName, generic.c_str(), FilePath.c_str());
    return found;
}

// Retail: 0x062761c0
SetpointInfo const* RoomData::FindSetpoint(char const* name, char const* scriptName) const
{
    SetpointInfo const* const found = FindLastNamed(Setpoints, name);
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              __FILE__, __LINE__, scriptName, name, FilePath.c_str());
    return found;
}

// Retail: 0x06276250
SetpointInfo const* RoomData::FindSetpointGeneric(char const* pattern, char const* scriptName) const
{
    std::string const generic = MakeSetpointNameGeneric(pattern);

    SetpointInfo const* const found = FindLastGeneric(Setpoints, generic);
    if (found == nullptr)
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: script %s calls for setpoint %s which does not exist in room "
              ".ini = %s\n",
              __FILE__, __LINE__, scriptName, pattern, FilePath.c_str());
    return found;
}

// The last placement with the name wins.
// Retail: 0x062763b0
CharPlaceInfo* RoomData::FindCharacterPlacement(char const* name)
{
    return FindLastNamed(CharacterPlacements, name);
}

// Retail: 0x06276420
SetpointInfo const* RoomData::ApplySetpoint(char const* name, std::string* outName,
                                             Csys* outFrame, char const* scriptName)
{
    SetpointInfo const* const setpoint = FindSetpoint(name, scriptName);
    if (setpoint == nullptr)
        return nullptr;
    if (outName != nullptr && outName->empty())
        *outName = setpoint->Name;
    *outFrame = setpoint->Frame;
    return setpoint;
}

// The part between the first and the last "/", or "" with fewer than two.
// Retail: 0x062764e0
std::string __cdecl RoomData::MakeSetpointNameGeneric(char const* name)
{
    char const* const firstSlash = strchr(name, '/');
    char const* const lastSlash = strrchr(name, '/');
    if (firstSlash == lastSlash)
        return std::string();
    return std::string(firstSlash + 1, lastSlash);
}
