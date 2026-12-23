// The item lists of the trade window: CTradeEquipList and its rows, CTradeEquipListLine.
//
// Retail: freelancer.exe, classes CTradeEquipListLine and CTradeEquipList (NN_Trade).

#pragma once

#include "Interface/WinControl.h"

#include "Common/Archetype.h"
#include "Common/EquipDesc.h"

#include <stddef.h>
#include <vector>

class CTradeEquipList;
class CCargoBarControl;
class CNNButtonControl;

// The entry for the credits of a trade list.
constexpr unsigned CREDITS_ARCH_ID = 0;

// The selection mark of an entry is kept in EquipDesc::Cached.
inline bool HasTradeMark(EquipDesc const* item) { return item->Cached != 0; }
inline void SetTradeMark(EquipDesc* item, bool marked) { item->Cached = marked; }

// The name of the control that is created next.
extern char g_TradeWidgetName[0x400];
extern int g_TradeWidgetNameCounter;

// Writes a unique name into g_TradeWidgetName.
void FormatTradeWidgetName(char const* base);

// The mesh, its material and the string ids of an item. The icon is used unless shopArchetype is
// set. An item without a good uses its archetype; without both the ids stay unchanged.
void GetTradeItemVisuals(EquipDesc const* item, CacheString* outMesh, CacheString* outMaterial,
                         int* outIDsName, int* outIDsInfo, bool shopArchetype);

// The controls belong to the parent window and are not deleted with the row.
class CTradeEquipListLine
{
public:
    explicit CTradeEquipListLine(CTradeEquipList* newOwner);
    virtual ~CTradeEquipListLine();

    void Init(CWinControl* parent, Vector const* position);
    void Hide();
    // The info card button stays hidden.
    void Show();
    void SetHighlight(bool on);
    // ButtonBits of the frames of the icon and the text.
    void SetFrameBits(unsigned char bits, bool on);
    // The row moves to the draw layer of its state: selected, hovered or neither.
    void UpdateDrawLayer();
    // newItem must stay valid while the row shows it.
    void SetItem(EquipDesc* newItem);

    bool IsInUse() const { return InUse; }

    CTradeEquipList* Owner;
    CNNButtonControl* IconFrame;
    CNNButtonControl* InfoFrame;
    CNNButtonControl* InfoCard;    // null when the list has no info card
    CWinControl* IconMesh;
    CWinControl* ItemName;
    CWinControl* ItemCount;
    CCargoBarControl* HealthBar;
    EquipDesc* Item;
    bool InUse;

private:
    CTradeEquipListLine(CTradeEquipListLine const&) = delete;
    CTradeEquipListLine& operator=(CTradeEquipListLine const&) = delete;
};

// The rows and the trade window point to the entries of Items. A pointer stays valid until its
// entry is erased.
class CTradeEquipList
{
public:
    // The names are hardpoints of the parent: the first row, the scroll bar, its two arrows and the
    // two ends of the thumb.
    CTradeEquipList(CWinControl* newParent, char const* rowsHP, char const* scrollBackHP,
                    char const* scrollUpHP, char const* scrollDownHP, char const* thumbTopHP,
                    char const* thumbBottomHP, int newVisibleRows, bool newInfoCard,
                    bool newHighlight);
    virtual ~CTradeEquipList();

    // With count 0 the entry of the credits is removed. Returns count.
    int SetMoney(int count);
    // The new entry has no selection mark.
    void AddItem(EquipDesc const& item);
    // Returns what is left of the entry, null when it is gone.
    EquipDesc* RemoveItem(unsigned short id, int count);
    // Fills the list with the player's credits and cargo.
    void Rebuild();
    void Refresh();

    bool HasInfoCard() const { return InfoCard; }

    CWinControl* ScrollBar;
    CWinControl* Parent;
    std::vector<CTradeEquipListLine*> Lines;
    EquipDescList Items;
    int TopIndex;                 // the entry in the first row
    int VisibleRows;
    EquipDesc CreditsTemplate;
    EquipDesc* SelectedItem;      // the entry on the info card, can be null
    bool InfoCard;
    bool SelectMode;             // a click selects the item for the info card
    bool Highlight;
    double CargoVolume;           // of all entries

private:
    void UpdateScrollRange();

    CTradeEquipList(CTradeEquipList const&) = delete;
    CTradeEquipList& operator=(CTradeEquipList const&) = delete;
};
