// CharacterObject: the room object a person in a base is. A deformable body built from a
// Costume's bodyparts (DALib::g_Deform), up to eight accessory meshes on its hardpoints, a
// screen hotspot, an idle script of its own and the behaviour script a click starts.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#pragma once

// Built by the room (CreateCharacterObject) for every character record the server sends, and
// by the GameFlow script spawn for a DEFORMABLE entity no room character stands in for.

#include "Common/Csys.h"
#include "Common/Costume.h"
#include "Hotspot.h"
#include "RoomControl.h"

class DetailSwitchTable;
struct DeformPartDesc;
struct GFScriptSequence;
struct ICamera;

// The per-part LOD switch table a character body draws with. CCharacterObject keeps one; the
// "pc" characters (CharType SETPOINT_CHAR_PC) all share one instead, which
// ReleaseSharedCharacterLOD releases.
struct CharacterLODSet
{
    static const int MAX_LODS_PER_PART = 16;

    void* Instance;                   // the IDeformable instance
    int Counts[BODYPART_TYPE_COUNT];  // no levels for a missing bodypart
    float SwitchDistances[BODYPART_TYPE_COUNT][MAX_LODS_PER_PART];
    DetailSwitchTable* Tables[BODYPART_TYPE_COUNT];     // the bodypart's DetailSwitchTable

    // Build the deformable from the four bodyparts (0 body, 1 head,
    // 2 left hand, 3 right hand) and read back its LOD switch table.
    void BuildDeformable(Bodypart const* const* bodyParts);

private:
    void ReadLODs(Bodypart const* const* bodyParts, DeformPartDesc const* entries);
};

// BuildDeformable's part table is IDeformable::Create's DeformPartDesc / DeformLODDesc
// (Deformable2/IDeformable.h): sixteen LOD slots per part, whose Fraction comes back filled.

// The description CreateCharacterObject builds and CCharacterObject's ctor reads.
struct CharacterDesc
{
    // Props constructed, Placement null, PlacementIndex -1, ScriptSpatial false, Pos 0, Orient
    // identity.
    CharacterDesc();
    // Props.Destroy(), then its destructor.
    ~CharacterDesc();

    CharacterProperties Props;
    CharPlaceInfo* Placement;      // the room placement the character stands on, or null
    int PlacementIndex;            // its index in the room's placement vector, -1 = none
    bool ScriptSpatial;           // handed to the own script's sequence (SetApplySpatial)
    Vector Pos;
    Matrix Orient;

private:
    CharacterDesc(CharacterDesc const&) = delete;
    CharacterDesc& operator=(CharacterDesc const&) = delete;
};

struct CCharacterObject;

// The character's hotspot: the screen rectangle of its bounding sphere.
class CCharacterHotspot : public CHotspot
{
public:
    // CHotspot's constructor, then no character.
    CCharacterHotspot();
    // Only the CHotspot destructor.
    ~CCharacterHotspot() override;

    // The rectangle around the owner's engine instance
    // projected with radius 1.0: x - 0.6r, y - r, 1.2r wide, 2r high, each
    // floor(v + 0.5). Not projected: the rectangle is zero.
    void UpdateScreenRect(ICamera* camera);

    void SetCharacter(CCharacterObject* character) { m_Character = character; }

private:
    CCharacterObject* m_Character;
    // The original has a flag here that UpdateScreenRect sets while the sphere is not projected;
    // nothing reads it.
};

// CCharacterObject::m_ScriptState.
enum CharacterScriptState : int
{
    CHARACTER_SCRIPT_OWN = 0,       // its own idle script may run
    CHARACTER_SCRIPT_TAKEN_OVER = 1, // a sequence took the character (TakeOverForScript)
    CHARACTER_SCRIPT_RELEASED = 2,  // Update resumes the idle script
};

// CCharacterObject::m_Role, from the placement's setpoint segment (Load).
enum CharacterRole : int
{
    CHARACTER_ROLE_NONE = 0,
    CHARACTER_ROLE_BARTENDER = 1,       // "bartender"
    CHARACTER_ROLE_TRADER = 2,          // "trader"
    CHARACTER_ROLE_SHIP_DEALER = 3,      // "shipdealer"
    CHARACTER_ROLE_EQUIPMENT_DEALER = 4, // "equipment"
};

struct CCharacterObject : CRoomObject
{
    // Members built, the handles -1, then Load(desc).
    CCharacterObject(CRoomRuntime* owner, CharacterDesc const& desc);
    ~CCharacterObject() override;

    void SetFloorHeight(float value) override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() override;
    void DrawOpaque(ICamera* camera) override;
    void OnHotspotEnter(unsigned long cookie, int const* point) override;
    void OnHotspotLeave(unsigned long cookie, int const* point) override;
    void OnHotspotClick(unsigned long cookie, int const* point) override;

    // Restart the own script: a live sequence is restarted (or
    // played when it never was), else the idle script (m_Props.Script) is created and played.
    void RestartOwnScript();
    // A new GameFlow sequence playing scriptName for this character, framed by the placement;
    // null for no name, a warning to the debug log when none can be allocated.
    GFScriptSequence* CreateOwnScript(char const* scriptName, bool spatial);
    // The own script becomes scriptName (unless it already
    // is): the old one destroyed, the new one created and, while not taken over, played.
    void SetOwnScript(char const* scriptName, bool spatial);
    // The hotspot answers the mouse only with a behaviour or a
    // role.
    void UpdateHotspotEnabled();

