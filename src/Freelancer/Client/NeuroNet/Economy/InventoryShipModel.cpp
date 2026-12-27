// The ship of an inventory window with its loadout, and the resale values of ships and loadouts.
//
// Retail: freelancer.exe (the source file name is not known).

#include "InventoryShipModel.h"
#include "Resources/StringIDs.h"

#include "NNInventory.h"
#include "BaseMarket.h"
#include "Core/Player.h"
#include "Common/Fonts/IDsStrings.h"
#include "GameFlow/LocationController.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Interface/UISounds.h"
#include "NeuroNet/NNMessaging.h"
#include "Space/HUD/HUDTargetBase.h"
#include "Space/PlayerBehavior.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/GoodList.h"
#include "Common/Hardpoint.h"
#include "Common/INIReader.h"
#include "Common/ResaleFractions.h"
#include "Common/Ship.h"

#include <string.h>
#include <wchar.h>

#include <algorithm>
#include <vector>

// Retail: 0x004c6140
InventoryShipModel::InventoryShipModel()
    : ShipView(nullptr)
    , ShipArchID(NO_ARCHETYPE_ID)
    , Loadout()
    , FitView(false)
{
    InfoText = nullptr;

    Clear();
}

// Retail: 0x004c6200
InventoryShipModel::~InventoryShipModel()
{
}

// Retail: 0x004c6250
void InventoryShipModel::Clear()
{
    Loadout.Clear();
    if (ShipView != nullptr)
    {
        ShipView->ClearSelection(false);
        ShipView->SelectInstance(-1, false);
    }
}

// Retail: 0x004c62b0
void InventoryShipModel::LoadShip(const EquipDescList* source, bool newDPConnect)
{
    if (ShipView != nullptr)
        ShipView->Reset();
    if (ShipArchID == NO_ARCHETYPE_ID)
        return;
    const Archetype::CShipArchetype* const shipArch = Archetype::GetShip(ShipArchID);
    if (shipArch == nullptr)
        return;

    Clear();

    if (ShipView != nullptr)
    {
        ShipView->LoadShip(&shipArch->Nickname, !FitView, newDPConnect);
        ShipView->LoadEquipment(source);
    }

    SortFrom(source);

    for (EquipDesc& item : Loadout)
    {
        if (GoodList::FindByArchetype(item.ArchID) != nullptr)
            item.SetOwner((int)reinterpret_cast<intptr_t>(this));
    }
}

// Retail: 0x004c63e0
void InventoryShipModel::GetCargoCapacityAndUsed(float* outCapacity, float* outUsed) const
{
    *outCapacity = 0.0f;
    *outUsed = 0.0f;
    const Archetype::CShipArchetype* const ship =
        ShipArchID != NO_ARCHETYPE_ID ? Archetype::GetShip(ShipArchID) : nullptr;
    if (ship == nullptr)
        return;
    *outCapacity = ship->HoldSize;
    *outUsed = Loadout.GetCargoSpaceOccupied();
}

// Retail: 0x004c6430
bool InventoryShipModel::RemoveItem(const EquipDesc* desc, int count)
{
    // 0 takes the whole stack.
    unsigned take = (unsigned)count;
    if (take == 0)
        take = (unsigned)desc->Count;

    std::list<EquipDesc>::iterator found = Loadout.begin();
    for (; found != Loadout.end(); ++found)
    {
        if (&*found == desc)
            break;
    }
    if (found == Loadout.end())
        return false;

    EquipDesc& item = *found;
    const unsigned have = (unsigned)item.Count;
    if (take >= have)
        Loadout.Erase(found);
    else
        item.SetCount((int)(have - take));

    if (ShipView != nullptr)
        ShipView->LoadEquipment(&Loadout);
    return true;
}

// desc gets its count back, but is no longer mounted.
// Retail: 0x004c64b0
bool InventoryShipModel::AddItem(EquipDesc* desc, int count, bool playSound)
{
    if (desc == nullptr)
        return false;
    int add = count;
    if (add == 0)
        add = desc->Count;
    const int saved = desc->Count;
    desc->SetCount(add);
    desc->SetEquipped(false);
    Loadout.AddEquipmentItem(*desc, ArchIsCombinable(desc->ArchID));
    if (playSound)
        PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
    desc->SetCount(saved);
    return true;
}

