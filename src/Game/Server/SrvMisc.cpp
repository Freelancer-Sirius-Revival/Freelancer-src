// SpaceObj_BuildTransportLoadout: the cargo of transports.
//
// Retail: Server.dll, Server\SrvMisc.cpp.

#include "Server/Pub.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Common/Archetype.h"
#include "Common/Object.h"
#include "Server/Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Space/SrvGameObject.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <new>
#include <vector>

// Constants local to this file.
namespace
{
    constexpr int MAX_POD_CARGO_TYPES = 2;
} // namespace

namespace pub
{
namespace SpaceObj
{

// A ship with cargo pod hardpoints takes only the first two goods and spreads each over all these
// hardpoints; the last one takes the rest. A good without pod_appearance ends it. A ship without
// them takes all goods into its hold.
// Retail: 0x06d5f990
void SpaceObj_BuildTransportLoadout(const Archetype::CShipArchetype* arch,
                                           SubObjectID::EquipIDMaker* idMaker,
                                           const COwnerList<CargoDesc>* cargo,
                                           EquipDescVector* out)
{
    // hp_cargo_pod is the only hardpoint type of ships that the code knows by name.
    static const unsigned CARGO_POD_ID = CreateID("hp_cargo_pod");
    std::vector<CacheString> podHardpoints;
    for (const Archetype::LegalHardpoint& hardpoint : arch->LegalHardpoints)
    {
        if (hardpoint.TypeIDs.count(CARGO_POD_ID) != 0)
            podHardpoints.push_back(hardpoint.Name);
    }
    if (!podHardpoints.empty())
    {
        const int hardpointCount = (int)podHardpoints.size();
        int cargoIndex = 0;
        for (const MetaNode<CargoDesc>* node = cargo->GetHead(); node != nullptr;
             node = node->Next)
        {
            const CargoDesc* const desc = node->Data;
            const CGoodInfo* const good = GoodList::FindByID(desc->GoodID);
            const unsigned int archID = good->ArchID;
            const Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(archID);
            const Archetype::CCargoPodArchetype* const pod = equipment->GetPodAppearance();
            if (pod == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Equipment(%s) has no pod_appearance.  Transport loadout aborted.",
                      __FILE__, __LINE__,
                      equipment->Nickname.GetLogString());
                return;
            }
            const int unitsPerHardpoint = (int)(
                (double)desc->Count / (double)hardpointCount);
            int remainingUnits = (int)desc->Count;
            for (std::vector<CacheString>::const_iterator hardpoint = podHardpoints.begin();
                 hardpoint != podHardpoints.end(); ++hardpoint)
            {
                EquipDesc podItem;
                podItem.SetID(idMaker->CreateEquipID());
                podItem.SetArchID(pod->Nickname.ID);
                podItem.SetHardpoint(*hardpoint);
                podItem.SetEquipped(true);
                out->Add(podItem);

                EquipDesc cargoItem;
                cargoItem.SetID(idMaker->CreateEquipID());
                cargoItem.SetArchID(archID);
                cargoItem.SetHardpoint(*hardpoint);
                cargoItem.SetCount(unitsPerHardpoint);
                out->Add(cargoItem);
                remainingUnits -= unitsPerHardpoint;
            }
            out->Back().SetCount(remainingUnits + unitsPerHardpoint);
            if (++cargoIndex > MAX_POD_CARGO_TYPES - 1)
                return;
        }
        return;
    }

    for (const MetaNode<CargoDesc>* node = cargo->GetHead(); node != nullptr; node = node->Next)
    {
        const CargoDesc* const desc = node->Data;
        EquipDesc cargoItem;
        cargoItem.SetID(idMaker->CreateEquipID());
        cargoItem.SetArchID(Good2Arch(desc->GoodID));
        cargoItem.SetCount((int)desc->Count);
        out->Add(cargoItem);
    }
}

} // namespace SpaceObj
} // namespace pub
