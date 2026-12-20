// The commodity-by-base window and its data: building and sorting the base rows for a commodity,
// the info card's trade report, and the window's creation, update and events. Declared in
// NNCommodityByBase.h.
//
// Retail: freelancer.exe, class NN_CommodityByBase.

#include "NNCommodityByBase.h"

#include "Core/Player.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Common/MiscUtil.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/BaseData.h"
#include "Common/EquipmentArchetype.h"
#include "Common/GoodList.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

std::vector<CommodityByBaseRow> g_CommodityByBaseRows;
std::map<unsigned, std::wstring> g_CommodityByBaseBaseNames;
std::map<unsigned, std::wstring> g_CommodityByBaseSystemNames;

// The window factory that makes "NN_CommodityByBase".
CWinfactory<CNNCommodityByBase> g_NNCommodityByBaseFactory("NN_CommodityByBase");

// Constants local to this file.
namespace
{
    // No sort column: m_SortColumn before the first sort, and a click on no column title.
    constexpr int NO_COMMODITY_COLUMN = 0;
    // The column titles indexed by column; index NO_COMMODITY_COLUMN stays empty.
    constexpr int COLUMN_TITLE_COUNT = COMMODITY_COLUMN_BUY_SELL + 1;
} // namespace

// Helpers local to this file.
namespace
{
    // This file's 3DMathEngine, acquired on first use by Update.
    CI3DMathEngine* s_CommodityByBaseMath = nullptr;

    char const COMMODITY_BY_BASE_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const COMMODITY_BY_BASE_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    // The column layout in Create: each column's x (shared by its title and
    // its 13 line texts), the title row's y, and the texts' widths, height and font scale.
    float const CBB_PRICE_X = -0.39f;
    float const CBB_BUY_SELL_X = -0.272f;
    float const CBB_BASE_X = -0.099f;
    float const CBB_SYSTEM_X = 0.176f;
    float const CBB_TITLE_Y = 0.19f;
    float const CBB_PRICE_WIDTH = 0.1f; // the buy / sell column too
    float const CBB_BASE_WIDTH = 0.26f;
    float const CBB_SYSTEM_WIDTH = 0.2f;
    float const CBB_TEXT_HEIGHT = 0.03f;
    float const CBB_FONT_SCALE = 1.9f;

    // BuildCommodityByBaseRows lists the visited bases ([Market] base_price_list).
    bool s_BasePriceList = true;

    // The ids_name of the bases the lists leave out besides nameless ones ([Market]
    // hidden_base_name_ids), and how many the list holds.
    constexpr unsigned int MAX_HIDDEN_BASE_NAMES = 64;
    int s_HiddenBaseNameIDs[MAX_HIDDEN_BASE_NAMES] = {261159, 261166, 261160, 60225,  60223,
                                                       196842, 196690, 196764, 196765, 196799};
    unsigned int s_HiddenBaseNameCount = 10;

    const DecompExtended::Key COMMODITY_BY_BASE_KEYS[] = {
        DecompExtended::Bool("Market", "base_price_list", &s_BasePriceList, true,
                           DecompExtended::SIDE_CLIENT,
                           "A commodity's infocard and trade route window list every visited "
                           "base with a market for it, with its price and whether it sells the "
                           "commodity; false leaves both lists empty."),
        DecompExtended::IntList("Market", "hidden_base_name_ids", s_HiddenBaseNameIDs,
                              &s_HiddenBaseNameCount,
                              "261159, 261166, 261160, 60225, 60223, 196842, 196690, 196764, "
                              "196765, 196799",
                              DecompExtended::SIDE_CLIENT, "string id",
                              "Bases, by the string id of their name, that a commodity's info "
                              "card and trade route window leave out; bases without a name are "
                              "always left out. Up to 64 values.")
            .Range(0.0, 1048575.0),
    };

    DecompExtended::Registration s_CommodityByBaseKeysRegistration(COMMODITY_BY_BASE_KEYS);