// A count of 0 counts as one. Both volumes are cut to whole units.
bool InventoryShipModel::HasRoomFor(const EquipDesc& desc, int count) const
{
    float volume = 0.0f;
    if (desc.ArchID != NO_ARCHETYPE_ID)
    {
        const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(desc.ArchID);
        if (arch != nullptr)
            volume = arch->Volume;
    }
    const int units = count < 1 ? 1 : count;
    const unsigned need = (unsigned)(int)((double)units * volume);
    float capacity = 0.0f;
    double used = 0.0;
    const Archetype::CShipArchetype* const ship =
        ShipArchID != NO_ARCHETYPE_ID ? Archetype::GetShip(ShipArchID) : nullptr;
    if (ship != nullptr)
    {
        capacity = ship->HoldSize;
        used = Loadout.GetCargoSpaceOccupied();
    }
    const unsigned free = (unsigned)(int)(capacity - used);
    return need <= free;
}

namespace
{
    // desc gets its count back.
    void RefuseMount(EquipDesc* desc, int savedCount, bool playSound)
    {
        desc->SetCount(savedCount);
        if (playSound)
            NNVoiceEnqueue(NN_VOICE_INSUFFICIENT_CARGO_SPACE_ID, false);
    }
} // namespace

// Only cargo must fit in the hold. On success desc also keeps the new hardpoint.
// Retail: 0x004c6530
bool InventoryShipModel::MountItem(EquipDesc* desc, const CacheString* hardpoint, int count,
                                    bool playSound)
{
    if (desc == nullptr || ShipView == nullptr)
        return false;

    int mount = count;
    if (mount == 0)
        mount = desc->Count;
    const bool hasRoom = HasRoomFor(*desc, mount);

    const int saved = desc->Count;
    desc->SetCount(mount);

    if (hardpoint->Value == EquipDesc::CARGO_BAY_HP_NAME.Value)
    {
        if (!hasRoom)
        {
            RefuseMount(desc, saved, playSound);
            return false;
        }
        desc->MakeInternal();
        desc->SetEquipped(false);
    }
    else
    {
        // A missing hardpoint has the same voice message as a full hold.
        CHardpointSummary summary;
        summary.AnalyzeInstance(ShipView->GetInstance());
        if (summary.FindName(hardpoint->Value) == -1)
        {
            RefuseMount(desc, saved, playSound);
            return false;
        }
        desc->SetHardpoint(*hardpoint);
        desc->SetEquipped(true);
    }

    Loadout.AddEquipmentItem(*desc, ArchIsCombinable(desc->ArchID));
    if (playSound)
    {
        if (desc->IsInternal())
            PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
        else
            PlayMountSound(desc->ArchID);
    }

    ShipView->LoadEquipment(&Loadout);
    desc->SetCount(saved);
    return true;
}

// Retail: 0x004c6860
void InventoryShipModel::PlayMountSound(GameArchetypeID archID)
{
    const Archetype::CEquipmentArchetype* const arch = Archetype::GetEquipment(archID);
    if (arch == nullptr)
        return;
    switch (arch->GetClassType())
    {
    case Archetype::A_CLASS_EQUIPMENT:
    case Archetype::A_CLASS_COMMODITY:
    case Archetype::A_CLASS_SCANNER:
    case Archetype::A_CLASS_LIGHT:
    case Archetype::A_CLASS_TRACTOR:
    case Archetype::A_CLASS_REPAIR_DROID:
    case Archetype::A_CLASS_CLOAKING_DEVICE:
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT05);
        break;
    case Archetype::A_CLASS_POWER:
    case Archetype::A_CLASS_SHIELD:
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT04);
        break;
    case Archetype::A_CLASS_ENGINE:
    case Archetype::A_CLASS_THRUSTER:
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT02);
        break;
    case Archetype::A_CLASS_GUN:
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
    case Archetype::A_CLASS_COUNTER_MEASURE:
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT01);
        break;
    case Archetype::A_CLASS_MINE_DROPPER:
    case Archetype::A_CLASS_PROJECTILE:
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
        PlayOrRewindUISoundSlot(UI_SOUND_EQUIP_MOUNT03);
        break;
    default:
        break;
    }
}

// Retail: 0x004c6910
void InventoryShipModel::SetItemHardpoint(EquipDesc* desc, const char* hardpoint)
{
    if (desc == nullptr || ShipView == nullptr)
        return;
    // Mounted items of older savegames can have no hardpoint name.
    if (desc->Hardpoint.Value != nullptr && _stricmp(desc->Hardpoint.Value, hardpoint) == 0)
        return;
    CacheString newHardpoint;
    newHardpoint.Value = StringAlloc(hardpoint, false);
    desc->SetHardpoint(newHardpoint);
    // Compares the pointers: only EquipDesc's own cargo bay name does not set the item as mounted.
    if (hardpoint != EquipDesc::CARGO_BAY_HP_NAME.Value)
        desc->SetEquipped(true);
    ShipView->LoadEquipment(&Loadout);
    if (desc->IsInternal())
    {
        PlayOrRewindUISoundSlot(UI_SOUND_LOAD_CARGO);
        return;
    }
    PlayMountSound(desc->ArchID);
}

