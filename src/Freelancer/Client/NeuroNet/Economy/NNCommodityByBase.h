// The table of the bases that trade a commodity, with system and price. A click on a row shows the
// base on the nav map.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#pragma once

// The window and the info card of the inventory share the rows.

#include "Common/RenderDisplayList.h"
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <string>
#include <vector>

class CUIScroll;

struct CommodityByBaseRow
{
    unsigned SpaceObjectID;
    int Price;              // in credits
    bool BaseSells;
    std::wstring BaseName;
    std::wstring SystemName;
};

extern std::vector<CommodityByBaseRow> g_CommodityByBaseRows;

// False for 0 and for the names in [Market] hidden_base_name_ids.
bool IsCommodityByBaseListedName(int ids);

// Lists the bases whose commodities the player knows.
void BuildCommodityByBaseRows(unsigned archID);

enum CommodityByBaseColumn : int
{
    COMMODITY_COLUMN_NONE = 0,      // not sorted yet
    COMMODITY_COLUMN_PRICE = 1,
    COMMODITY_COLUMN_BASE = 2,
    COMMODITY_COLUMN_SYSTEM = 3,
    COMMODITY_COLUMN_BUY_SELL = 4
};

// Prices sort from high to low, and bases that sell come before the others. Equal rows are sorted
// by price or name.
void SortCommodityByBaseRows(CommodityByBaseColumn column);

// Adds one line per base, the highest price first.
void AppendCommodityTradeReport(RenderDisplayList* card, unsigned archID);

struct CommodityByBaseRowControls
{
    CWinControl* Price;
    CWinControl* BuySell;
    CWinControl* Base;
    CWinControl* System;
};

class CNNCommodityByBase : public CWinControl, public CEventHandler
{
public:
    CNNCommodityByBase();
    ~CNNCommodityByBase() override;

    // data is the archetype id.
    bool Create(CWin3D* newParent, void* data) override;
    // Closes the window when another one opens.
    void Update() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void RefreshRows();

private:
    unsigned m_ArchID;
    CWinControl* m_CloseButton;
    CWinControl* m_PriceTitle;
    CWinControl* m_BaseTitle;
    CWinControl* m_SystemTitle;
    CWinControl* m_BuySellTitle;
    CUIScroll* m_Scroll;
    CommodityByBaseColumn m_SortColumn;
    int m_FirstRow;
    static int const VISIBLE_ROWS = 13;
    CommodityByBaseRowControls m_Rows[VISIBLE_ROWS];

private:
    void Close();
    void OnClick(CWinControl const* sender);
    // COMMODITY_COLUMN_NONE for a control that is not a title.
    CommodityByBaseColumn FindColumn(CWinControl const* title) const;
    void SortByColumn(CommodityByBaseColumn column);
    // Closes the window and shows the base on the nav map.
    void ShowBaseOnMap(int line);

    CNNCommodityByBase(CNNCommodityByBase const&) = delete;
    CNNCommodityByBase& operator=(CNNCommodityByBase const&) = delete;
};
