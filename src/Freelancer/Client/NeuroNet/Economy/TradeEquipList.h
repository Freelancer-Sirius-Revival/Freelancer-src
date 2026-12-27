// The item lists of the trade window: CTradeEquipList and its rows, CTradeEquipListLine.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#pragma once

#include "Interface/WinControl.h"

#include "Common/Archetype.h"
#include "Common/EquipDesc.h"

#include <memory>
#include <string>
#include <vector>

class CTradeEquipList;
class CCargoBarControl;
class CNNButtonControl;

// The entry for the credits of a trade list.
constexpr GameArchetypeID CREDITS_ARCH_ID = NO_ARCHETYPE_ID;

// The selection mark of an entry is kept in EquipDesc::Selected.
inline bool HasTradeMark(const EquipDesc* item) { return item->Selected; }
inline void SetTradeMark(EquipDesc* item, bool marked) { item->Selected = marked; }

// base and a number that no other control of the trade window has.
std::string UniqueTradeControlName(const char* base);

// The mesh, its material and the string ids of an item. The icon is used unless shopArchetype is
// set. An item without a good uses its archetype; without both the ids stay unchanged.
void GetTradeItemVisuals(const EquipDesc* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype);

// The controls belong to the parent window and are not deleted with the row.
class CTradeEquipListLine
{
public:
    explicit CTradeEquipListLine(CTradeEquipList* newOwner);
    virtual ~CTradeEquipListLine();

    void Init(CWinControl* parent, const Vector* position);
    void Hide();
    // The info card button stays hidden.
    void Show();
    void SetHighlight(bool on);
    // The row moves to the draw layer of its state: selected, hovered or neither.
    void UpdateDrawLayer();
    // newItem must stay valid while the row shows it.
    void SetItem(EquipDesc* newItem);

    bool IsInUse() const { return InUse; }

    CTradeEquipList* Owner = nullptr;
    CNNButtonControl* IconFrame = nullptr;
    CNNButtonControl* InfoFrame = nullptr;
    CNNButtonControl* InfoCard = nullptr;   // null when the list has no info card
    CWinControl* IconMesh = nullptr;
    CWinControl* ItemName = nullptr;
    CWinControl* ItemCount = nullptr;
    CCargoBarControl* HealthBar = nullptr;
    EquipDesc* Item = nullptr;
    bool InUse = false;

private:
    CTradeEquipListLine(const CTradeEquipListLine&) = delete;
    CTradeEquipListLine& operator=(const CTradeEquipListLine&) = delete;
};

// The entries are sorted as on the pages of the inventory.
// The rows and the trade window point to the entries of Items. A pointer stays valid until its
// entry is erased.
class CTradeEquipList
{
public:
    // The names are hardpoints of the parent: the first row, the scroll bar, its two arrows and the
    // two ends of the thumb.
    CTradeEquipList(CWinControl* newParent, const char* rowsHP, const char* scrollBackHP,
                    const char* scrollUpHP, const char* scrollDownHP, const char* thumbTopHP,
                    const char* thumbBottomHP, int newVisibleRows, bool newInfoCard,
                    bool newHighlight);
    virtual ~CTradeEquipList();

    // With count 0 the entry of the credits is removed. Returns count.
    int SetMoney(int count);
    // The new entry has no selection mark.
    void AddItem(const EquipDesc& item);
    // Returns what is left of the entry, null when it is gone.
    EquipDesc* RemoveItem(unsigned short id, int count);
    // Fills the list with the player's credits and cargo.
    void Rebuild();
    void Refresh();

    bool HasInfoCard() const { return InfoCard; }

    CWinControl* ScrollBar = nullptr;
    CWinControl* Parent;
    std::vector<std::unique_ptr<CTradeEquipListLine>> Lines;
    EquipDescList Items;
    int TopIndex = 0;             // the entry in the first row
    int VisibleRows;
    EquipDesc CreditsTemplate;
    EquipDesc* SelectedItem = nullptr; // the entry on the info card, can be null
    bool InfoCard;
    bool SelectMode = false;      // a click selects the item for the info card
    bool Highlight;
    double CargoVolume = 0.0;     // of all entries

private:
    void UpdateScrollRange();

    CTradeEquipList(const CTradeEquipList&) = delete;
    CTradeEquipList& operator=(const CTradeEquipList&) = delete;
};
