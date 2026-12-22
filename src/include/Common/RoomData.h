// RoomData, the description of one room of a base, and the records it owns. See docs/re/common.md
// (bases, rooms).
//
// Retail: Common.dll, Common\RoomData.cpp and Common\SetpointProperties.cpp.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Render/D3DLight8.h"

#include "Exports.h"
#include "Csys.h"
#include "Hardpoint.h"
#include "ThornScript.h"
#include "BaseProperties.h"

#include <list>
#include <vector>

class INIReader;
struct CObject;

// The "pc", "npc", "none" or "rpc" part of a setpoint name.
enum SetpointCharType
{
    SETPOINT_CHAR_NONE = -1,
    SETPOINT_CHAR_NPC = 0,
    SETPOINT_CHAR_PC = 1,
    SETPOINT_CHAR_RPC = 2,
};

// The last part of a setpoint name: "stand", "sitlow" or "sithigh". Any other text is
// SETPOINT_POSTURE_SPECIAL, a relocation marker.
enum SetpointPosture : int
{
    SETPOINT_POSTURE_UNSET = -1,
    SETPOINT_POSTURE_STAND = 0,
    SETPOINT_POSTURE_SIT_LOW = 1,
    SETPOINT_POSTURE_SIT_HIGH = 2,
    SETPOINT_POSTURE_SPECIAL = 3,
};

// The parts of a setpoint name: "zs|zg / pc|npc|none|rpc / Segment / Zone / NameBuffer / posture",
// for example "zs/pc/Segment/00/Name/stand".
struct COMMON_API SetpointProperties
{
    SetpointProperties();
    ~SetpointProperties();
    SetpointProperties(SetpointProperties const& other);
    SetpointProperties& operator=(SetpointProperties const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    // Sets NameBuffer, in upper case. It does not set Segment.
    void SetSegment(char const* segment);  // retail: set_segment
    void ExtractFromName(char const* name);  // retail: extract_from_name
    char const* CombineToName() const;  // retail: combine_to_name

    unsigned char Valid;       // 1 if the name follows the convention
    unsigned char ZoneScript;  // 1 for "zs" (zone or solar), 0 for "zg" (zone group)
    int CharType;               // SetpointCharType
    char const* Segment;        // owned
    int Zone;                   // -1 if not set
    char NameBuffer[16];        // the name part in upper case, at most 15 characters
    int Posture;                // SetpointPosture
};

// A camera of the set script, or the one that [Camera] names.
struct COMMON_API RoomCameraInfo
{
    RoomCameraInfo();
    // The implicit copy constructor shares Name; operator= copies it.
    ~RoomCameraInfo();
    RoomCameraInfo& operator=(RoomCameraInfo const& other);

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    Csys Frame;
    float Fov;
    float NearPlane;
    float FarPlane;
};

// A named position in a room, from a marker or a camera of the set script.
struct COMMON_API SetpointInfo
{
    SetpointInfo();
    ~SetpointInfo();
    SetpointInfo& operator=(SetpointInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    Csys Frame;
    SetpointProperties Props;
};

// The place of a character in a room.
struct COMMON_API CharPlaceInfo
{
    CharPlaceInfo();
    ~CharPlaceInfo();

    CharPlaceInfo& operator=(CharPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    bool IsNamed(char const* name) const;  // retail: is_named

    char const* Name;
    // From the setpoint with the same name. Only StartScript comes from the [CharacterPlacement]
    // block.
    Csys Frame;
    int CharType;                // SetpointCharType
    int Posture;                 // SetpointPosture
    unsigned char ZoneScript;   // as in SetpointProperties
    char const* StartScript;
};

// The place of a ship, from a [PlayerShipPlacement] or [ForSaleShipPlacement] block.
struct COMMON_API ShipPlaceInfo
{
    ShipPlaceInfo();
    ~ShipPlaceInfo();

