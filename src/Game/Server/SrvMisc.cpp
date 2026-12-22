// SpaceObj_BuildTransportLoadout, the loadout builder for transports that pub::SpaceObj::Create
// calls: it places cargo pods and cargo items on the ship's cargo hardpoints.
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

// With cargo-pod hardpoints only the first two cargo nodes are used: per node, each hardpoint
// gets a mounted pod plus an unmounted cargo item of Count / hardpoint-count, and the last
// element takes the remainder. A missing pod_appearance stops further additions.
// Without pod hardpoints every node becomes one internal cargo item.
// Retail: 0x06d5f990
void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                           SubObjectID::EquipIDMaker* idMaker,
                                           COwnerList<CargoDesc> const* cargo,
                                           EquipDescVector* out)
{
    std::vector<CacheString> const* const podHardpoints = arch->GetLegalHps(HP_TYPE_CARGO_POD);
    if (podHardpoints != nullptr && !podHardpoints->empty())
    {
        int const hardpointCount = (int)podHardpoints->size();
        int cargoIndex = 0;
        for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr;
             node = node->Next)
        {
            CargoDesc const* const desc = node->Data;
            CGoodInfo const* const good = GoodList::FindByID(desc->GoodID);
            unsigned int const archID = good->ArchID;
            Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(archID);
            Archetype::CCargoPodArchetype* const pod = equipment->GetPodAppearance();
            if (pod == nullptr)
            {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Equipment(%s) has no pod_appearance.  Transport loadout aborted.",
                      __FILE__, __LINE__,
                      equipment->Nickname.GetLogString());
                return;
            }
            // Divided in double and truncated; both operands fit a double exactly, so this
            // is the integer quotient.
            int const unitsPerHardpoint = (int)(
                (double)desc->Count / (double)hardpointCount);
            int remainingUnits = (int)desc->Count;
            for (std::vector<CacheString>::const_iterator hardpoint = podHardpoints->begin();
                 hardpoint != podHardpoints->end(); ++hardpoint)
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

    // No cargo-pod hardpoint: every node.
    for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr; node = node->Next)
    {
        CargoDesc const* const desc = node->Data;
        EquipDesc cargoItem;
        cargoItem.SetID(idMaker->CreateEquipID());
        cargoItem.SetArchID(Good2Arch(desc->GoodID));
        cargoItem.SetCount((int)desc->Count);
        out->Add(cargoItem);
    }
}

} // namespace SpaceObj
} // namespace pub
