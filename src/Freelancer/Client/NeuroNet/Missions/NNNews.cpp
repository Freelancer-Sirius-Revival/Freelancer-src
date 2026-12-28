// The news window of a bar.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#include "NNNews.h"

#include "NeuroNet/Economy/BaseMarket.h"
#include "Common/Fonts/FontString.h"
#include "Core/Widescreen.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsStrings.h"
#include "KnowledgeMap.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/MirrorPropertyBucket.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/TextPane.h"
#include "Interface/Controls/NNStaticControl.h"

#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Fonts/IFont.h"
#include "Resources/StringIDs.h"
#include "Decomp/TextBuffer.h"

#include <list>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <windows.h>

namespace
{
    CWinfactory<CNNNews> s_NNNewsFactory("NN_News");

    char const NO_STRING_FOR_GOOD[] = "%s(%d) : *** WARNING: Failed to find string resource %d for good %s\n";
    char const VIDEO_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\NewsVendor\\NewsVendor.txm";

    char const NEWS_TICKER_STYLE[] = "NewsTicker";

    // See LoadNews.
    constexpr int SORT_PASS_COUNT = 4;
    constexpr float SINGLE_LINE_HEADLINE_DROP = 0.016f;
    constexpr int TICKER_ENTRY_CHARS = 0x100;
    constexpr std::size_t TICKER_MAX_CHARS = 0x400;
    constexpr std::size_t TICKER_MIN_CHARS = 128;  // the items are repeated up to this length
    constexpr float TICKER_WIDTH_FRACTION = 0.73125f;
    constexpr double TICKER_PIXELS_PER_SECOND = 50.0;
} // namespace

// Retail: 0x004a3ff0
CNNNews::CNNNews()
{
    m_OpenSound.Clear();
}

// Retail: 0x004a4110
CNNNews::~CNNNews()
{
    if (m_OpenSoundPlaying)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
}

CBarBoard::RowIcon CNNNews::GetNewsIcon(NewsBroadcastProperties const& item)
{
    static RowIcon const icons[] = {
        {HEADLINE_ICON_MESH, IDS_TIP_HEADLINE_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_missioncriticalnews.3db",
         IDS_TIP_MISSION_CRITICAL_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_worldnews.3db", IDS_TIP_WORLD_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_missionlead.3db", IDS_TIP_MISSION_LEAD_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_system.3db", IDS_TIP_SYSTEM_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_faction.3db", IDS_TIP_FACTION_NEWS},
        {"Interface\\NeuroNet\\NewsVendor\\NEWS_universe.3db", IDS_TIP_UNIVERSE_NEWS},
    };
    if ((unsigned)item.Icon < _countof(icons))
        return icons[item.Icon];
    return {HEADLINE_ICON_MESH, IDS_TIP_SELECT_NEWS_STORY};
}

void CNNNews::RevealSelected()
{
    // The server can remove the news of the base after the news button was shown.
    if (m_Selected < 0 || m_Selected >= (int)m_News.size())
        return;
    NewsBroadcastProperties const& item = m_News[m_Selected];
    KnowledgeMapRevealFmtStr(&item.Headline);
    KnowledgeMapRevealFmtStr(&item.Text);
}

