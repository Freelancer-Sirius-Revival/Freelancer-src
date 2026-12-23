// The window with the bases that trade a commodity.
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

CWinfactory<CNNCommodityByBase> g_NNCommodityByBaseFactory("NN_CommodityByBase");

namespace
{
    constexpr int COLUMN_TITLE_COUNT = COMMODITY_COLUMN_BUY_SELL + 1;
} // namespace

namespace
{
    char const COMMODITY_BY_BASE_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const COMMODITY_BY_BASE_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    // The columns: a title and 13 lines of text each.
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

    // [Market] base_price_list.
    bool s_BasePriceList = true;

    // [Market] hidden_base_name_ids: bases that are not listed.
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

    // At a base: a service window is open or the NavBar moves. In space: no ship, another window, a
    // story screen or a hidden cursor.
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
        if (!GetClientMouseCursorDrawFlag())
            return true;
        return false;
    }

    wchar_t const COMMODITY_UNKNOWN_NAME[] = L"???";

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

        // A base without an entry buys the good at its normal price but does not sell it.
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
void SortCommodityByBaseRows(CommodityByBaseColumn column)
{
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

    int const count = (int)g_CommodityByBaseRows.size();
    for (int index = 0; index < count; ++index)
    {
        CommodityByBaseRow const& row = g_CommodityByBaseRows[index];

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
    m_SortColumn = COMMODITY_COLUMN_NONE;

    SetMesh(COMMODITY_BY_BASE_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    Vector const titlePosition = {-0.417f, 0.258f, 0.0f};
    CWinControl* const title = CreateTextControl(
        "CommodityByBaseTitle", "PageHeader", &titlePosition, nullptr, 0.837f, 0.06f, 1.5f, NO_TEXT,
        FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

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

    CharUpperW(g_NNTextScratchB);
    title->SetText(g_NNTextScratchB);

    {
        Vector const position = {0.401f, 0.237f, 0.0f};
        Vector const extents = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "CommodityByBaseCloseButton",
                                            COMMODITY_BY_BASE_CLOSE_MESH, nullptr, "ui_select_item",
                                            nullptr, &position, nullptr, &extents, IDS_TIP_CLOSE,
                                            NO_TOOL_TIP, NO_COMMAND);
    }

    {
        Vector const position = {CBB_PRICE_X, CBB_TITLE_Y, 0.0f};
        m_PriceTitle = CreateTextControl("CommodityByBasePriceTitle", "SubHeader", &position,
                                         nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT, CBB_FONT_SCALE,
                                         IDS_PRICES, FONT_ALIGN_START, NO_TOOL_TIP,
                                         TEXT_ANCHOR_TOP_LEFT);
        m_PriceTitle->SetClickable(true);
    }
    {
        Vector const position = {CBB_BASE_X, CBB_TITLE_Y, 0.0f};
        m_BaseTitle = CreateTextControl("CommodityByBaseBaseTitle", "SubHeader", &position, nullptr,
                                        CBB_BASE_WIDTH, CBB_TEXT_HEIGHT, CBB_FONT_SCALE,
                                        IDS_BASE_NAMES, FONT_ALIGN_START, NO_TOOL_TIP,
                                        TEXT_ANCHOR_TOP_LEFT);
        m_BaseTitle->SetClickable(true);
    }
    {
        Vector const position = {CBB_SYSTEM_X, CBB_TITLE_Y, 0.0f};
        m_SystemTitle = CreateTextControl("CommodityByBaseSystemTitle", "SubHeader", &position,
                                          nullptr, CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
                                          CBB_FONT_SCALE, IDS_SYSTEM_NAMES, FONT_ALIGN_START,
                                          NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_SystemTitle->SetClickable(true);
    }
    {
        Vector const position = {CBB_BUY_SELL_X, CBB_TITLE_Y, 0.0f};
        m_BuySellTitle = CreateTextControl("CommodityByBaseBuySellTitle", "SubHeader", &position,
                                           nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
                                           CBB_FONT_SCALE, IDS_BASE_SELLS, FONT_ALIGN_START,
                                           NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_BuySellTitle->SetClickable(true);
    }

    float const lineTop = 0.153f;
    float const lineStep = 0.03f;
    for (int line = 0; line < VISIBLE_ROWS; ++line)
    {
        float const y = lineTop - (float)line * lineStep;
        char name[0xf0];
        CommodityByBaseRowControls& controls = m_Rows[line];

        sprintf(name, "CommodityByBasePrice%d", line);
        Vector const pricePosition = {CBB_PRICE_X, y, 0.0f};
        controls.Price = CreateTextControl(
            name, "ItemName", &pricePosition, nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.Price->SetClickable(true);

        sprintf(name, "CommodityByBuySellPrice%d", line);
        Vector const buySellPosition = {CBB_BUY_SELL_X, y, 0.0f};
        controls.BuySell = CreateTextControl(
            name, "ItemName", &buySellPosition, nullptr, CBB_PRICE_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.BuySell->SetClickable(true);

        sprintf(name, "CommodityByBaseBase%d", line);
        Vector const basePosition = {CBB_BASE_X, y, 0.0f};
        controls.Base = CreateTextControl(name, "ItemName", &basePosition, nullptr, CBB_BASE_WIDTH,
                                          CBB_TEXT_HEIGHT, CBB_FONT_SCALE, NO_TEXT,
                                          FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.Base->SetClickable(true);

        sprintf(name, "CommodityByBaseSystem%d", line);
        Vector const systemPosition = {CBB_SYSTEM_X, y, 0.0f};
        controls.System = CreateTextControl(
            name, "ItemName", &systemPosition, nullptr, CBB_SYSTEM_WIDTH, CBB_TEXT_HEIGHT,
            CBB_FONT_SCALE, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        controls.System->SetClickable(true);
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

    return CWin3D::Create(m_Parent, nullptr);
}

// Retail: 0x0046fa80
void CNNCommodityByBase::RefreshRows()
{
    int const count = (int)g_CommodityByBaseRows.size();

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
        controls.Price->SetText(g_NNTextScratchB);

        unsigned const sellsIDs = data.BaseSells ? IDS_TABLE_YES : IDS_TABLE_NO;
        controls.BuySell->SetTextIDs(sellsIDs);

        controls.Base->SetText(CommodityByBaseName(g_CommodityByBaseBaseNames, data.SpaceObjectID));

        controls.System->SetText(CommodityByBaseName(g_CommodityByBaseSystemNames, data.SpaceObjectID));
    }

    int const extra = count - VISIBLE_ROWS;
    if (extra <= 0)
    {
        m_Scroll->Disable();
        m_Scroll->Flags &= ~WIN3D_VISIBLE;
        return;
    }
    m_Scroll->Enable();
    m_Scroll->Flags |= WIN3D_VISIBLE;
    m_Scroll->SetScrollRange(0, extra + 2);
}

// A click on a row shows the base on the nav map.
// Retail: 0x0046f550
intptr_t CNNCommodityByBase::SetProperty(int msg, uintptr_t control, uintptr_t scrollValue)
{
    if (msg != WIN_NOTIFY_CLICK)
    {
        if (msg != WIN_NOTIFY_SCROLL_VALUE)
            return 0;
        if (control == reinterpret_cast<uintptr_t>(m_Scroll))
        {
            m_FirstRow = (int)scrollValue;
            RefreshRows();
            return 1;
        }
    }

    if (control == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        Close();
        HUDPostCommand(USER_INVENTORY, false);
        return 1;
    }

    CommodityByBaseColumn column = COMMODITY_COLUMN_NONE;
    if (control == reinterpret_cast<uintptr_t>(m_PriceTitle))
        column = COMMODITY_COLUMN_PRICE;
    else if (control == reinterpret_cast<uintptr_t>(m_BaseTitle))
        column = COMMODITY_COLUMN_BASE;
    else if (control == reinterpret_cast<uintptr_t>(m_SystemTitle))
        column = COMMODITY_COLUMN_SYSTEM;
    else if (control == reinterpret_cast<uintptr_t>(m_BuySellTitle))
        column = COMMODITY_COLUMN_BUY_SELL;
    if (column != COMMODITY_COLUMN_NONE)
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

        // Close deletes this window, so the id is read first.
        unsigned const id = g_CommodityByBaseRows[m_FirstRow + line].SpaceObjectID;
        Close();
        NavMapRequestFocus(id, false);
        return 1;
    }
    return 0;
}

// Retail: 0x0046fd20
void CNNCommodityByBase::Update()
{
    if (CommodityByBaseMustClose())
    {
        Close();
        return;
    }

    CWin3D::Update();

    Vector ray;
    Win3DCursorRay(&ray);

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
        title->SetColourOverride(color, true);
    }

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
        controls.Base->SetColourOverride(color, true);
        controls.BuySell->SetColourOverride(color, true);
        controls.Price->SetColourOverride(color, true);
        controls.System->SetColourOverride(color, true);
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
