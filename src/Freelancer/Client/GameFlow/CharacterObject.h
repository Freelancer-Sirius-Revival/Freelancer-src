// A person in a base: a body made of the parts of a costume, up to eight accessories, a hotspot for
// the mouse, an idle script and the script that a click starts.
//
// Retail: freelancer.exe, Client\gf\ObjectDeformable.cpp.

#pragma once

// The room creates one for every character record of the server, and a script creates one for a
// DEFORMABLE entity that no character of the room stands for.

#include "Common/Csys.h"
#include "Common/Costume.h"
#include "Hotspot.h"
#include "RoomControl.h"

#include <memory>
#include <string>

class DetailSwitchTable;
struct DeformPartDesc;
struct GFScriptSequence;
struct ICamera;

// The body of a character and the distances at which its parts change their LOD. All player
// characters (SETPOINT_CHAR_PC) share one body, which ReleaseSharedCharacterLOD releases.
struct CharacterLODSet
{
    static const int MAX_LODS_PER_PART = 16;

    void* Instance;                   // IDeformable instance
    int Counts[BODYPART_TYPE_COUNT];  // 0 for a missing part
    float SwitchDistances[BODYPART_TYPE_COUNT][MAX_LODS_PER_PART];
    DetailSwitchTable* Tables[BODYPART_TYPE_COUNT];

    // bodyParts in the order body, head, left hand, right hand. Instance is null when the body
    // cannot be loaded.
    void BuildDeformable(const Bodypart* const* bodyParts);

private:
    void ReadLODs(const Bodypart* const* bodyParts, const DeformPartDesc* entries);
};

// What a character is created from.
struct CharacterDesc
{
    CharacterDesc();
    ~CharacterDesc();

    CharacterProperties Props;
    CharPlaceInfo* Placement;      // where the character stands, or null
    int PlacementIndex;            // index in the placements of the room, -1 = none
    bool ScriptSpatial;           // for GFScriptSequence::SetApplySpatial
    Vector Pos;
    Matrix Orient;

private:
    CharacterDesc(const CharacterDesc&) = delete;
    CharacterDesc& operator=(const CharacterDesc&) = delete;
};

struct CCharacterObject;

// Follows the bounding sphere of the character.
class CCharacterHotspot : public CHotspot
{
public:
    CCharacterHotspot();
    ~CCharacterHotspot() override;

    // The rectangle is empty when the character is not in view.
    void UpdateScreenRect(const ICamera* camera);

    void SetCharacter(CCharacterObject* character) { m_Character = character; }

private:
    CCharacterObject* m_Character;
};

enum CharacterScriptState : int
{
    CHARACTER_SCRIPT_OWN = 0,       // the idle script may run
    CHARACTER_SCRIPT_TAKEN_OVER = 1, // another script controls the character
    CHARACTER_SCRIPT_RELEASED = 2,  // the next Update starts the idle script again
};

// From the setpoint name of the placement: the segment in the comment.
enum CharacterRole : int
{
    CHARACTER_ROLE_NONE = 0,
    CHARACTER_ROLE_BARTENDER = 1,       // bartender
    CHARACTER_ROLE_TRADER = 2,          // trader
    CHARACTER_ROLE_SHIP_DEALER = 3,      // shipdealer
    CHARACTER_ROLE_EQUIPMENT_DEALER = 4, // equipment
};

struct CCharacterObject : CRoomObject
{
    CCharacterObject(CRoomRuntime* owner, const CharacterDesc& desc);
    ~CCharacterObject() override;

    void SetFloorHeight(float value) override;
    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() const override;
    void DrawOpaque(ICamera* camera) override;
    void OnHotspotEnter(unsigned long cookie, const int* point) override;
    void OnHotspotLeave(unsigned long cookie, const int* point) override;
    void OnHotspotClick(unsigned long cookie, const int* point) override;

    // Starts the idle script again, or creates it when there is none.
    void RestartOwnScript();
    // A script that loops at the placement. Null for an empty name or when it cannot be created.
    GFScriptSequence* CreateOwnScript(const char* scriptName, bool spatial);
    // Replaces the idle script, unless it already has this name.
    void SetOwnScript(const char* scriptName, bool spatial);
    // Only a character with a behaviour or a role reacts to the mouse.
    void UpdateHotspotEnabled();