    ShipPlaceInfo& operator=(ShipPlaceInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Nickname;        // the name of the setpoint that "name" gives
    Csys Frame;                  // the position of that setpoint
    bool IsPlayerShip;
    bool IsForSale;
    char const* LandingScript;   // "landing_script" of a [PlayerShipPlacement]
    char const* LaunchingScript; // "launching_script" of a [PlayerShipPlacement]
};

// The values of the "behavior" key of a [Hotspot]. The client's NavBar uses them as well.
enum HotspotBehavior : int
{
    HOTSPOT_EXIT_DOOR = 1,
    HOTSPOT_NEWS_VENDOR = 2,
    HOTSPOT_MISSION_VENDOR = 3,
    HOTSPOT_LAUNCH = 4,
    HOTSPOT_START_DEALER = 5,
    HOTSPOT_FRONT_DESK = 6,
    HOTSPOT_START_SHIP_DEALER = 7,
    HOTSPOT_START_EQUIP_DEALER = 8,
    HOTSPOT_MOVE_RIGHT = 9,
    HOTSPOT_MOVE_LEFT = 0xa,
    HOTSPOT_VIRTUAL_ROOM = 0xb,
    HOTSPOT_REPAIR = 0xc,
};

// A [Hotspot] of a room.
struct COMMON_API RoomButtonInfo
{
    RoomButtonInfo();
    ~RoomButtonInfo();

    RoomButtonInfo& operator=(RoomButtonInfo const& other) = delete;

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* Name;
    char const* RoomSwitch;         // "room_switch="
    char const* VirtualRoom;        // "virtual_room="
    char const* SetVirtualRoom;     // "set_virtual_room="
    int Behavior;                   // "behavior=", HotspotBehavior, -1 for an unknown text
    unsigned int StateRead;         // "state_read=" bitmask
    char const* StateTransition[4]; // "state_transition=", up to 4 entries
};

// A light of the set script.
struct COMMON_API RoomLightInfo
{
    RoomLightInfo();
    ~RoomLightInfo();

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    Csys Frame;
    // Relative to Frame.
    Vector Direction;
    // Not set by the constructor and Clear().
    D3DLight8 D3d;
    // The light group of the Thorn entity.
    unsigned char Type;
};

// A compound of the set script: a prop or the room itself.
struct COMMON_API RoomPropInfo
{
    RoomPropInfo();
    // A copy shares the strings, which the destructor frees.
    ~RoomPropInfo();

    void Clear();  // retail: clear
    void Destroy();  // retail: destroy

    char const* TemplateName;       // the archetype nickname in the petal database
    char const* Name;
    PetalCategory Category;     // the "category" user property
    Csys Frame;
    bool LitAmbient;
    bool LitDynamic;
    bool Fog;                  // false with a "nofog" user property
    bool RoomMain;             // a "hardpoint" user property or PETAL_CATEGORY_ROOM
    unsigned char LightGroup;
    unsigned char Layer;        // the entity's sort group
    unsigned RenderType;        // from ThornGetRenderType
    char const* Loadout;        // the "loadout" user property or ""
    unsigned PriorityID;        // CreateID of the "priority" user property, 0 without one
    bool RunningLights;        // "running_lights" user property
};

// The hardpoint of an engine's exhaust.
struct COMMON_API ExhaustNozzleInfo
{
    ExhaustNozzleInfo();

    bool GetHardpointOffsetNS(Transform& out) const;  // retail: GetHardpointOffset_NS

    unsigned short SubObjID;     // SUBOBJ_ID_NONE without a hardpoint
    int Index;                   // N of "HpEngine0<N>"
    long ParentInstance;         // the instance that has the hardpoint
    Transform Offset;            // the hardpoint's position in that instance
};

class RoomData;

// Set by the kind of the INI block, 0 after Clear().
enum FlashLightMode
{
    FLASH_LIGHT_MODE_SET = 1,     // the light frames are used as they are
    FLASH_LIGHT_MODE_LINE = 2,    // m_NumLineLights frames between the first two light frames
};
// The lights of one [FlashlightSet] or [FlashlightLine] block.
struct COMMON_API FlashLightSetInfo
{
public:
    // The number of hardpoint and setpoint lines that a block can have.
    enum : int { LIGHT_SLOTS = 64 };

    FlashLightSetInfo();
    ~FlashLightSetInfo();

    void Clear();  // retail: clear
    // Frees the strings, then runs Clear().
    void Destroy();  // retail: destroy
    void Unfixup();  // retail: unfixup

    // Finds the frames of the hardpoints and setpoints and fills m_FinalFrames from them.
    // retail: fixup
    void Fixup(CHardpointSummary const* hpSum, RoomData const* room);

private:
    void AddLightCsys(Csys const& lightFrame);  // retail: add_light_csys

public:
    // acceptNumLights: "numlights" is a key of [FlashlightLine] only.
    void ReadFlashLightKeys(INIReader& reader, bool acceptNumLights);