// Retail: 0x004c6a50
bool InventoryShipModel::ShowItem(const EquipDesc* item, bool flag)
{
    if (ShipView == nullptr)
        return false;
    if (item == nullptr)
    {
        ShipView->ClearSelection(false);
        ShipView->SelectInstance(-1, false);
        return true;
    }

    if (item->IsInternal())
    {
        ShipView->ClearSelection(flag);
        ShipView->SelectInstance(-1, false);
        return true;
    }

    ShipView->ClearSelection(flag);
    ShipView->SelectInstance(ShipView->GetInstanceOnHardpoint(item->Hardpoint.Value), true);
    return true;
}

namespace
{
    struct InventorySortRecord
    {
        const EquipDesc* Desc;
        Archetype::CEquipmentArchetype* Arch;
        bool Usable;
        bool Named;
        wchar_t Name[0x40];
    };

    // Named items come last, sorted by name. The others are sorted by usable, mission item, class and
    // archetype id.
    bool IsListedBefore(const InventorySortRecord& a, const InventorySortRecord& b)
    {
        if (a.Named != b.Named)
            return b.Named;
        if (a.Named)
            return _wcsicmp(a.Name, b.Name) < 0;
        if (a.Usable != b.Usable)
            return a.Usable;
        if (a.Desc->Mission != b.Desc->Mission)
            return a.Desc->Mission;

        const int classA = a.Arch != nullptr ? (int)a.Arch->GetClassType() : 0;
        const int classB = b.Arch != nullptr ? (int)b.Arch->GetClassType() : 0;
        if (classA != classB)
            return classA < classB;
        return a.Desc->ArchID < b.Desc->ArchID;
    }

    void SetSortName(InventorySortRecord& record)
    {
        record.Named = true;
        GetIDsStringWWithRawFallback((unsigned)record.Arch->IDsName, record.Name,
                                     (int)_countof(record.Name));
    }
} // namespace

// Retail: 0x004c6b80
void InventoryShipModel::SortFrom(const EquipDescList* source)
{
    Loadout.Clear();

    const int count = (int)source->Count();
    std::vector<InventorySortRecord> records((size_t)(count < 0 ? 0 : count));
    std::list<EquipDesc>::const_iterator sourceIt = source->begin();
    for (int index = 0; index < count; ++index, ++sourceIt)
    {
        const EquipDesc& item = *sourceIt;
        InventorySortRecord& record = records[(size_t)index];
        const CGoodInfo* const good = GoodList::FindByArchetype(item.ArchID);
        record.Desc = &item;
        record.Arch = Archetype::GetEquipment(item.ArchID);
        record.Usable = true;
        record.Named = false;
        const NNItemFilter filter = NNItemFilterMode(item.ArchID);

        if (good != nullptr && ShipView != nullptr)
        {
            if (NNItemNeedsHardpoint(item.ArchID))
            {
                if (ShipView->FindHardpointForGood(good->ID, true) == nullptr)
                    record.Usable = false;
            }
            else if (filter == NN_FILTER_AMMO)
            {
                record.Usable = NNListHasLauncherFor(source, item.ArchID);
            }
        }

        if (ShipView != nullptr && filter == NN_FILTER_COMMODITY && record.Arch != nullptr && !item.Mission)
            SetSortName(record);
    }

    std::stable_sort(records.begin(), records.end(), IsListedBefore);

    for (const InventorySortRecord& record : records)
        Loadout.Add(*record.Desc);
}

namespace
{
    struct InventoryPageRecord
    {
        std::list<EquipDesc>::const_iterator Item;
        NNItemFilter Filter;
        InventorySortRecord Sort;
    };

    bool HasHardpointFor(const Archetype::CShipArchetype& ship, const CHardpointSummary& hardpoints,
                         const Archetype::CEquipmentArchetype& equipment)
    {
        for (const Archetype::LegalHardpoint& hardpoint : ship.LegalHardpoints)
        {
            if (hardpoints.FindName(hardpoint.Name.Value) != NO_HARDPOINT &&
                ship.CanMount(equipment, hardpoint.Name.Value))
                return true;
        }
        return false;
    }
} // namespace