    // NoUpdate cleared; with release m_OwnScript and m_OwnScriptPlaying are cleared and
    // m_OwnScriptName freed, otherwise m_ScriptState = CHARACTER_SCRIPT_RELEASED.
    void ResetScriptState(bool release);
    // A GameFlow script takes the character over: NoUpdate set (no more self-update); with
    // keepOwnScript clear the character's own sequence is destroyed through the script manager,
    // m_OwnScript / m_OwnScriptPlaying cleared, m_OwnScriptName freed, and m_ScriptState =
    // CHARACTER_SCRIPT_TAKEN_OVER.
    void TakeOverForScript(bool keepOwnScript);
    // The part named partName: a cached hit from m_Parts, else
    // CompoundInstanceFindFirstName on the engine instance, cached in the first unused entry
    // (entry 0 when all five are used). -1 when there is none.
    long FindPart(char const* partName);
    // ++ / -- m_ActiveMotions unless handle is -1.
    void AddMotionHandle(int handle);
    void RemoveMotionHandle(int handle);
    // ++ / -- m_ActiveAims unless handle is -1.
    void AddAimHandle(void* handle);
    void RemoveAimHandle(void* handle);
    // One of the six "$BGCS_*" context tokens rewritten into the voice-message name voices.ini
    // carries, from this character's costume gender, its room's base and its faction. Returns
    // the static buffer s_BgcsContextBuffer on every exit (valid until the next call).
    char const* ResolveBgcsContextToken(char const* templateName) const;

    // One cached part lookup (five of them in m_Parts).
    struct PartCacheEntry
    {
        PartCacheEntry();
        ~PartCacheEntry();

        char* Name;          // _strdup'd, freed with free()
        long Part;           // -1 = not resolved
        bool Used;
    };

    static const int PART_CACHE_ENTRIES = 5;
    static const int MAX_ACCESSORIES = 8;

    CharacterLODSet const& GetLOD() const { return m_LOD; }
    CharacterProperties const& GetProps() const { return m_Props; }
    // The record destroyed, then the new one copied in.
    void ReplaceProps(CharacterProperties const& props);
    CharPlaceInfo* GetPlacement() const { return m_Placement; }
    int GetPlacementIndex() const { return m_PlacementIndex; }
    CharacterRole GetRole() const { return m_Role; }
    CHardpointSummary const& GetHardpoints() const { return m_Hardpoints; }
    CHardpointSummary& GetHardpoints() { return m_Hardpoints; }

private:
    CharacterLODSet m_LOD;              // m_LOD.Instance is the IDeformable instance
    CharacterProperties m_Props;         // the server's record
    CharPlaceInfo* m_Placement;
    int m_PlacementIndex;                // -1 = not on a room placement
    int m_LODIDs[BODYPART_TYPE_COUNT];  // packed in mesh order, -1 = none
    long m_AccessoryInstances[MAX_ACCESSORIES];      // -1 = none
    CHardpointSummary m_AccessoryHardpoints[MAX_ACCESSORIES];
    int m_AccessoryCount;
    CCharacterHotspot* m_Hotspot;
    bool m_Hovered;                     // the mouse is over the hotspot (name tooltip)
    wchar_t* m_DisplayName;              // m_Props.NameIDs as ids, or m_Props.NameWide
    CharacterRole m_Role;
    CHardpointSummary m_Hardpoints;       // the body's hardpoints
    PartCacheEntry m_Parts[PART_CACHE_ENTRIES];
    GFScriptSequence* m_OwnScript;      // the idle script (CreateOwnScript)
    char* m_OwnScriptName;               // malloc'd
    bool m_OwnScriptPlaying;            // Play ran on m_OwnScript
    CharacterScriptState m_ScriptState;
    int m_ActiveMotions;                 // motion handles Thorn_Deformable holds
    int m_ActiveAims;                    // aim handles Thorn_Deformable holds
    bool m_PoseDirty;                   // the pose moved: the next Update walks the mixer
    Vector m_LastPos;                  // the engine instance's position last Update
    Matrix m_LastOrient;                 // and its orientation
    bool m_HasLastPose;
    bool m_SharedDeform;                // a "pc" record: the body is the shared one

    // The record, role, body, accessories, hotspot, name and
    // own script.
    void Load(CharacterDesc const& desc);
    void LoadAccessory(int index, Accessory const& accessory);
    void ConnectAccessory(int index, Accessory const& accessory);
    // m_LODIDs from the camera distance.
    void PickLods(ICamera* camera);

    CCharacterObject(CCharacterObject const&) = delete;
    CCharacterObject& operator=(CCharacterObject const&) = delete;
};

// The shared "pc" body destroyed and its table cleared.
void ReleaseSharedCharacterLOD();

// A new CCharacterObject for owner from props at placement (index
// placementIndex) and frame.
// The placementIndex of a character without a placement.
constexpr int NO_CHARACTER_PLACEMENT = -1;
CCharacterObject* CreateCharacterObject(CharacterProperties const& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        bool scriptSpatial, Csys const& frame);

// Plays the behaviour behaviorKey of room's script behaviours for character as a letterboxed
// GameFlow sequence (the behaviour's scripts, dialog texts and characters), named after
// placement; callback / callbackA go to the sequence's stop callback.
void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  CharPlaceInfo const* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void*, void*, bool),
                                  void* callbackA);

// Puts the player character of the current room at the current room's setpoint setpointName
// (stricmp over the room's setpoints): pose position and orientation on its instance, then
// SetFloorHeight with the setpoint's height.
void PlacePlayerAtSetpoint(char const* setpointName);
