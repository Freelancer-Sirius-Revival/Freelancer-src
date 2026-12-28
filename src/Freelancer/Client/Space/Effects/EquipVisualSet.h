// The models and flash lights of the equipment on the hardpoints of a ship.

#pragma once

#include "FlashLight.h"
#include "Common/CliArch.h"
#include "Common/EquipmentArchetype.h"
#include "Common/Hardpoint.h"

#include <vector>

class EquipDescList;
struct ICamera;

namespace Archetype
{
    struct CEquipmentArchetype;
}

struct EquipVisualSet
{
    EquipVisualSet();
    ~EquipVisualSet();

    // Removes all models, lights and materials.
    void Clear();
    // index must be valid. INVALID_INSTANCE_INDEX for an empty hardpoint.
    long GetInstance(int index) const;
    // Reads the hardpoints of the ship. All are empty afterwards.
    void Populate(long rootInstance);
    // Null for an unknown archetype, logged once with the name of the hardpoint.
    static Archetype::CEquipmentArchetype* FindEquipment(GameArchetypeID archID, char const* hardpoint);
    // Puts the model of equip on a hardpoint. False when the hardpoint is taken or equip is null or
    // has no model.
    bool Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip);
    void Detach(int hpIndex);
    // Internal equipment and unknown hardpoints are left out.
    void AttachAll(EquipDescList const* list);
    // A flash light for every light in list that is always on.
    void AddFlashLights(EquipDescList const* list);
    void DrawFlashLights(ICamera* camera);
    void UpdateFlashLights(float delta);

    // The hardpoints of the ship. Empty before Populate and when the ship has no model.
    CHardpointSummary const* GetSummary() const { return &m_Summary; }
    int GetCount() const { return (int)m_Instances.size(); }

private:
    CHardpointSummary m_Summary;
    // One for every hardpoint, INVALID_INSTANCE_INDEX when it is empty.
    std::vector<long> m_Instances;

    // The materials of the models. Holds references.
    std::vector<Archetype::CliMaterialEntry*> m_MaterialEntries;
    FlashLightSet m_FlashLights;

private:
    EquipVisualSet(EquipVisualSet const&) = delete;
    EquipVisualSet& operator=(EquipVisualSet const&) = delete;
};