void NNSortByInventoryPage(EquipDescList& items)
{
    // Null after the ship has exploded. All items count as usable then.
    const CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
    CHardpointSummary hardpoints;
    if (ship != nullptr)
        hardpoints.AnalyzeInstance(ship->GetIndex());

    std::vector<InventoryPageRecord> records;
    records.reserve(items.Count());
    for (std::list<EquipDesc>::const_iterator it = items.begin(); it != items.end(); ++it)
    {
        // The credits are not moved, so they stay in front.
        if (it->ArchID == NO_ARCHETYPE_ID)
            continue;

        InventoryPageRecord record;
        record.Item = it;
        record.Filter = NNItemFilterMode(it->ArchID);
        record.Sort.Desc = &*it;
        record.Sort.Arch = Archetype::GetEquipment(it->ArchID);
        record.Sort.Usable = true;
        record.Sort.Named = false;

        // Items in the offer still belong to the loadout of the player.
        if (NNItemNeedsHardpoint(it->ArchID))
        {
            if (ship != nullptr)
                record.Sort.Usable = HasHardpointFor(*ship->Shiparch(), hardpoints, *record.Sort.Arch);
        }
        else if (record.Filter == NN_FILTER_AMMO)
        {
            record.Sort.Usable = NNListHasLauncherFor(&GetPlayerEquipDescList(), it->ArchID);
        }

        if (record.Filter == NN_FILTER_COMMODITY && !it->Mission)
            SetSortName(record.Sort);
        records.push_back(record);
    }

    std::stable_sort(records.begin(), records.end(),
                     [](const InventoryPageRecord& a, const InventoryPageRecord& b)
                     {
                         if (a.Filter != b.Filter)
                             return a.Filter < b.Filter;
                         return IsListedBefore(a.Sort, b.Sort);
                     });

    for (const InventoryPageRecord& record : records)
        items.MoveToEnd(record.Item);
}

// Retail: 0x004c6e70
void InventoryShipModel::RefreshView()
{
    if (ShipView != nullptr)
        ShipView->LoadEquipment(&Loadout);
}

namespace
{
    // Null in space.
    const ClientMarket* CurrentMarket()
    {
        const UniverseBaseID baseID = GetClientLocationCurrentBase();
        return baseID != NO_BASE_ID ? GetClientLocationBaseMarket(baseID) : nullptr;
    }
} // namespace

// With a saved loadout, only items that are also in it get the price of used equipment.
// Retail: 0x004c6f70
int NNLoadoutResaleValue(const EquipDescList* list, const InventoryShipModel* owner,
                         const EquipDescList* saved)
{
    const ClientMarket* const market = CurrentMarket();
    if (market == nullptr)
        return 0;

    int total = 0;
    const unsigned ownerTag = (unsigned)reinterpret_cast<uintptr_t>(owner);
    for (const EquipDesc& item : *list)
    {
        const CGoodInfo* const good = GoodList::FindByArchetype(item.ArchID);
        if (good == nullptr)
            continue;
        if (owner != nullptr && item.Owner != ownerTag)
            continue;

        bool held = true;
        if (saved != nullptr && saved->FindEquipmentItem(item.ID) == nullptr)
            held = false;

        if (NNItemFilterMode(item.ArchID) != NN_FILTER_COMMODITY && !good->Combinable && held)
        {
            const int unit = (int)((double)ClientMarketGetPrice(market, good->ID) *
                                       Resale::g_UsedEquipmentFraction +
                                   USED_PRICE_ROUNDING);
            total += (int)((double)item.Count * item.Health * unit);
        }
        else
        {
            total += (int)ClientMarketGetPrice(market, good->ID) * item.Count;
        }
    }
    return total;
}

// Retail: 0x004c6e90
int NNShipResaleValue(GameArchetypeID shipArchID, bool applyCondition)
{
    if (shipArchID == NO_ARCHETYPE_ID)
        return 0;
    const ClientMarket* const market = CurrentMarket();
    if (market == nullptr)
        return 0;

    const CGoodInfo* const good = GoodListGet()->FindByShipArch(shipArchID);
    if (good == nullptr)
        return 0;
    const int price = (int)ClientMarketGetPrice(market, good->ID);
    if (!applyCondition)
        return price;

    const double hullScale = GetPlayerHealthScale();
    const std::list<CollisionGroupDesc>& groups = GetPlayerCollisionGroupList();
    double mean = 0.0;
    int count = 0;
    for (const CollisionGroupDesc& group : groups)
    {
        mean += group.Health;
        ++count;
    }
    if (count > 0)
        mean /= count;
    else
        mean = 1.0;

    // Cut to whole credits twice.
    const int conditioned = (int)(price * mean * hullScale);
    return (int)((double)conditioned * Resale::g_ShipFraction);
}
