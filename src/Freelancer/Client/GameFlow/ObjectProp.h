// An object in a room: a mesh of the PetalDB or of an archetype, for a ship with its loadout and
// running lights. The room creates one for each entry of its ini file, and a script for each
// COMPOUND entity.
//
// Retail: freelancer.exe, Client\Gf\ObjectProp.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "AnimScriptSet.h"
#include "Common/Csys.h"
#include "Common/PetalInterfaceDatabase.h"
#include "Common/EquipDesc.h"
#include "Space/Effects/FlashLight.h"
#include "RoomControl.h"

#include <memory>
#include <list>
#include <string>

class CHardpointSummary;

struct PropData
{
    PropData();

    std::string TemplateObject;   // nickname, or a $ name that ResolveTemplate replaces
    std::string Name;       // the room finds the prop by it
    // ROOM, EQUIPMENT_CART and PROP are records of the PetalDB, the others archetypes.
    PetalCategory Type;
    Vector Pos;
    Matrix Orient;
    std::string Loadout;    // ships only
};

class CObjectProp : public CRoomObject
{
public:
    CObjectProp(CRoomRuntime* owner, PropData const& data);
    ~CObjectProp() override;

    void Update(double deltaSeconds) override;
    InstanceIndex GetEngineInstance() const override;
    void DrawOpaque(ICamera* camera) override;
    void DrawTranslucent(ICamera* camera) override;

    unsigned long GetMainScript() const { return m_Scripts.Script; }
    char const* GetName() const { return m_Name.c_str(); }
    void SetDetached(bool value) { m_Detached = value; }

private:
    InstanceIndex m_Instance;                        // -1 = none
    PetalCategory m_Type;
    std::string m_Name;
    bool m_Detached;                                // not drawn, and its instances are not destroyed
public:
    bool RoomMain;                                // from RoomPropInfo
private:
    AnimScriptSet m_Scripts;
    std::unique_ptr<CHardpointSummary> m_Hardpoints;  // only with a loadout
    std::list<InstanceIndex> m_Attached;             // equipment of the loadout
    FlashLightSet m_Flashlights;

    void Load(PropData const& data);
    void LoadPetal(PetalInterfaceDatabase::PetalRecord const* record, char const* templateObject);
    // The id of a nickname. A name that starts with $ stands for a ship or terrain that the
    // universe entry of the current base chooses.
    GameArchetypeID ResolveTemplate(char const* templateObject);
    void LoadLoadout(char const* loadoutName);
    void AttachEquipment(EquipDesc const* item, CHardpointSummary const* summary);
};
