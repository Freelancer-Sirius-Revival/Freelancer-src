// CShipViewControl: the 3D preview of a ship or an item in the NeuroNet, with its own camera and
// lights and the mounted equipment.
//
// Retail: freelancer.exe, Client\Interface\ShipViewControl.cpp, class ShipViewControl.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/WinControl.h"

#include "Space/Cameras/SpaceCamera.h"

#include "Common/EquipDesc.h"
#include "Common/EquipmentArchetype.h"
#include "Common/FLIDMaker.h"

#include <stddef.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

struct CEngineLight;
struct EquipVisualSet;

namespace Archetype
{
    struct CEquipmentArchetype;
}

// Kind of a hardpoint by its hp type.
enum ShipViewHPGroup : int
{
    SHIP_VIEW_HP_WEAPONS = 0,
    SHIP_VIEW_HP_EQUIPMENT = 1, // shield generators and thrusters
    SHIP_VIEW_HP_OTHER = 2,     // cargo pods, goods, ammunition
};

struct ShipViewHPEntry
{
    int IDs = 0;      // string id of the hp type
    std::string Name; // name of the hardpoint
    int SortKey = 0;  // row of the hp type in the order of the list
    ShipViewHPGroup Group = SHIP_VIEW_HP_WEAPONS;
    int ClassValue = 0;    // ShipViewHPTypeClass of the hp type
};

// The hp type of an equipment, HP_TYPE_GUN for guns, turrets and torpedoes. 0 for an unknown one, 1
// without a hp type. Also returns the archetype in outWeapon or outShield for a weapon or a shield
// generator, null otherwise.
int ShipViewEquipmentHPClass(GameArchetypeID archID, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
int ShipViewEquipDescHPClass(EquipDesc const* desc, Archetype::CEquipmentArchetype const** outWeapon,
                             Archetype::CEquipmentArchetype const** outShield);
// Class number shown for a hp type, 0..9.
int ShipViewHPTypeClass(int hpType);
// Number of hp types with a text, and the type at an index, 0 outside the range.
int ShipViewHPTypeTableCount();
int ShipViewHPTypeTableType(int index);

class CShipViewControl : public CWinControl  // retail: ShipViewControl
{
public:
    static constexpr char const* FACTORY_NAME = "ShipViewControl";

    CShipViewControl();
    ~CShipViewControl() override;

    void Init(Vector const* newRotSpeed, Vector const* newOffset, Vector const* newYpr,
              Vector const* newViewSize, char const* hardpoint, bool showRect, bool showWire,
              ColorRGBA8 const& rectColor, ColorRGBA8 const& wireColor);

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool IsPositionInViewport(Vector const* position) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // Zooms, when [ShipPreview] zoom_speed is not 0.
    bool MouseWheelEvent(int value) override;

    // Clears the instance, the selection and the angles.
    void Reset();
    // Turns the ship with the mouse. Call it with start = true when the drag begins.
    void DragRotate(bool start);
    void SetDragYpr(Vector const* ypr);
    // Shows the equipment on the ship. Null removes it but keeps m_Equipment and the markers.
    void LoadEquipment(EquipDescList const* list);
    // Shows an engine instance and places the camera for its size. -1 releases the mesh.
    // fixedDistance uses [ShipPreview] camera_distance.
    void SetInstance(long newInstance, bool fixedDistance);
    // Looks at the instance from above.
    void PlaceCamera();
    // Loads a mesh and shows it. materialPath can be null. An empty path only asks whether
    // something is shown.
    bool LoadMesh(char const* path, char const* materialPath, bool fixedDistance,
                  bool dpConnect);
    // dpConnect: shows the damage of the player's ship.
    bool LoadShip(IDString const* shipID, bool fixedDistance, bool dpConnect);
    // -1 changes nothing.
    void SelectInstance(long newSelection, bool flag);
    // These three only clear the selected instance.
    void SelectHPClass(int hpClass, Archetype::CEquipmentArchetype const* weapon,
                       Archetype::CEquipmentArchetype const* shield, bool flag);
    void SelectEquipDesc(EquipDesc const* desc, bool flag);
    void SelectGood(TradeGoodID goodID, bool flag);
    // Null when not found.
    char const* GetHardpointOfInstance(long itemInstance) const;
    // -1 when not found or empty.
    long GetInstanceOnHardpoint(char const* name) const;
    char const* FindHardpointForEquipDesc(EquipDesc const* desc, bool firstMatch) const;
    // A hardpoint that can take the item, null for none. firstMatch also accepts an occupied one.
    char const* FindHardpointForGood(TradeGoodID goodID, bool firstMatch) const;
    // Calculates m_ScreenRect; setCamera also sets the viewport of the camera.
    void ComputeScreenRect(Vector const* position, bool setCamera);
    // Of the hp types from the last CollectHPTypes.
    bool HasHPType(int hpType) const;
    // Finds the hp types that the ship allows on the hardpoint.
    void CollectHPTypes(char const* hpName);
    bool HasHPTypeGroup(ShipViewHPGroup group) const;
    void SetViewSize(float const* newViewSize);
    void SetRotSpeed(Vector const* newRotSpeed);
    void SetObjectYpr(Vector const* newYpr);
    void SetAttachPosition(Vector const* newPosition);
    // Lists the hardpoints of the ship with their hp types.
    void BuildHardpointList();
    int GetHardpointListCount() const;
    // Null outside the range.
    ShipViewHPEntry const* GetHardpointListEntry(int index) const;

    long GetInstance() const { return m_Instance; }
    long GetSelInstance() const { return m_SelInstance; }

private:
    IDString m_ShipID;
    CClientMeshHolder m_ShipHolder;
    Matrix m_ObjectOrientation;
    Vector m_ObjectYpr;                        // yaw, pitch, roll in degrees
    CSpaceCamera m_Camera;
    unsigned char m_Ambient[4];                  // RGBA
    CEngineLight* m_Lights[8];                   // owned
    int m_LightCount;
    Vector m_ViewSize;
    Vector m_AttachPos;                        // from the hardpoint of the parent
    Vector m_ViewOffset;
    int m_ScreenRect[4];                         // left, top, right, bottom
    float m_FramingRadius;                       // the camera distance is calculated from it
    // Distance from PlaceCamera, and the change by the mouse wheel.
    float m_FramedReach;
    float m_ZoomOffset;
    Vector m_Center;                           // of the bounding box
    float m_FovY;
    long m_Instance;                             // -1 = none
    EquipDescList m_Equipment;
    std::unique_ptr<EquipVisualSet> m_Visuals;
    Vector m_RotAccum;
    Vector m_RotSpeed;
    long m_SelInstance;
    Vector m_DragYpr;
    Vector m_DragLast;                         // angles of the mouse at the last call
    std::vector<CClientMeshHolder*> m_MountHolders; // owned; a marker per hardpoint
    std::vector<int> m_HPTypes;                  // hp types of the hardpoint of the last CollectHPTypes
    std::vector<ShipViewHPEntry> m_HPList;

private:
    // Turns by m_RotSpeed.
    void TurnShip();
    // Centres a hull without equipment that is much longer on one axis. turned holds the rotation;
    // its translation is overwritten.
    void CentreOnLongestAxis(Transform& turned);
    // The first name of names when the list has none of them.
    char const* FindFirstListed(std::vector<char const*> const& names) const;
    // Row of the text for m_HPTypes, -1 for none.
    int FindCaptionRow() const;

    CShipViewControl(CShipViewControl const&) = delete;
    CShipViewControl& operator=(CShipViewControl const&) = delete;
};