    Vector const* GetColor() const { return &m_Color; }
    float GetScale() const { return m_Scale; }
    float GetGap() const { return m_Gap; }
    float GetBlink() const { return m_Blink; }
    float GetEndPause() const { return m_EndPause; }
    void SetMode(long value) { m_Mode = value; }
    long GetCursor() const { return m_Cursor; }
    Csys const* GetFinalFrames() const { return m_FinalFrames; }

private:
    // The keys color (or icolor, 0 to 255), scale, gap, blink and endpause.
    Vector m_Color;
    float m_Scale;
    float m_Gap;
    float m_Blink;
    float m_EndPause;
    // FlashLightMode.
    long  m_Mode;

    // The hardpoint or the setpoint of each light. Owned.
    char const* m_HardpointNames[LIGHT_SLOTS];
    char const* m_SetpointNames[LIGHT_SLOTS];

    // The frame of each hardpoint or setpoint.
    Csys m_LightFrames[LIGHT_SLOTS];

    long m_NumLights;      // the number of used slots
    // "numlights".
    long m_NumLineLights;
    long m_Cursor;         // the number of used entries in m_FinalFrames

    // The frames of the lights that the client draws.
    Csys m_FinalFrames[LIGHT_SLOTS];
    struct LayoutCheck;
};

struct FlashLightSetInfo::LayoutCheck
{
    static_assert(offsetof(FlashLightSetInfo, m_Mode) == 0x1C, "FlashLightSetInfo Mode at +0x1C");
    static_assert(offsetof(FlashLightSetInfo, m_HardpointNames) == 0x20, "FlashLightSetInfo HardpointNames at +0x20");
    static_assert(offsetof(FlashLightSetInfo, m_SetpointNames) == 0x120, "FlashLightSetInfo SetpointNames at +0x120");
    static_assert(offsetof(FlashLightSetInfo, m_LightFrames) == 0x220, "FlashLightSetInfo LightFrames at +0x220");
    static_assert(offsetof(FlashLightSetInfo, m_NumLights) == 0xE20, "FlashLightSetInfo NumLights at +0xE20");
    static_assert(offsetof(FlashLightSetInfo, m_Cursor) == 0xE28, "FlashLightSetInfo Cursor at +0xE28");
    static_assert(offsetof(FlashLightSetInfo, m_FinalFrames) == 0xE2C, "FlashLightSetInfo FinalFrames at +0xE2C");
};
static_assert(sizeof(FlashLightSetInfo) == 0x1A2C, "FlashLightSetInfo sizeof 0x1A2C");

// One room of a base. It owns the records in the vectors: Destroy() deletes them, Clear() only
// empties the vectors.
class COMMON_API RoomData
{
public:
    RoomData();
    ~RoomData();

    // Reads the file once. A failed read is not repeated.
    void Load();  // retail: load
    // newRoomID is the id of "%X_%s" with the base id and the nickname.
    // retail: init
    void Init(unsigned newBaseID, unsigned newRoomID, char const* newNickname, char const* newFile);
    void Clear();  // retail: clear
    void Destroy();  // retail: destroy
    void Fixup(long instance);  // retail: fixup
    void Unfixup();  // retail: unfixup

    // The last record with the name wins. The generic functions compare only the part between the
    // first and the last "/".
    // retail: find_camera
    RoomCameraInfo const* FindCamera(char const* name, char const* scriptName) const;
    // retail: find_camera_generic
    RoomCameraInfo const* FindCameraGeneric(char const* pattern, char const* scriptName) const;
    // retail: find_setpoint
    SetpointInfo const* FindSetpoint(char const* name, char const* scriptName) const;
    // retail: find_setpoint_generic
    SetpointInfo const* FindSetpointGeneric(char const* pattern, char const* scriptName) const;

    // Reads the file again and calls callback for each [CharacterPlacement] block.
    // retail: enumerate_CharacterPlacement_ini
    void EnumerateCharacterPlacementINI(void(__cdecl* callback)(int, INIReader*, void*),
                                          void* context) const;