    // True when the window may not stay open: docked with a base-service window
    // or a moving NavBar, in space without a player ship, a "NeuroNetMissionMessage",
    // "NN_Trade" or "NN_Scanner" window, an NN_MainButton panel, a NeuroNet screen, a held
    // server tick, the letterbox, or the software cursor hidden.
    // Retail: 0x0046fc90
    bool CommodityByBaseMustClose()
    {
        if (IsPlayerDocked())
        {
            if (CNavBar::HasServiceWindow())
                return true;
            if (CNavBar::IsBarAnimating())
                return true;
        }
        else if (GetPlayerObjRW() == nullptr)
        {
            return true;
        }
        if (Win3DFindByName("NeuroNetMissionMessage") != nullptr)
            return true;
        if (Win3DFindByName("NN_Trade") != nullptr)
            return true;
        if (Win3DFindByName("NN_Scanner") != nullptr)
            return true;
        if (NNMainButtonHasActivePanel())
            return true;
        if (g_NNScreenUp)
            return true;
        if (IsClientServerTickPaused())
            return true;
        if (IsLetterboxVisible())
            return true;
        if (GetClientMouseCursorDrawFlag() == 0)
            return true;
        return false;
    }

    // What every name lookup below falls back to on a miss.
    wchar_t const COMMODITY_UNKNOWN_NAME[] = L"???";

    // The name of spaceObjectID in names, L"???" without one.
    wchar_t const* CommodityByBaseName(std::map<unsigned, std::wstring> const& names,
                                       unsigned spaceObjectID)
    {
        std::map<unsigned, std::wstring>::const_iterator found = names.find(spaceObjectID);
        if (found == names.end())
            return COMMODITY_UNKNOWN_NAME;
        return found->second.c_str();
    }

    void SwapCommodityByBaseRows(CommodityByBaseRow& a, CommodityByBaseRow& b)
    {
        CommodityByBaseRow const temp = a;
        a = b;
        b = temp;
    }
} // namespace

// Retail: 0x004a2310
bool IsCommodityByBaseListedName(int ids)
{
    if (ids == 0)
        return false;
    for (unsigned int index = 0; index < s_HiddenBaseNameCount; ++index)
    {
        if (ids == s_HiddenBaseNameIDs[index])
            return false;
    }
    return true;
}

// Rebuild the shared list for the report and the trade route window, keyed by space object ID.
// Retail: 0x0046f6d0
void BuildCommodityByBaseRows(unsigned archID)
{
    g_CommodityByBaseRows.clear();
    g_CommodityByBaseBaseNames.clear();
    g_CommodityByBaseSystemNames.clear();
    if (!s_BasePriceList)
        return;

    for (Universe::IBase* base = Universe::GetFirstBase(); base != nullptr;
         base = Universe::GetNextBase())
    {
        unsigned const spaceObjectID = base->SpaceObjectID;
        Universe::ISystem const* system = Universe::GetSystem(base->SystemID);
        if (system == nullptr || spaceObjectID == 0)
            continue;

        if (!IsCommodityByBaseListedName(base->StridName))
            continue;

        unsigned char visitFlags = GetPlayerVisitFlags(spaceObjectID);
        visitFlags = (unsigned char)(visitFlags | base->SpaceObjectVisit);
        if ((visitFlags & VISIT_COMMODITIES) == 0)
            continue;

        if (g_CommodityByBaseSystemNames.find(spaceObjectID) == g_CommodityByBaseSystemNames.end())
        {
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            g_CommodityByBaseSystemNames.insert(
                std::pair<unsigned const, std::wstring>(spaceObjectID, g_NNTextScratchB));
        }

        if (g_CommodityByBaseBaseNames.find(spaceObjectID) == g_CommodityByBaseBaseNames.end())
        {
            GetIDsStringWWithRawFallback((unsigned)base->StridName,
                                         g_NNTextScratchB, g_NNTextScratchCapacity);
            g_CommodityByBaseBaseNames.insert(
                std::pair<unsigned const, std::wstring>(spaceObjectID, g_NNTextScratchB));
        }

        BaseData* data = BaseDataListGet()->GetBaseData(base->NicknameID);
        if (data == nullptr)
            continue;
        std::map<unsigned, MarketGoodInfo> const* market = &data->Market;

        // Without a market entry the good list's price is used and "sells" is false -- unless
        // the archetype has no good at all, which leaves price 0 and "sells" true.
        unsigned const goodID = Arch2Good(archID);
        int price = 0;
        bool baseSells = true;
        std::map<unsigned, MarketGoodInfo>::const_iterator entry = market->find(goodID);
        if (entry != market->end())
        {
            price = (int)entry->second.Price;
            if (entry->second.MaxInventory == 0)
                baseSells = false;
        }
        else
        {
            CGoodInfo const* good = GoodList::FindByArchetype(archID);
            if (good != nullptr)
            {
                price = (int)good->Price;
                baseSells = false;
            }
        }

        CommodityByBaseRow row;
        row.SpaceObjectID = spaceObjectID;
        row.Price = price;
        row.BaseSells = baseSells;
        g_CommodityByBaseRows.push_back(row);
    }
}

