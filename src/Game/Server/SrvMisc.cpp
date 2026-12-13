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

namespace pub {
namespace SpaceObj {

// Appends a default EquipDesc; the caller then sets the new last element.
// AddEquipmentItem(.., false) never folds.
static void SpaceObj_AppendDefaultEquip(EquipDescVector& out) {
    EquipDesc const blank;
    out.AddEquipmentItem(blank, false);
}

// The sole caller is pub::SpaceObj::Create. Named after its own FDUMP text ("Transport
// loadout aborted").
// With cargo-pod hardpoints only the first two cargo nodes are used: per node, each hardpoint
// gets a mounted pod plus an unmounted cargo item of Count / hardpoint-count, and the last
// element takes the remainder. A missing pod_appearance stops further additions.
// Without pod hardpoints every node becomes one internal cargo item.
// Retail: 0x06d5f990
void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                           SubObjectID::EquipIDMaker* idMaker,
                                           COwnerList<CargoDesc> const* cargo,
                                           EquipDescVector* out) {
    // Reserve size + cargo node count.
    unsigned int requiredCapacity = (out->begin() == nullptr) ? 0
        : (unsigned int)(out->End - out->begin());
    for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr; node = node->Next)
        ++requiredCapacity;
    unsigned int const capacity = (out->begin() == nullptr) ? 0
        : (unsigned int)(out->Cap - out->begin());
    if (capacity < requiredCapacity) {                                          // unsigned compare
        int const allocCount = (int)requiredCapacity >= 0 ? (int)requiredCapacity : 0;
        EquipDesc* const newBuf = static_cast<EquipDesc*>(
            ::operator new((size_t)allocCount * sizeof(EquipDesc)));
        EquipDesc* dst = newBuf;
        for (EquipDesc* src = out->begin(); src != out->End; ++src, ++dst)
            new (dst) EquipDesc(*src);
        // _Destroy is a no-op: EquipDesc's destructor is trivial.
        unsigned int const oldSize = (out->begin() == nullptr) ? 0
            : (unsigned int)(out->End - out->begin());
        ::operator delete(out->begin());
        out->Cap = newBuf + requiredCapacity;
        out->End = newBuf + oldSize;
        out->Begin = newBuf;
    }

    std::vector<CacheString> const* const podHardpoints = arch->GetLegalHps(HP_TYPE_CARGO_POD);
    if (podHardpoints != nullptr && !podHardpoints->empty()) {
        int const hardpointCount = (int)podHardpoints->size();
        int cargoIndex = 0;
        for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr;
             node = node->Next) {
            CargoDesc const* const desc = node->Data;
            CGoodInfo const* const good = GoodList::FindByID(desc->GoodID);
            unsigned int const archID = good->ArchID;
            Archetype::CEquipmentArchetype* const equipment = Archetype::GetEquipment(archID);
            Archetype::CCargoPodArchetype* const pod = equipment->GetPodAppearance();
            if (pod == nullptr) {
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Equipment(%s) has no pod_appearance.  Transport loadout aborted.",
                      "E:\\FL\\Scratch\\Source\\Server\\SrvMisc.cpp", 0x3a,
                      equipment->Nickname.GetString());
                return;
            }
            // Divided in double and truncated; both operands fit a double exactly, so this
            // is the integer quotient.
            int const unitsPerHardpoint = (int)(
                (double)desc->Count / (double)hardpointCount);
            int remainingUnits = (int)desc->Count;
            for (std::vector<CacheString>::const_iterator hardpoint = podHardpoints->begin();
                 hardpoint != podHardpoints->end(); ++hardpoint) {
                SpaceObj_AppendDefaultEquip(*out);
                EquipDesc* last = out->End - 1;
                last->SetID(idMaker->CreateEquipID());
                last->SetArchID(pod->Nickname.ID);
                last->SetCount(1);
                last->SetStatus(1.0f);
                last->SetHardpoint(*hardpoint);
                last->SetEquipped(true);

                SpaceObj_AppendDefaultEquip(*out);
                last = out->End - 1;
                last->SetID(idMaker->CreateEquipID());
                last->SetArchID(archID);
                last->SetStatus(1.0f);
                last->SetHardpoint(*hardpoint);
                last->SetEquipped(false);
                last->SetCount(unitsPerHardpoint);
                remainingUnits -= unitsPerHardpoint;
            }
            (out->End - 1)->SetCount(remainingUnits + unitsPerHardpoint);
            if (++cargoIndex > 1)                                        // first two nodes only
                return;
        }
        return;
    }

    // No cargo-pod hardpoint: every node.
    for (MetaNode<CargoDesc> const* node = cargo->GetHead(); node != nullptr; node = node->Next) {
        CargoDesc const* const desc = node->Data;
        SpaceObj_AppendDefaultEquip(*out);
        EquipDesc* const last = out->End - 1;
        last->SetID(idMaker->CreateEquipID());
        last->SetArchID(Good2Arch(desc->GoodID));
        last->SetCount((int)desc->Count);
        last->SetStatus(1.0f);
        last->MakeInternal();
        last->SetEquipped(false);
    }
}

} // namespace SpaceObj
} // namespace pub