    RoomCameraInfo const* GetCameraInfo() const;  // retail: get_camera_info

private:
    void ReadFromINI(char const* relPath);  // retail: read_from_ini
    void ReadSetScript(char const* relPath);  // retail: read_set_script
    void ReadAmbientScript(INIReader* reader);  // retail: read_ambient_script
    void ReadRoomInfoBlock(INIReader* reader);  // retail: read_RoomInfo_block
    void ReadCameraBlock(INIReader* reader);  // retail: read_Camera_block
    void ReadSoundBlock(INIReader* reader);  // retail: read_Sound_block
    void ReadCharacterPlacementBlock(INIReader* reader);  // retail: read_CharacterPlacement_block
    void ReadPlayerShipPlacementBlock(INIReader* reader);  // retail: read_PlayerShipPlacement_block
    // retail: read_ForSaleShipPlacement_block
    void ReadForSaleShipPlacementBlock(INIReader* reader);
    void ReadHotspotBlock(INIReader* reader);  // retail: read_Hotspot_block
    void ReadFlashLightSetBlock(INIReader* reader);  // retail: read_FlashLightSet_block
    void ReadFlashLightLineBlock(INIReader* reader);  // retail: read_FlashLightLine_block

    // retail: add_set_script_light
    void AddSetScriptLight(Csys const& frame, ThornLightProperties const* props, unsigned char type);
    // retail: add_set_script_Prop
    void AddSetScriptProp(char const* templateObject, char const* name, PetalCategory category,
                             Csys const& frame, bool litAmbient, bool litDynamic, bool fog,
                             bool roomMain, unsigned char lightGroup, signed char layer,
                             unsigned long renderType, char const* loadout,
                             unsigned long priorityID, bool runningLights);
    // retail: add_set_script_Camera
    void AddSetScriptCamera(Csys const& frame, char const* name, ThornCameraProperties const* props);
    // retail: add_set_script_Setpoint
    void AddSetScriptSetpoint(Csys const& frame, char const* name);

    void SetupCamera();  // retail: setup_Camera
    void UnsetupCamera();  // retail: unsetup_Camera

    CharPlaceInfo* FindCharacterPlacement(char const* name);  // retail: find_CharacterPlacement
    // retail: apply_setpoint
    SetpointInfo const* ApplySetpoint(char const* name, char** outName, Csys* outFrame,
                                       char const* scriptName);
    // retail: make_setpoint_name_generic
    static void __cdecl MakeSetpointNameGeneric(char const* name, char* outGeneric);

    // retail: fixup_FlashLight_list
    void FixupFlashLightList(CHardpointSummary const* hpSum);
    void UnfixupFlashLightList();  // retail: unfixup_FlashLight_list

public:

    unsigned BaseID;
    unsigned RoomID;
    // Set by Init and Load only, not by the constructor and Clear().
    bool Loaded;
    char* Nickname;                     // owned
    char* FilePath;                         // owned
    // The "animation" names, which loop, and the "animation_oneshot" names.
    enum : int { ANIMATION_SLOTS = 0x20 };
    char* Animations[ANIMATION_SLOTS];
    bool AnimationLoop[ANIMATION_SLOTS];
    int AnimationCount;
    char* GoodscartScript;              // "goodscart_script"; owned
    unsigned GoodscartPriorityID;       // CreateID of the second value, 0 without one
    IDString Music;                    // [Sound] music = id [, oneshot]
    IDString Ambient;                  // [Sound] ambient = id [, oneshot]
    bool MusicLoop;                    // false with "oneshot"
    bool AmbientLoop;                  // false with "oneshot"
    // The ambient light of the set script, 0 to 1.
    Vector AmbientColor;
    bool ShadowLight;                  // the set script has a light named "LtShadowSource"
    // The light "LtGlareSource" of the set script. A directional light sets GlareLightDirection, in
    // world space; any other light sets GlareLightPosition.
    bool GlareLight;
    bool GlareLightWorldSpaceDir;
    Vector GlareLightPosition;
    Vector GlareLightDirection;
    Vector GlareLightColor;
    // Owned.
    std::vector<RoomCameraInfo*> Cameras;
    std::vector<RoomLightInfo*> Lights;             // only the lights that are on
    std::vector<RoomPropInfo*> Props;
    std::vector<SetpointInfo*> Setpoints;           // the markers and cameras of the set script
    std::vector<CharPlaceInfo*> CharacterPlacements; // one for each valid setpoint
    // The [PlayerShipPlacement] and [ForSaleShipPlacement] blocks in the order of the file.
    std::vector<ShipPlaceInfo*> ShipPlacements;
    std::vector<RoomButtonInfo*> Hotspots;
    std::vector<FlashLightSetInfo*> FlashLightSets;
    std::vector<AmbientScriptInfo*> AmbientScripts; // the "scene" lines
    char* CameraName;                   // [Camera] name; owned
    RoomCameraInfo Camera;              // the camera with that name, set by SetupCamera
};