// Retail: 0x00470040
void SortCommodityByBaseRows(int column)
{
    // A bubble sort until a pass swaps nothing.
    int const count = (int)g_CommodityByBaseRows.size();
    int const last = count - 1;
    if (column != COMMODITY_COLUMN_PRICE && column != COMMODITY_COLUMN_BASE && column != COMMODITY_COLUMN_SYSTEM &&
        column != COMMODITY_COLUMN_BUY_SELL)
        return;
    if (last <= 0)
        return;

    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int index = 0; index < last; ++index)
        {
            CommodityByBaseRow& a = g_CommodityByBaseRows[index];
            CommodityByBaseRow& b = g_CommodityByBaseRows[index + 1];
            bool swap = false;

            if (column == COMMODITY_COLUMN_BASE)
            {
                wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.SpaceObjectID);
                wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.SpaceObjectID);
                if (_wcsicmp(nameA, nameB) > 0)
                    swap = true;
            }
            else if (column == COMMODITY_COLUMN_PRICE)
            {
                if (a.Price > b.Price)
                {
                    swap = false;
                }
                else if (a.Price < b.Price)
                {
                    swap = true;
                }
                else
                {
                    wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.SpaceObjectID);
                    wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.SpaceObjectID);
                    if (_wcsicmp(nameA, nameB) > 0)
                        swap = true;
                }
            }
            else if (column == COMMODITY_COLUMN_SYSTEM)
            {
                wchar_t const* systemB = CommodityByBaseName(g_CommodityByBaseSystemNames, b.SpaceObjectID);
                wchar_t const* systemA = CommodityByBaseName(g_CommodityByBaseSystemNames, a.SpaceObjectID);
                int const systemOrder = _wcsicmp(systemA, systemB);
                if (systemOrder != 0)
                {
                    if (systemOrder > 0)
                        swap = true;
                }
                else if (a.Price > b.Price)
                {
                    swap = false;
                }
                else if (a.Price < b.Price)
                {
                    swap = true;
                }
                else
                {
                    wchar_t const* nameB = CommodityByBaseName(g_CommodityByBaseBaseNames, b.SpaceObjectID);
                    wchar_t const* nameA = CommodityByBaseName(g_CommodityByBaseBaseNames, a.SpaceObjectID);
                    if (_wcsicmp(nameA, nameB) > 0)
                        swap = true;
                }
            }
            else
            {
                if (a.BaseSells && !b.BaseSells)
                    swap = false;
                else if (!a.BaseSells && b.BaseSells)
                    swap = true;
                else if (a.Price < b.Price)
                    swap = true;
            }

            if (swap)
            {
                SwapCommodityByBaseRows(a, b);
                sorted = false;
            }
        }
    }
}

