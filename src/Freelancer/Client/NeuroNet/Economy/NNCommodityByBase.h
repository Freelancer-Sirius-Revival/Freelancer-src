// The table of the bases that trade a commodity, with system and price. A click on a row shows the
// base on the nav map.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#pragma once

#include "Common/RenderDisplayList.h"
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <string>
#include <vector>

class CUIScroll;

struct CommodityByBaseRow
{
    WorldObjectID SpaceObjectID = NO_OBJECT_ID;
    int Price = 0;          // in credits
    bool BaseSells = false;
    std::wstring BaseName;
    std::wstring SystemName;
};

// False for 0 and for the names in [Market] hidden_base_name_ids.
bool IsCommodityByBaseListedName(int ids);

// Lists the bases whose commodities the player knows.
std::vector<CommodityByBaseRow> BuildCommodityByBaseRows(GameArchetypeID archID);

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
void SortCommodityByBaseRows(std::vector<CommodityByBaseRow>& rows, CommodityByBaseColumn column);

// Adds one line per base, the highest price first.
void AppendCommodityTradeReport(RenderDisplayList* card, GameArchetypeID archID);

struct CommodityByBaseRowControls
{
    CWinControl* Price = nullptr;
    CWinControl* BuySell = nullptr;
    CWinControl* Base = nullptr;
    CWinControl* System = nullptr;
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
    GameArchetypeID m_ArchID = NO_ARCHETYPE_ID;
    std::vector<CommodityByBaseRow> m_Bases;
    CWinControl* m_CloseButton = nullptr;
    CWinControl* m_PriceTitle = nullptr;
    CWinControl* m_BaseTitle = nullptr;
    CWinControl* m_SystemTitle = nullptr;
    CWinControl* m_BuySellTitle = nullptr;
    CUIScroll* m_Scroll = nullptr;
    CommodityByBaseColumn m_SortColumn = COMMODITY_COLUMN_NONE;
    int m_FirstRow = 0;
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
