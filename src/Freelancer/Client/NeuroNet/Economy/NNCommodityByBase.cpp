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
#include "Decomp/TextBuffer.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/NavMap/NNNavMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"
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

#include <algorithm>
#include <iterator>
#include <map>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

namespace
{
    CWinfactory<CNNCommodityByBase> s_NNCommodityByBaseFactory("NN_CommodityByBase");

} // namespace

namespace
{
    const char COMMODITY_BY_BASE_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    const char COMMODITY_BY_BASE_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";

    // The columns: a title and 13 lines of text each.
    constexpr float TITLE_Y = 0.19f;
    constexpr float FIRST_LINE_Y = 0.153f;
    constexpr float LINE_HEIGHT = 0.03f;

    struct ColumnLook
    {
        const char* TitleName;
        const char* CellName;   // with the number of the line
        float X;
        float Width;
        unsigned TitleIDs;
    };

    // Indexed by CommodityByBaseColumn.
    const ColumnLook COLUMNS[COMMODITY_COLUMNS] = {
        {},
        {"CommodityByBasePriceTitle", "CommodityByBasePrice%d", -0.39f, 0.1f, IDS_PRICES},
        {"CommodityByBaseBaseTitle", "CommodityByBaseBase%d", -0.099f, 0.26f, IDS_BASE_NAMES},
        {"CommodityByBaseSystemTitle", "CommodityByBaseSystem%d", 0.176f, 0.2f, IDS_SYSTEM_NAMES},
        {"CommodityByBaseBuySellTitle", "CommodityByBuySellPrice%d", -0.272f, 0.1f, IDS_BASE_SELLS},
    };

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
                           "Infocard and trade route window of a commodity list every visited "
                           "base with its price and whether the base sells the commodity. false: "
                           "both lists are empty."),
        DecompExtended::IntList("Market", "hidden_base_name_ids", s_HiddenBaseNameIDs,
                              &s_HiddenBaseNameCount,
                              "261159, 261166, 261160, 60225, 60223, 196842, 196690, 196764, "
                              "196765, 196799",
                              DecompExtended::SIDE_CLIENT, "string id",
                              "Bases that are left out of the lists in the infocard and the trade "
                              "route window of a commodity, by the string ID of their name. Up to "
                              "64 values. Bases without a name are always left out.")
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

    // Bases that sell come first.
    bool IsListedByBuySell(const CommodityByBaseRow& a, const CommodityByBaseRow& b)
    {
        if (a.BaseSells != b.BaseSells)
            return a.BaseSells;
        return a.Price > b.Price;
    }

    bool IsListedByBase(const CommodityByBaseRow& a, const CommodityByBaseRow& b)
    {
        return _wcsicmp(a.BaseName.c_str(), b.BaseName.c_str()) < 0;
    }

    // The highest price comes first.
    bool IsListedByPrice(const CommodityByBaseRow& a, const CommodityByBaseRow& b)
    {
        if (a.Price != b.Price)
            return a.Price > b.Price;
        return IsListedByBase(a, b);
    }

    bool IsListedBySystem(const CommodityByBaseRow& a, const CommodityByBaseRow& b)
    {
        const int order = _wcsicmp(a.SystemName.c_str(), b.SystemName.c_str());
        if (order != 0)
            return order < 0;
        return IsListedByPrice(a, b);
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
std::vector<CommodityByBaseRow> BuildCommodityByBaseRows(GameArchetypeID archID)
{
    std::vector<CommodityByBaseRow> rows;
    if (!s_BasePriceList)
        return rows;

    for (const Universe::IBase* base = Universe::GetFirstBase(); base != nullptr;
         base = Universe::GetNextBase())
    {
        const WorldObjectID spaceObjectID = base->SpaceObjectID;
        const Universe::ISystem* system = Universe::GetSystem(base->SystemID);
        if (system == nullptr || spaceObjectID == NO_OBJECT_ID)
            continue;

        if (!IsCommodityByBaseListedName(base->StridName))
            continue;

        unsigned char visitFlags = GetPlayerVisitFlags((unsigned)spaceObjectID);
        visitFlags = (unsigned char)(visitFlags | base->SpaceObjectVisit);
        if ((visitFlags & VISIT_COMMODITIES) == 0)
            continue;

        const BaseData* data = BaseDataListGet()->GetBaseData(base->NicknameID);
        if (data == nullptr)
            continue;
        const std::map<TradeGoodID, MarketGoodInfo>* market = &data->Market;

        // A base without an entry buys the good at its normal price but does not sell it.
        const TradeGoodID goodID = Arch2Good(archID);
        int price = 0;
        bool baseSells = true;
        std::map<TradeGoodID, MarketGoodInfo>::const_iterator entry = market->find(goodID);
        if (entry != market->end())
        {
            price = (int)entry->second.Price;
            if (entry->second.MaxInventory == 0)
                baseSells = false;
        }
        else
        {
            const CGoodInfo* good = GoodList::FindByArchetype(archID);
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
        row.SystemName = GetIDsText((unsigned)system->GetStridName());
        row.BaseName = GetIDsText((unsigned)base->StridName);
        rows.push_back(row);
    }
    return rows;
}

// Retail: 0x00470040
void SortCommodityByBaseRows(std::vector<CommodityByBaseRow>& rows, CommodityByBaseColumn column)
{
    bool (*isListedBefore)(const CommodityByBaseRow&, const CommodityByBaseRow&) = nullptr;
    switch (column)
    {
    case COMMODITY_COLUMN_PRICE: isListedBefore = IsListedByPrice; break;
    case COMMODITY_COLUMN_BASE: isListedBefore = IsListedByBase; break;
    case COMMODITY_COLUMN_SYSTEM: isListedBefore = IsListedBySystem; break;
    case COMMODITY_COLUMN_BUY_SELL: isListedBefore = IsListedByBuySell; break;
    default: return;
    }
    std::stable_sort(rows.begin(), rows.end(), isListedBefore);
}

// Retail: 0x004704d0
void AppendCommodityTradeReport(RenderDisplayList* card, GameArchetypeID archID)
{
    std::vector<CommodityByBaseRow> rows = BuildCommodityByBaseRows(archID);
    SortCommodityByBaseRows(rows, COMMODITY_COLUMN_PRICE);

    const int count = (int)rows.size();
    for (int index = 0; index < count; ++index)
    {
        const CommodityByBaseRow& row = rows[index];

        std::wstring line =
            L"\n" + GroupedNumberText(row.Price, -1) + L" " + row.BaseName + L", " + row.SystemName;
        if (row.BaseSells)
            line += GetIDsText(IDS_BASE_SELLS_ITEM_SUFFIX);
        if (index == 0)
            line += GetIDsText(IDS_BEST_KNOWN_PRICE_SUFFIX);

        AppendTextMaybeXMLRdl(line.c_str(), (unsigned)line.size(), *card, false);
    }
}

CNNCommodityByBase::CNNCommodityByBase()
{
}

// Retail: 0x00470870
CNNCommodityByBase::~CNNCommodityByBase()
{
}

CWinControl* CNNCommodityByBase::CreateColumnText(CommodityByBaseColumn column, const char* name,
                                                  float y, const char* style, unsigned ids)
{
    const Vector position = {COLUMNS[column].X, y, 0.0f};
    CWinControl* const text = CreateTextControl(
        name, style, &position, nullptr, COLUMNS[column].Width, LINE_HEIGHT, ids, FONT_ALIGN_START,
        NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    text->SetClickable(true);
    return text;
}

void CNNCommodityByBase::Close()
{
    CWin3D::DeleteTree(this);
}

// Retail: 0x0046ef80
bool CNNCommodityByBase::Create(CWin3D* /*newParent*/, void* data)
{
    m_ArchID = (GameArchetypeID)reinterpret_cast<uintptr_t>(data);
    m_FirstRow = 0;
    m_SortColumn = COMMODITY_COLUMN_NONE;

    SetMesh(COMMODITY_BY_BASE_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    const Vector titlePosition = {-0.417f, 0.258f, 0.0f};
    CWinControl* const title = CreateTextControl(
        "CommodityByBaseTitle", "PageHeader", &titlePosition, nullptr, 0.837f, 0.06f, NO_TEXT,
        FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    std::wstring titleText = GetIDsText(IDS_TRADE_ROUTE_INFORMATION);
    if (m_ArchID != NO_ARCHETYPE_ID)
    {
        const Archetype::CEquipmentArchetype* const equip = Archetype::GetEquipment(m_ArchID);
        if (equip != nullptr)
            titleText += L" - " + GetIDsText((unsigned)equip->IDsName);
    }

    CharUpperW(titleText.data());
    title->SetText(titleText.c_str());

    {
        const Vector position = {0.401f, 0.237f, 0.0f};
        const Vector extents = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "CommodityByBaseCloseButton",
                                            COMMODITY_BY_BASE_CLOSE_MESH, nullptr, "ui_select_item",
                                            nullptr, &position, nullptr, &extents, IDS_TIP_CLOSE,
                                            NO_TOOL_TIP, NO_COMMAND);
    }

    for (int index = COMMODITY_COLUMN_PRICE; index < COMMODITY_COLUMNS; ++index)
    {
        const CommodityByBaseColumn column = (CommodityByBaseColumn)index;
        m_Titles[column] = CreateColumnText(column, COLUMNS[column].TitleName, TITLE_Y, "SubHeader",
                                            COLUMNS[column].TitleIDs);
        for (int line = 0; line < VISIBLE_ROWS; ++line)
        {
            char name[0xf0];
            FormatToBuffer(name, COLUMNS[column].CellName, line);
            m_Cells[line][column] = CreateColumnText(
                column, name, FIRST_LINE_Y - (float)line * LINE_HEIGHT, "ItemName", NO_TEXT);
        }
    }

    {
        const Vector position = {0.391f, 0.232f, -1.288f};
        m_Scroll = CreateUIScroll("CommodityByBaseScroll", &position, 0.019f, 0.406f, 0, 5, 3,
                                  WIN_VERTICAL);
    }

    m_Bases = BuildCommodityByBaseRows(m_ArchID);
    if (m_SortColumn != COMMODITY_COLUMN_PRICE)
    {
        m_SortColumn = COMMODITY_COLUMN_PRICE;
        SortCommodityByBaseRows(m_Bases, COMMODITY_COLUMN_PRICE);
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
    const int count = (int)m_Bases.size();

    int row = m_FirstRow;
    for (int line = 0; line < VISIBLE_ROWS; ++line, ++row)
    {
        CWinControl* const* const cells = m_Cells[line];
        for (int column = COMMODITY_COLUMN_PRICE; column < COMMODITY_COLUMNS; ++column)
        {
            if (row < count)
                cells[column]->ShowAndActivate();
            else
                cells[column]->HideAndDeactivate();
        }
        if (row >= count)
            continue;

        const CommodityByBaseRow& data = m_Bases[row];
        cells[COMMODITY_COLUMN_PRICE]->SetText(GroupedNumberText(data.Price, -1).c_str());
        cells[COMMODITY_COLUMN_BUY_SELL]->SetTextIDs(data.BaseSells ? IDS_TABLE_YES : IDS_TABLE_NO);
        cells[COMMODITY_COLUMN_BASE]->SetText(data.BaseName.c_str());
        cells[COMMODITY_COLUMN_SYSTEM]->SetText(data.SystemName.c_str());
    }

    const int extra = count - VISIBLE_ROWS;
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

// Retail: 0x0046f550
intptr_t CNNCommodityByBase::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                             uintptr_t value)
{
    if (event == WIN_NOTIFY_CLICK)
    {
        OnClick(sender);
    }
    else if (event == WIN_NOTIFY_SCROLL_VALUE && sender == m_Scroll)
    {
        m_FirstRow = (int)value;
        RefreshRows();
    }
    return 0;
}

void CNNCommodityByBase::OnClick(const CWinControl* sender)
{
    if (sender == m_CloseButton)
    {
        Close();
        HUDPostCommand(USER_INVENTORY, false);
        return;
    }

    const CommodityByBaseColumn column = FindColumn(sender);
    if (column != COMMODITY_COLUMN_NONE)
    {
        SortByColumn(column);
        return;
    }

    for (int line = 0; line < VISIBLE_ROWS; ++line)
    {
        if (std::find(std::begin(m_Cells[line]), std::end(m_Cells[line]), sender) !=
            std::end(m_Cells[line]))
        {
            ShowBaseOnMap(line);
            return;
        }
    }
}

CommodityByBaseColumn CNNCommodityByBase::FindColumn(const CWinControl* title) const
{
    for (int column = COMMODITY_COLUMN_PRICE; column < COMMODITY_COLUMNS; ++column)
    {
        if (title == m_Titles[column])
            return (CommodityByBaseColumn)column;
    }
    return COMMODITY_COLUMN_NONE;
}

void CNNCommodityByBase::SortByColumn(CommodityByBaseColumn column)
{
    if (m_SortColumn != column)
    {
        m_SortColumn = column;
        SortCommodityByBaseRows(m_Bases, column);
    }
    RefreshRows();
}

void CNNCommodityByBase::ShowBaseOnMap(int line)
{
    // Close deletes this window, so the id is read first.
    const WorldObjectID id = m_Bases[m_FirstRow + line].SpaceObjectID;
    Close();
    NavMapRequestFocus((unsigned)id, false);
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

    for (int column = COMMODITY_COLUMN_PRICE; column < COMMODITY_COLUMNS; ++column)
    {
        CWinControl* const title = m_Titles[column];
        ColorRGBA8 color = g_NNPaletteCyan;
        if (m_SortColumn == column)
            color = g_NNPaletteAmber;
        else if (title->HitTest(&ray))
            NNUIPulseBlend(&color);
        title->SetColourOverride(color, true);
    }

    for (CWinControl* const(&cells)[COMMODITY_COLUMNS] : m_Cells)
    {
        bool hovered = false;
        for (int column = COMMODITY_COLUMN_PRICE; column < COMMODITY_COLUMNS; ++column)
            hovered = hovered || cells[column]->HitTest(&ray);
        ColorRGBA8 color = g_NNPaletteCyan;
        if (hovered)
            NNUIPulseBlend(&color);
        for (int column = COMMODITY_COLUMN_PRICE; column < COMMODITY_COLUMNS; ++column)
            cells[column]->SetColourOverride(color, true);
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