void CNNNews::CreateRow(int row)
{
    NewsRow& controls = m_Rows[row];

    char name[NAME_CHARS];
    FormatToBuffer(name, "NewsHeadlineIcon%d", row);
    controls.Icon = CreateRowIcon(name, row);

    char boxName[NAME_CHARS];
    FormatToBuffer(name, "NewsHeadlineIconFrame%d", row);
    FormatToBuffer(boxName, "NewsHeadlineBox%d", row);
    CreateRowFrames(controls, row, name, boxName, 0.19f, IDS_TIP_SELECT_NEWS_STORY);

    FormatToBuffer(name, "NewsHeadlineHeadline%d", row);
    controls.HeadlinePosition = GetRowPosition(row) + Vector{-0.045f, 0.036f, 0.0f};
    controls.Headline = CreateTextControl(
        name, "NewsMission", &controls.HeadlinePosition, nullptr, 0.475f, 0.03f, NO_TEXT,
        FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    controls.Headline->GetFontString()->EnableMultiLine();
}

// Retail: 0x004a4250
bool CNNNews::Create(CWin3D* newParent, void* data)
{
    CreateBackground("NewsBackground");
    CreateFrames("NewsHeadlinesFrame", "NewsStoryFrame");
    CreateVideoScreen("NewsVideoFrame", "NewsVideoScreen", 0.24f);
    {
        Vector const position = m_BasePosition + Vector{-0.003f, 0.471f, 0.0f};
        CreateTextControl("NewsTitle", "PageHeader", &position, nullptr, 1.22f, 0.03f, IDS_NEWS,
                          FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    CreateCloseButton("NewsCloseButton", {0.591f, 0.461f, 0.0f}, {0.02f, 0.02f, 0.0f},
                      IDS_TIP_CLOSE_THE_NEWS_WINDOW);

    for (int row = 0; row < ROWS; ++row)
        CreateRow(row);
    CreateList("NewsHeadlineScroll");

    {
        Vector const position = m_BasePosition + Vector{0.105f, -0.342f, 0.0f};
        m_Ticker = CreateTextControl("NewsTicker", NEWS_TICKER_STYLE, &position, nullptr, 1.35f,
                                     0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
    }
    CreateStory("NewsStoryIcon", "NewsStoryText");
    {
        Vector const position = m_BasePosition + Vector{0.02f, -0.006f, 0.0f};
        m_StoryHeadline = CreateTextControl("NewsStoryHeadline", "Normal", &position, nullptr, 1.18f,
                                            0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                            TEXT_ANCHOR_CENTER);
    }

    DrawLayer = NN_LAYER_PANEL;
    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&Placement.translation);

    LoadNews();
    BuildTicker();
    RefreshRows();
    ShowSelected();
    RevealSelected();

    PushCancelHandler(0);
    if (m_OpenSoundPlaying)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    m_OpenSound.ID = CreateID("news_vendor_open");
    PlayClientSoundArch(LookupClientSoundArch(&m_OpenSound), nullptr,
                        nullptr, false);
    m_OpenSoundPlaying = true;

    return CWin3D::Create(newParent, data);
}

// Within a group the order of the base stays.
// Retail: 0x004a4fd0
void CNNNews::LoadNews()
{
    MirrorPropertyBucket<NewsBroadcastProperties> const* const bucket =
        GetClientLocationBaseNews(GetClientLocationCurrentBase());
    int count = 0;
    MetaNode<NewsBroadcastProperties>* node = nullptr;
    while (bucket->List.Traverse(node, true))
        ++count;

    m_News.clear();
    m_News.reserve((size_t)count);
    std::vector<bool> taken((size_t)count);

    for (int pass = 0; pass < SORT_PASS_COUNT; ++pass)
    {
        node = nullptr;
        for (int index = 0; index < count; ++index)
        {
            bucket->List.Traverse(node, true);
            if (taken[index])
                continue;
            NewsBroadcastProperties const& item = *node->Data;
            bool take = false;
            switch (pass)
            {
            case 0: take = item.Autoselect; break;
            case 1: take = (item.Icon == NEWS_ICON_CRITICAL); break;
            case 2: take = item.Breaking; break;
            default: take = true; break;
            }
            if (!take)
                continue;
            m_News.push_back(item);
            taken[index] = true;
        }
    }

    m_ScrollOffset = 0;
    m_Selected = 0;
    m_Scroll->SetScrollRange(0, (int)m_News.size() - 1);
}

// Retail: 0x004a5270
void CNNNews::RefreshRows()
{
    for (int row = 0; row < ROWS; ++row)
    {
        int const index = m_ScrollOffset + row;
        if (index < (int)m_News.size())
        {
            ShowHeadline(m_Rows[row], m_News[index]);
            m_Rows[row].SetLit(index == m_Selected);
        }
        else
        {
            ClearRow(m_Rows[row]);
        }
    }
}

void CNNNews::ShowHeadline(NewsRow& row, NewsBroadcastProperties const& item)
{
    EnableRow({row.Icon, row.IconFrame, row.Box, row.Headline}, true);

    RowIcon const icon = GetNewsIcon(item);
    row.Icon->SetMesh(icon.Mesh, nullptr);
    row.IconFrame->SetToolTipIDs(icon.ToolTipIDs);

    wchar_t buffer[0x400];
    item.Headline.Sprintf(buffer, (int)_countof(buffer));
    row.Headline->SetText(buffer);
    Vector position = row.HeadlinePosition;
    if (row.Headline->GetFontString()->ChildCount() < 2)
        position.y -= SINGLE_LINE_HEADLINE_DROP;
    row.Headline->SetOwnOffset(position);
}

void CNNNews::ClearRow(NewsRow& row)
{
    EnableRow({row.Icon, row.IconFrame, row.Box, row.Headline}, false);
    row.Icon->SetMesh(HEADLINE_ICON_MESH, nullptr);
    row.Box->SetTextIDs(NO_TEXT);
    row.Headline->SetTextIDs(NO_TEXT);
}

// Retail: 0x004a5580
void CNNNews::ShowSelected()
{
    // See RevealSelected.
    if (m_Selected == -1 || m_Selected >= (int)m_News.size())
        return;

    wchar_t buffer[0x1000];
    NewsBroadcastProperties const& item = m_News[m_Selected];
    item.Headline.Sprintf(buffer, (int)_countof(buffer));
    m_StoryHeadline->SetText(buffer);

    item.Text.Sprintf(buffer, (int)_countof(buffer));
    SetPaneText(m_StoryText, buffer);

    ShowPicture(item.GetLogoTexture(), VIDEO_TEXTURE_LIBRARY);
    ShowStoryIcon(GetNewsIcon(item));
}

// An entry that does not fit is left out.
void CNNNews::AddTickerEntry(std::wstring const& entry)
{
    std::wstring const text = entry + L" --- ";
    if (m_TickerText.length() + text.length() < TICKER_MAX_CHARS)
        m_TickerText += text;
}

void CNNNews::AddTickerPrice(TradeGoodID goodID, int price)
{
    CGoodInfo const* const good = GoodList::FindByID(goodID);
    if (price <= 0 || good->IDsName == 0)
        return;

    wchar_t name[TICKER_ENTRY_CHARS];
    if (GetIDsStringWWithRawFallback((unsigned)good->IDsName, name, TICKER_ENTRY_CHARS) == 0)
    {
        IDString goodName;
        goodName.ID = (unsigned)good->ID;
        g_Fdump(FDUMP_WARNING, NO_STRING_FOR_GOOD, __FILE__, __LINE__, good->IDsName, goodName.GetLogString());
    }
    std::wstring entry = name;
    for (wchar_t& character : entry)
        character = (wchar_t)towupper(character);
    AddTickerEntry(entry + L" " + std::to_wstring(price));
}

// Retail: 0x004a5890
void CNNNews::BuildTicker()
{
    ClientMarket const* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, GOOD_CATEGORY_COMMODITY);

    m_TickerText.clear();
    do
    {
        for (NewsBroadcastProperties const& item : m_News)
        {
            if (!item.Breaking)
                continue;
            wchar_t headline[TICKER_ENTRY_CHARS];
            item.Headline.Sprintf(headline, TICKER_ENTRY_CHARS);
            AddTickerEntry(headline);
        }

        for (ClientMarketGood const* const good : goods)
        {
            TransactionType const type = good->Info.Type;
            if (type == TRANSACTION_SALE_ONLY || type == TRANSACTION_BUY_AND_SELL)
                AddTickerPrice(good->Info.GoodID, (int)floor(ClientMarketGetPrice(market, good->Info.GoodID)));
        }
    } while (!m_TickerText.empty() && m_TickerText.length() < TICKER_MIN_CHARS);

    m_TickerWidths.assign(m_TickerText.length(), 0);
    int const width =
        FindMenuFontImp(NEWS_TICKER_STYLE)
            ->GetCharWidths(m_TickerText.c_str(), (int)m_TickerText.length(), m_TickerWidths.data());
    // Update would not find the character at the left edge.
    if (width <= 0 && !m_TickerText.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the font of the text style %s has no character with a width; the "
                "news ticker stays empty\n",
                __FILE__, __LINE__, NEWS_TICKER_STYLE);
        m_TickerText.clear();
    }

    TickerShow(0, 0.0f);
}

// Retail: 0x004a5ca0
void CNNNews::TickerShow(int start, float offset)
{
    if (m_TickerText.empty())
        return;

    double x = -offset;
    // Not in Freelancer 1.1: the ticker keeps its width on a wide screen.
    double const limit = WidescreenEquivalentSurfaceWidth() * TICKER_WIDTH_FRACTION;

    int count = 0;
    do
    {
        int const index = (count + start) % (int)m_TickerText.length();
        if (count >= TICKER_VIEW_CHARS)
            break;
        if (x >= limit)
            break;
        m_TickerView[count] = m_TickerText[index];
        x += m_TickerWidths[index];
        ++count;
    } while (count < (int)m_TickerText.length());

    m_TickerView[count] = L'\0';
    float const overhang = (float)(x - limit);
    m_Ticker->SetText(m_TickerView);
    m_Ticker->SetTrim(offset, overhang);
}

// Retail: 0x004a5d80
void CNNNews::Draw()
{
    SetDrawLayers();
    CWireStaticControl::JoinColumn(m_Rows, ROWS, &NewsRow::Box);

    CWinControl::Draw();
    NNMontageFlushButtons();
    ButtonMontageEnsure();
}

// Retail: 0x004a5e50
void CNNNews::Update()
{
    if (!m_TickerText.empty())
    {
        m_TickerScroll =
            (float)(GetClientFrameTimeCapped() * TICKER_PIXELS_PER_SECOND + m_TickerScroll);

        while (m_TickerScroll >= m_TickerWidths[m_TickerIndex])
        {
            m_TickerScroll -= m_TickerWidths[m_TickerIndex];
            ++m_TickerIndex;
            if (m_TickerIndex >= (int)m_TickerText.length())
                m_TickerIndex = 0;
        }

        // The text moves by whole pixels.
        float const offset = (float)floor(m_TickerScroll + 0.5);
        TickerShow(m_TickerIndex, offset);
    }
    CWin3D::Update();
}