// Retail: 0x004704d0
void AppendCommodityTradeReport(RenderDisplayList* card, unsigned archID)
{
    BuildCommodityByBaseRows(archID);
    SortCommodityByBaseRows(COMMODITY_COLUMN_PRICE);

    // One line per row, built in g_NNTextScratchB with g_NNTextScratchA as scratch.
    int const count = (int)g_CommodityByBaseRows.size();
    for (int index = 0; index < count; ++index)
    {
        CommodityByBaseRow const& row = g_CommodityByBaseRows[index];

        // The info card builder that calls this prefixes ids 0x2140.
        wcscpy(g_NNTextScratchB, L"\n");
        FormatGroupedNumber(g_NNTextScratchA, row.Price, -1);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        wcscat(g_NNTextScratchB, L" ");

        wcscat(g_NNTextScratchB,
               CommodityByBaseName(g_CommodityByBaseBaseNames, row.SpaceObjectID));
        wcscat(g_NNTextScratchB, L", ");

        wcscat(g_NNTextScratchB,
               CommodityByBaseName(g_CommodityByBaseSystemNames, row.SpaceObjectID));

        if (row.BaseSells)
        {
            GetIDsStringWWithRawFallback(IDS_BASE_SELLS_ITEM_SUFFIX, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }

        // " (Best Known Price)" on the first row.
        if (index == 0)
        {
            GetIDsStringWWithRawFallback(IDS_BEST_KNOWN_PRICE_SUFFIX, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }

        AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                              *card, false);
    }
}

CNNCommodityByBase::CNNCommodityByBase()
{
}

// Retail: 0x00470870
CNNCommodityByBase::~CNNCommodityByBase()
{
}

void CNNCommodityByBase::Close()
{
    CWin3D::DeleteTree(this);
}

// Retail: 0x0046ef80
bool CNNCommodityByBase::Create(CWin3D* /*newParent*/, void* data)
{
    m_ArchID = (unsigned)reinterpret_cast<uintptr_t>(data);
    m_FirstRow = 0;
    m_SortColumn = NO_COMMODITY_COLUMN;

    SetMesh(COMMODITY_BY_BASE_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    Vector const titlePosition = {-0.417f, 0.258f, 0.0f};
    CWinControl* const title = CreateTextControl(
        "CommodityByBaseTitle", "PageHeader", &titlePosition, nullptr, 0.837f, 0.06f, 1.5f, NO_TEXT,
        FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    // IDS_TRADE_ROUTE_INFORMATION, then " - " and the equipment's name when the archetype is
    // equipment.
    GetIDsStringWWithRawFallback(IDS_TRADE_ROUTE_INFORMATION, g_NNTextScratchB, g_NNTextScratchCapacity);
    if (m_ArchID != 0)
    {
        Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(m_ArchID);
        if (equip != nullptr)
        {
            wcscat(g_NNTextScratchB, L" - ");
            GetIDsStringWWithRawFallback((unsigned)equip->IDsName, g_NNTextScratchA,
                                         g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }
    }

    // The title is not null-tested.
    CharUpperW(g_NNTextScratchB);
    title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

    {
        Vector const position = {0.401f, 0.237f, 0.0f};
        Vector const extents = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "CommodityByBaseCloseButton",
                                            COMMODITY_BY_BASE_CLOSE_MESH, nullptr, "ui_select_item",
                                            nullptr, &position, nullptr, &extents, IDS_TIP_CLOSE,
                                            NO_TOOL_TIP, NO_COMMAND);
    }

    // The four column titles.
    {
        Vector const position = {CBB_PRICE_X, CBB_TITLE_Y, 0.0f};
        m_PriceTitle = CreateTextControl("CommodityByBasePriceTitle", "SubHeader", &position,
                                         nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT, CBB_FONT_SCALE,
                                         IDS_PRICES, FONT_ALIGN_START, NO_TOOL_TIP,
                                         TEXT_ANCHOR_TOP_LEFT);
        m_PriceTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_BASE_X, CBB_TITLE_Y, 0.0f};
        m_BaseTitle = CreateTextControl("CommodityByBaseBaseTitle", "SubHeader", &position, nullptr,
                                        CBB_BASE_WIDTH, CBB_TEXT_HEIGHT, CBB_FONT_SCALE,
                                        IDS_BASE_NAMES, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_TOP_LEFT);
        m_BaseTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_SYSTEM_X, CBB_TITLE_Y, 0.0f};
        m_SystemTitle = CreateTextControl("CommodityByBaseSystemTitle", "SubHeader", &position,
                                          nullptr, CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
                                          CBB_FONT_SCALE, IDS_SYSTEM_NAMES, FONT_ALIGN_START,
                                          NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_SystemTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }
    {
        Vector const position = {CBB_BUY_SELL_X, CBB_TITLE_Y, 0.0f};
        m_BuySellTitle = CreateTextControl("CommodityByBaseBuySellTitle", "SubHeader", &position,
                                           nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                           CBB_FONT_SCALE, IDS_BASE_SELLS, FONT_ALIGN_START,
                                           NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_BuySellTitle->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    // 13 lines.
    float const lineTop = 0.153f;
    float const lineStep = 0.03f;
    for (int line = 0; line < VISIBLE_ROWS; ++line)
    {
        float const y = (float)((double)lineTop -
                                           (double)line *
                                               (double)lineStep);
        char name[0xf0];
        CommodityByBaseRowControls& controls = m_Rows[line];

        sprintf(name, "CommodityByBasePrice%d", line);
        Vector const pricePosition = {CBB_PRICE_X, y, 0.0f};
        controls.Price = CreateTextControl(
            name, "ItemName", &pricePosition, nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.Price->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBuySellPrice%d", line);
        Vector const buySellPosition = {CBB_BUY_SELL_X, y, 0.0f};
        controls.BuySell = CreateTextControl(
            name, "ItemName", &buySellPosition, nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.BuySell->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBaseBase%d", line);
        Vector const basePosition = {CBB_BASE_X, y, 0.0f};
        controls.Base = CreateTextControl(name, "ItemName", &basePosition, nullptr, CBB_BASE_WIDTH,
                                          CBB_TEXT_HEIGHT, CBB_FONT_SCALE, NO_TEXT,
                                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.Base->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        sprintf(name, "CommodityByBaseSystem%d", line);
        Vector const systemPosition = {CBB_SYSTEM_X, y, 0.0f};
        controls.System = CreateTextControl(
            name, "ItemName", &systemPosition, nullptr, CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.System->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
    }

    {
        Vector const position = {0.391f, 0.232f,
                                 -1.288f};
        m_Scroll = CreateUIScroll("CommodityByBaseScroll", &position, 0.019f, 0.406f, 0, 5, 3,
                                  WIN_VERTICAL);
    }

    BuildCommodityByBaseRows(m_ArchID);
    if (m_SortColumn != COMMODITY_COLUMN_PRICE)
    {
        m_SortColumn = COMMODITY_COLUMN_PRICE;
        SortCommodityByBaseRows(COMMODITY_COLUMN_PRICE);
    }
    RefreshRows();

    RegisterEvent(USER_CANCEL);
    SetOffset(0.0f, 0.076f, -1.288f);
    SetPosition(&Placement.translation);

    // CWin3D::Create with the window's current parent and no data, not Create's arguments.
    return CWin3D::Create(m_Parent, nullptr);
}

// Retail: 0x0046fa80
void CNNCommodityByBase::RefreshRows()
{
    int const count = (int)g_CommodityByBaseRows.size();

    // Line i shows row m_FirstRow + i (signed compare with the count).
    int row = m_FirstRow;
    for (int line = 0; line < VISIBLE_ROWS; ++line, ++row)
    {
        CommodityByBaseRowControls& controls = m_Rows[line];
        if (row >= count)
        {
            controls.Base->HideAndDeactivate();
            controls.Price->HideAndDeactivate();
            controls.System->HideAndDeactivate();
            controls.BuySell->HideAndDeactivate();
            continue;
        }

        controls.Base->ShowAndActivate();
        controls.Price->ShowAndActivate();
        controls.System->ShowAndActivate();
        controls.BuySell->ShowAndActivate();

        CommodityByBaseRow const& data = g_CommodityByBaseRows[row];

        FormatGroupedNumber(g_NNTextScratchB, data.Price, -1);
        controls.Price->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

        unsigned const sellsIDs = data.BaseSells ? IDS_TABLE_YES : IDS_TABLE_NO;
        controls.BuySell->SetProperty(TEXT_PROP_SET_IDS, sellsIDs, 0);

        controls.Base->SetProperty(
            TEXT_PROP_SET_TEXT,
            reinterpret_cast<uintptr_t>(
                CommodityByBaseName(g_CommodityByBaseBaseNames, data.SpaceObjectID)),
            0);

        controls.System->SetProperty(
            TEXT_PROP_SET_TEXT,
            reinterpret_cast<uintptr_t>(
                CommodityByBaseName(g_CommodityByBaseSystemNames, data.SpaceObjectID)),
            0);
    }

    // The scroll bar is hidden while the rows fit.
    int const extra = count - VISIBLE_ROWS;
    if (extra <= 0)
    {
        m_Scroll->Disable();
        m_Scroll->Flags &= ~WIN3D_VISIBLE;
        return;
    }
    m_Scroll->Enable();
    m_Scroll->Flags |= WIN3D_VISIBLE;
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(extra + 2));
}

// A row click opens the base on the nav map. The close button returns to inventory instead.
// Retail: 0x0046f550
intptr_t CNNCommodityByBase::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    // WIN_NOTIFY_SCROLL_VALUE from the scroll bar moves the first row; WIN_NOTIFY_SCROLL_VALUE
    // from anything else and WIN_NOTIFY_CLICK are clicks.
    if (msg != WIN_NOTIFY_CLICK)
    {
        if (msg != WIN_NOTIFY_SCROLL_VALUE)
            return 0;
        if (control == reinterpret_cast<uintptr_t>(m_Scroll))
        {
            m_FirstRow = (int)param3;
            RefreshRows();
            return 1;
        }
    }

    if (control == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        Close();
        HUDPostCommand(USER_INVENTORY, 0);
        return 1;
    }

    // A column title click returns 0.
    int column = NO_COMMODITY_COLUMN;
    if (control == reinterpret_cast<uintptr_t>(m_PriceTitle))
        column = COMMODITY_COLUMN_PRICE;
    else if (control == reinterpret_cast<uintptr_t>(m_BaseTitle))
        column = COMMODITY_COLUMN_BASE;
    else if (control == reinterpret_cast<uintptr_t>(m_SystemTitle))
        column = COMMODITY_COLUMN_SYSTEM;
    else if (control == reinterpret_cast<uintptr_t>(m_BuySellTitle))
        column = COMMODITY_COLUMN_BUY_SELL;
    if (column != NO_COMMODITY_COLUMN)
    {
        if (m_SortColumn != column)
        {
            m_SortColumn = column;
            SortCommodityByBaseRows(column);
        }
        RefreshRows();
        return 0;
    }

    for (int line = 0; line < VISIBLE_ROWS; ++line)
    {
        CommodityByBaseRowControls const& controls = m_Rows[line];
        if (control != reinterpret_cast<uintptr_t>(controls.Base) &&
            control != reinterpret_cast<uintptr_t>(controls.Price) &&
            control != reinterpret_cast<uintptr_t>(controls.System) &&
            control != reinterpret_cast<uintptr_t>(controls.BuySell))
            continue;

        // Read before the close.
        unsigned const id = g_CommodityByBaseRows[m_FirstRow + line].SpaceObjectID;
        Close();
        NavMapRequestFocus(id, 0);
        return 1;
    }
    return 0;
}

// Close when another screen takes over. Otherwise highlight the sort column and pulse hovered rows.
// Retail: 0x0046fd20
void CNNCommodityByBase::Update()
{
    if (CommodityByBaseMustClose())
    {
        Close();
        return;
    }

    CWin3D::Update();

    // The cursor ray through the Win3D camera.
    Vector ray;
    Win3DCursorRayThroughEngine(&ray, s_CommodityByBaseMath);

    // Column titles: the sorted column is amber, one under the mouse pulses.
    CWinControl* const titles[COLUMN_TITLE_COUNT] = {nullptr, m_PriceTitle, m_BaseTitle,
                                                     m_SystemTitle, m_BuySellTitle};
    for (int column = COMMODITY_COLUMN_PRICE; column < COLUMN_TITLE_COUNT; ++column)
    {
        CWinControl* const title = titles[column];
        if (title == nullptr || !title->HasFlag(WIN3D_VISIBLE))
            continue;
        ColorRGBA8 color = g_NNPaletteCyan;
        if (m_SortColumn == column)
        {
            color = g_NNPaletteAmber;
        }
        else if (title->HitTest(&ray))
        {
            ColorRGBA8 pulse = {0, 0, 0, 0};
            NNUIPulseBlend(&pulse);
            color = pulse;
        }
        title->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
    }

    // A visible line (tested on its base name) pulses when the mouse is over any of its four
    // controls.
    for (int line = 0; line < VISIBLE_ROWS; ++line)
    {
        CommodityByBaseRowControls const& controls = m_Rows[line];
        if (controls.Base == nullptr || !controls.Base->HasFlag(WIN3D_VISIBLE))
            continue;
        ColorRGBA8 color = g_NNPaletteCyan;
        if (controls.Base->HitTest(&ray) || controls.BuySell->HitTest(&ray) ||
            controls.Price->HitTest(&ray) || controls.System->HitTest(&ray))
        {
            ColorRGBA8 pulse = {0, 0, 0, 0};
            NNUIPulseBlend(&pulse);
            color = pulse;
        }
        controls.Base->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.BuySell->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.Price->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
        controls.System->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
    }
}

// Retail: 0x0046ffe0
bool CNNCommodityByBase::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (msgID != USER_CANCEL)
        return false;
    Close();
    return true;
}