    // Ends TakeOverForScript. With release the character forgets its idle script, otherwise the
    // next Update starts it again.
    void ResetScriptState(bool release);
    // Another script now controls the character. Without keepOwnScript the idle script is
    // destroyed.
    void TakeOverForScript(bool keepOwnScript);
    // The part named partName, or -1. The last results are cached.
    long FindPart(const char* partName);
    // The character animates its body while it has motion or aim handles. A handle of -1 is
    // ignored.
    void AddMotionHandle(int handle);
    void RemoveMotionHandle(int handle);
    void AddAimHandle(const void* handle);
    void RemoveAimHandle(const void* handle);
    // Turns a $BGCS_* name into the name of a voice message in voices.ini, by gender, base and
    // faction.
    std::string ResolveBgcsContextToken(const char* templateName) const;

    struct PartCacheEntry
    {
        std::string Name;
        long Part = -1;      // -1 = none
        bool Used = false;
    };

    static const int PART_CACHE_ENTRIES = 5;
    static const int MAX_ACCESSORIES = 8;

    const CharacterLODSet& GetLOD() const { return m_LOD; }
    const CharacterProperties& GetProps() const { return m_Props; }
    void ReplaceProps(const CharacterProperties& props);
    CharPlaceInfo* GetPlacement() const { return m_Placement; }
    int GetPlacementIndex() const { return m_PlacementIndex; }
    CharacterRole GetRole() const { return m_Role; }
    const CHardpointSummary& GetHardpoints() const { return m_Hardpoints; }
    CHardpointSummary& GetHardpoints() { return m_Hardpoints; }

private:
    CharacterLODSet m_LOD;
    CharacterProperties m_Props;         // the record of the server
    CharPlaceInfo* m_Placement;
    int m_PlacementIndex;                // -1 = none
    int m_LODIDs[BODYPART_TYPE_COUNT];  // LOD of each part in the order of the body's meshes, -1 = not drawn
    long m_AccessoryInstances[MAX_ACCESSORIES];      // -1 = none
    CHardpointSummary m_AccessoryHardpoints[MAX_ACCESSORIES];
    int m_AccessoryCount;
    std::unique_ptr<CCharacterHotspot> m_Hotspot;
    bool m_Hovered;                     // the mouse is over the hotspot
    std::wstring m_DisplayName;          // shown as tooltip
    CharacterRole m_Role;
    CHardpointSummary m_Hardpoints;       // of the body
    PartCacheEntry m_Parts[PART_CACHE_ENTRIES];
    GFScriptSequence* m_OwnScript;      // the idle script
    std::string m_OwnScriptName;         // also set when the script could not be created
    bool m_OwnScriptPlaying;            // Play was called
    CharacterScriptState m_ScriptState;
    int m_ActiveMotions;                 // motion handles that Thorn_Deformable holds
    int m_ActiveAims;                    // aim handles that Thorn_Deformable holds
    bool m_PoseDirty;                   // the next Update has to animate the body
    Vector m_LastPos;                  // at the last Update
    Matrix m_LastOrient;                 // at the last Update
    bool m_HasLastPose;
    bool m_SharedDeform;                // the body is the shared one

    // Creates the idle script and plays it, unless another script controls the character.
    void StartOwnScript(const char* scriptName, bool spatial);
    void DestroyOwnScript();
    void Load(const CharacterDesc& desc);
    void LoadAccessory(int index, const Accessory& accessory);
    void ConnectAccessory(int index, const Accessory& accessory);
    int PickLod(int part, float distance) const;
    // Chooses the LODs by the distance to camera.
    void PickLods(const ICamera* camera);

    CCharacterObject(const CCharacterObject&) = delete;
    CCharacterObject& operator=(const CCharacterObject&) = delete;
};

void ReleaseSharedCharacterLOD();

// placementIndex of a character without a placement.
constexpr int NO_CHARACTER_PLACEMENT = -1;
CCharacterObject* CreateCharacterObject(const CharacterProperties& props, CharPlaceInfo* placement,
                                        int placementIndex, CRoomRuntime* owner,
                                        bool scriptSpatial, const Csys& frame);

// Plays the behaviour behaviorKey of the room with black bars. callback runs when it stops and gets
// context.
void StartCharacterBehaviorScript(CCharacterObject* character, CRoomRuntime* room,
                                  const CharPlaceInfo* placement, unsigned behaviorKey,
                                  void(__cdecl* callback)(void* context, bool aborted), void* context);

// Nothing happens when the current room has no such setpoint.
void PlacePlayerAtSetpoint(const char* setpointName);
