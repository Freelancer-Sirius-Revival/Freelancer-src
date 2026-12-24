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
#include "Common/HardpointTypes.h"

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

struct ShipViewHPEntry
{
    int IDs = 0;                                    // string id of the name shown
    std::string Name;                               // name of the hardpoint
    int SortKey = 0;                                // HardpointDisplayOrder
    HardpointFilter Filter = HARDPOINT_FILTER_WEAPONS; // the inventory page
    int IDsInfo = 0;                                // info card of the empty hardpoint
};

// The hp type of an equipment, HP_TYPE_GUN for guns, turrets and torpedoes. 0 for an unknown one, 1
// without a hp type. Also returns the archetype in outWeapon or outShield for a weapon or a shield
// generator, null otherwise.
int ShipViewEquipmentHPClass(GameArchetypeID archID, const Archetype::CEquipmentArchetype** outWeapon,
                             const Archetype::CEquipmentArchetype** outShield);
int ShipViewEquipDescHPClass(const EquipDesc* desc, const Archetype::CEquipmentArchetype** outWeapon,
                             const Archetype::CEquipmentArchetype** outShield);

class CShipViewControl : public CWinControl  // retail: ShipViewControl
{
public:
    static constexpr const char* FACTORY_NAME = "ShipViewControl";

    CShipViewControl();
    ~CShipViewControl() override;

    void Init(const Vector* newRotSpeed, const Vector* newOffset, const Vector* newYpr,
              const Vector* newViewSize, const char* hardpoint);

    bool HitTest(const Vector* ray) override;
    void SetPosition(const Vector* newPosition) override;
    bool IsPositionInViewport(const Vector* position) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // Zooms, when [ShipPreview] zoom_speed is not 0.
    bool MouseWheelEvent(int value) override;

    // Clears the instance, the selection and the angles.
    void Reset();
    // Turns the ship with the mouse. Call it with start = true when the drag begins.
    void DragRotate(bool start);
    void SetDragYpr(const Vector* ypr);
    // Shows the equipment on the ship. Null removes it but keeps m_Equipment and the markers.
    void LoadEquipment(const EquipDescList* list);
    // Shows an engine instance and places the camera for its size. -1 releases the mesh.
    // fixedDistance uses [ShipPreview] camera_distance.
    void SetInstance(long newInstance, bool fixedDistance);
    // Looks at the instance from above.
    void PlaceCamera();
    // Loads a mesh and shows it. materialPath can be null. An empty path only asks whether
    // something is shown.
    bool LoadMesh(const char* path, const char* materialPath, bool fixedDistance,
                  bool dpConnect);
    // dpConnect: shows the damage of the player's ship.
    bool LoadShip(const IDString* shipID, bool fixedDistance, bool dpConnect);
    // -1 changes nothing.
    void SelectInstance(long newSelection, bool flag);
    // These three only clear the selected instance.
    void SelectHPClass(int hpClass, const Archetype::CEquipmentArchetype* weapon,
                       const Archetype::CEquipmentArchetype* shield, bool flag);
    void SelectEquipDesc(const EquipDesc* desc, bool flag);
    void SelectGood(TradeGoodID goodID, bool flag);
    // Null when not found.
    const char* GetHardpointOfInstance(long itemInstance) const;
    // -1 when not found or empty.
    long GetInstanceOnHardpoint(const char* name) const;
    const char* FindHardpointForEquipDesc(const EquipDesc* desc, bool firstMatch) const;
    // A hardpoint that can take the item, null for none. firstMatch also accepts an occupied one.
    const char* FindHardpointForGood(TradeGoodID goodID, bool firstMatch) const;
    // Calculates m_ScreenRect; setCamera also sets the viewport of the camera.
    void ComputeScreenRect(const Vector* position, bool setCamera);
    // How the inventory shows the hardpoint; null for one that it does not show.
    const HardpointDisplay* GetHardpointDisplay(const char* hpName) const;
    // Whether the hardpoint of the ship takes the equipment, occupied or not.
    bool CanMountOnHardpoint(GameArchetypeID archID, const char* hpName) const;
    void SetViewSize(const float* newViewSize);
    void SetRotSpeed(const Vector* newRotSpeed);
    void SetObjectYpr(const Vector* newYpr);
    void SetAttachPosition(const Vector* newPosition);
    // Lists the hardpoints of the ship that the inventory shows.
    void BuildHardpointList();
    int GetHardpointListCount() const;
    // Null outside the range.
    const ShipViewHPEntry* GetHardpointListEntry(int index) const;

    long GetInstance() const { return m_Instance; }
    long GetSelInstance() const { return m_SelInstance; }

private:
    // Nothing is mounted on the hardpoint of m_Visuals. Engines and other items without a model
    // count too, lights and effects without one do not.
    bool IsHardpointFree(int index) const;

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
    std::vector<ShipViewHPEntry> m_HPList;

private:
    // Turns by m_RotSpeed.
    void TurnShip();
    // Centres a hull without equipment that is much longer on one axis. turned holds the rotation;
    // its translation is overwritten.
    void CentreOnLongestAxis(Transform& turned);
    // The first name of names when the list has none of them.
    const char* FindFirstListed(const std::vector<const char*>& names) const;

    CShipViewControl(const CShipViewControl&) = delete;
    CShipViewControl& operator=(const CShipViewControl&) = delete;
};
