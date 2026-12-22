// The models and flash lights of the equipment on the hardpoints of a ship.

#include "EquipVisualSet.h"

#include "Common/MiscUtil.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/GoodList.h"
#include "Common/Hardpoint.h"

#include <set>
#include <stdint.h>
#include <string.h>

namespace
{
    // Logged by FindEquipment.
    std::set<unsigned> s_ReportedMissingEquipment;
} // namespace

// Retail: 0x00457d60
EquipVisualSet::EquipVisualSet()
    : m_Summary(nullptr)
{
}

// Retail: 0x00457dc0
EquipVisualSet::~EquipVisualSet()
{
    Clear();
}

// Retail: 0x00457e30
void EquipVisualSet::Clear()
{
    for (Archetype::CliMaterialEntry*& entry : m_MaterialEntries)
        Archetype::ReleaseMaterialEntrySlot(&entry);
    m_MaterialEntries.clear();

    for (long const instance : m_Instances)
    {
        if (instance != INVALID_INSTANCE_INDEX)
            DALib::g_Engine->DestroyInstance(instance);
    }
    m_Instances.clear();

    m_FlashLights.Clear();

    delete m_Summary;
    m_Summary = nullptr;
}

// Retail: 0x00457f00
long EquipVisualSet::GetInstance(int index) const
{
    return m_Instances[index];
}

// Retail: 0x00457f10
void EquipVisualSet::Populate(long rootInstance)
{
    m_Summary = new CHardpointSummary();
    m_Summary->AnalyzeInstance(rootInstance);
    m_Instances.assign((size_t)m_Summary->GetCount(), INVALID_INSTANCE_INDEX);
}

Archetype::CEquipmentArchetype* EquipVisualSet::FindEquipment(unsigned archID,
                                                              char const* hardpoint)
{
    Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(archID);
    if (equip != nullptr)
        return equip;
    if (s_ReportedMissingEquipment.insert(archID).second)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Equipment 0x%08x on hardpoint %s of a ship is not an "
              "equipment archetype; it is not shown\n",
              __FILE__, __LINE__, archID, hardpoint);
    }
    return nullptr;
}

// Retail: 0x00457fe0
bool EquipVisualSet::Attach(int hpIndex, Archetype::CEquipmentArchetype const* equip)
{
    if (m_Instances[hpIndex] != INVALID_INSTANCE_INDEX)
        return false;

    if (equip == nullptr)
        return false;

    unsigned const archID = equip->Nickname.ID;
    Archetype::ICliObj* const companion = equip->Companion;

    CGoodInfo const* const good = GoodList::FindByArchetype(archID);
    if (good == nullptr)
        return false;
    if (!good->HasVisualAttachment())
        return false;

    m_Instances[hpIndex] = MiscUtilLoadEngineInstance(good->AttachmentArchetype.Value, nullptr,
                                                      Archetype::CliObjMaterialPaths(companion),
                                                      &m_MaterialEntries, nullptr);

    char const* const hpChild = good->HPChild.Value;
    if (hpChild != nullptr)
    {
        // The hardpoint HPChild of the model is connected to the ship's hardpoint.
        NameKey childKey;
        childKey.Name = hpChild;
        childKey.CRC = DACOM_CRC::GetCRC32(hpChild);
        NameKey parentKey;
        parentKey.Name = m_Summary->GetName(hpIndex);
        parentKey.CRC = DACOM_CRC::GetCRC32(parentKey.Name);
        const InstanceIndex child = m_Instances[hpIndex];
        const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
        DALib::g_Hardpoint->ConnectHardpoints(parent, &parentKey, child, &childKey);
        return true;
    }

    // A fixed joint at the place of the hardpoint. The engine copies the whole block, so all of it
    // must be set.
    EngineJointBlock joint;
    memset(&joint, 0, sizeof(joint));
    HardpointInfo const& info = m_Summary->GetInfo(hpIndex);
    joint.ChildPos = info.Position;
    joint.Orient = info.Orient;
    const InstanceIndex child = m_Instances[hpIndex];
    const InstanceIndex parent = m_Summary->GetInstance(hpIndex);
    DALib::g_Engine->CreateJoint(parent, child, &joint);
    return true;
}

// Retail: 0x00458160
void EquipVisualSet::Detach(int hpIndex)
{
    if (m_Instances[hpIndex] != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Engine->DestroyInstance(m_Instances[hpIndex]);
        m_Instances[hpIndex] = INVALID_INSTANCE_INDEX;
    }
}

// Retail: 0x004581b0
void EquipVisualSet::AttachAll(EquipDescList const* list)
{
    for (EquipDesc const& desc : *list)
    {
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.Hardpoint.Value);
        if (hpIndex == -1)
            continue;
        Attach(hpIndex, FindEquipment(desc.ArchID, desc.Hardpoint.Value));
    }
}

// Retail: 0x00458220
void EquipVisualSet::AddFlashLights(EquipDescList const* list)
{
    for (EquipDesc const& desc : *list)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(desc.ArchID);
        if (desc.IsInternal())
            continue;
        int const hpIndex = m_Summary->FindName(desc.Hardpoint.Value);
        if (hpIndex == -1)
            continue;
        // AttachAll has logged a missing archetype.
        if (equip == nullptr)
            continue;
        Archetype::ICliObj* const companion = equip->Companion;
        if (equip->GetClassType() != Archetype::A_CLASS_LIGHT)
            continue;
        if (!static_cast<Archetype::CLightArchetype const*>(static_cast<Archetype::CRootArchetype const*>(equip))
                 ->AlwaysOn)
            continue;
        m_FlashLights.Add(companion, hpIndex);
    }
}

// Retail: 0x004582b0
void EquipVisualSet::DrawFlashLights(ICamera* camera)
{
    m_FlashLights.Draw(camera);
}

// Retail: 0x004582c0
void EquipVisualSet::UpdateFlashLights(float delta)
{
    m_FlashLights.Update(m_Summary, delta);
}
