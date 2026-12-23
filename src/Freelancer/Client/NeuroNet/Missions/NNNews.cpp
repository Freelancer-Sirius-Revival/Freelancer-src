// The news window of a bar.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#include "NNNews.h"

#include "NeuroNet/Economy/BaseMarket.h"
#include "Common/Fonts/FontString.h"
#include "Core/Widescreen.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "KnowledgeMap.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/MirrorPropertyBucket.h"
#include "GameFlow/NavBar.h"
#include "Common/MiscUtil.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"

#include "DALib/DALib.h"
#include "Common/GoodList.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/Fonts/IFont.h"
#include "Shading/Shading.h"
#include "Resources/StringIDs.h"
#include "Decomp/BitCast.h"

#include <list>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <windows.h>

CWinfactory<CNNNews> g_NNNewsFactory("NN_News");

namespace
{
    char const NO_MATERIAL_IN_NEWS_VENDOR[] = "%s(%d) : *** ERROR: Cannot find material %s in News Vendor";
    char const NO_STRING_FOR_GOOD[] = "%s(%d) : *** WARNING: Failed to find string resource %d for good %s\n";
    char const VIDEO_MATERIAL_NAME[] = "MV_vidmaterial";
    char const VIDEO_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\NewsVendor\\NewsVendor.txm";
    char const VIDEO_SCREEN_MESH[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
    char const HEADLINE_ICON_MESH[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    char const* s_NewsTickerStyle = "NewsTicker";

    // Indexed by the category of the news, as are the tool tips.
    char const* const NEWS_ICON_MESHES[NEWS_ICON_COUNT] = {
        HEADLINE_ICON_MESH,
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missioncriticalnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_worldnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missionlead.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_system.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_faction.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_universe.3db",
    };
    int const NEWS_ICON_IDS[NEWS_ICON_COUNT] = {
        IDS_TIP_HEADLINE_NEWS, IDS_TIP_MISSION_CRITICAL_NEWS, IDS_TIP_WORLD_NEWS,
        IDS_TIP_MISSION_LEAD_NEWS, IDS_TIP_SYSTEM_NEWS, IDS_TIP_FACTION_NEWS,
        IDS_TIP_UNIVERSE_NEWS};
    int const NEWS_DEFAULT_ICON_IDS = 0x42b;

    constexpr int ROW_CONTROL_COUNT = 4;
    // See LoadNews.
    constexpr int SORT_PASS_COUNT = 4;
    constexpr float SINGLE_LINE_HEADLINE_DROP = 0.016f;
    constexpr int TICKER_BUFFER_CHARS = 0x400;
    constexpr int TICKER_MIN_CHARS = 128;  // the items are repeated up to this length
    constexpr float TICKER_WIDTH_FRACTION = 0.73125f;
    constexpr double TICKER_PIXELS_PER_SECOND = 50.0;

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    // An unknown category gets the headline icon.
    void NewsIconFor(unsigned category, char const** outPath, int* outIDs)
    {
        *outPath = NEWS_ICON_MESHES[0];
        *outIDs = NEWS_DEFAULT_ICON_IDS;
        if (category < (unsigned)NEWS_ICON_COUNT)
        {
            *outPath = NEWS_ICON_MESHES[category];
            *outIDs = NEWS_ICON_IDS[category];
        }
    }
} // namespace

// Retail: 0x004a3ff0
CNNNews::CNNNews()
    : m_TickerScroll(0.0f)
    , m_TickerIndex(0)
    , m_VideoTexture(nullptr)
    , m_ScrollOffset(0)
    , m_Selected(0)
    , m_Hovered(-1)
    , m_Clicked(0)
    , m_OpenSoundPlaying(false)
{
    m_OpenSound.Clear();
    m_VideoMaterial.Reset();
}

// Retail: 0x004a4110
CNNNews::~CNNNews()
{
    if (m_OpenSoundPlaying)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    MallocStrfree(&m_VideoTexture);
    m_VideoMaterial.Release();
    m_VideoMaterial.Reset();
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup);
}

// Null for a row that is not visible.
CWinControl* CNNNews::RowControl(CWinControl* const (&column)[NEWS_ROWS], int row)
{
    if (row < 0 || row >= NEWS_ROWS)
        return nullptr;
    return column[row];
}

// A place named in the headline or the text becomes known.
void CNNNews::RevealSelected()
{
    // The server can remove the news of the base after the news button was shown.
    if (m_Selected < 0 || m_Selected >= (int)m_News.size())
        return;
    NewsBroadcastProperties const& item = m_News[m_Selected];
    KnowledgeMapRevealFmtStr(&item.Headline);
    KnowledgeMapRevealFmtStr(&item.Text);
}

// Retail: 0x004a4250
bool CNNNews::Create(CWin3D* newParent, void* data)
{
    HalfExtents = {0.43f, 0.3f, 0.0f};
    m_HitOffset = {0.0f, 0.033f, -1.0f};
    m_BasePosition = {0.0f, -0.1f, -1.498f};
    float const x = m_BasePosition.x;
    float const y = m_BasePosition.y;
    float const z = m_BasePosition.z;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    {
        Vector const position = {x + 0.0f, y + 0.0f, z + 0.0f};
        m_Background = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "NewsBackground", "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp", &position,
            nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + -0.215f, y + 0.217f, z + 0.0f};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "NewsHeadlinesFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineframe.3db",
            &position, nullptr, &zero, &zero);
    }
    {
        Vector const position = {x - 0.006f, y - 0.149f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "NewsStoryFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_textframe.3db", &position,
            nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + 0.364f, y + 0.24f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "NewsVideoFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_videowindow.3db", &position,
            nullptr, &zero, &zero);
    }
    {
        Vector const position = {x - 0.003f, y + 0.471f, z};
        CreateTextControl("NewsTitle", "PageHeader", &position, nullptr, 1.22f, 0.03f, 2.0f,
                          IDS_NEWS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
    m_MaterialGroup = MiscUtilLoadMaterialLibrary(VIDEO_SCREEN_MESH);
    {
        Vector const position = {x + 0.364f, y + 0.24f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "NewsVideoScreen", VIDEO_SCREEN_MESH, &position, nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + 0.591f, y + 0.461f, z};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "NewsCloseButton",
                                            "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                            "ui_select_item", nullptr, &position, nullptr, &half,
                                            IDS_TIP_CLOSE_THE_NEWS_WINDOW, NO_TOOL_TIP, NO_COMMAND);
    }

    Vector const top = {x - 0.39f, y + 0.36f, z};
    char name[0x100];
    for (int row = 0; row < NEWS_ROWS; ++row)
    {
        Vector const rowPos = {top.x, top.y - (float)row * 0.0615f, top.z};

        sprintf(name, "NewsHeadlineIcon%d", row);
        {
            Vector const position = rowPos + Vector{-0.125f, 0.0f, 0.0f};
            m_HeadlineIcons[row] = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name, HEADLINE_ICON_MESH,
                &position, nullptr, &zero, &zero);
        }
        sprintf(name, "NewsHeadlineIconFrame%d", row);
        {
            Vector const position = rowPos + Vector{-0.125f, 0.0f, 0.0f};
            Vector const half = {0.03f, 0.03f, 0.0f};
            m_IconFrames[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &position, &half, IDS_TIP_SELECT_NEWS_STORY,
                                                        NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "NewsHeadlineBox%d", row);
        {
            Vector const position = rowPos + Vector{0.19f, 0.0f, 0.0f};
            Vector const half = {0.245f, 0.031f, 0.0f};
            m_HeadlineBoxes[row] = CreateWireButtonControl(
                WIRE_FLAGS_NONE, name, nullptr, &position, &half, IDS_TIP_SELECT_NEWS_STORY,
                NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "NewsHeadlineHeadline%d", row);
        {
            m_HeadlinePositions[row] = rowPos + Vector{-0.045f, 0.036f, 0.0f};
            m_Headlines[row] = CreateTextControl(
                name, "NewsMission", &m_HeadlinePositions[row], nullptr, 0.475f, 0.03f, 1.5f,
                NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        }
        {
            FontString* const text = m_Headlines[row]->GetFontString();
            text->EnableMultiLine();
        }
    }

    {
        Vector const position = {x + 0.09f, y + 0.397f, z};
        m_Scroll = CreateUIScroll("NewsHeadlineScroll", &position, 0.019f, 0.317f, 0, 5, NEWS_ROWS,
                                  WIN_VERTICAL);
    }
    {
        Vector const position = {x + 0.105f, y - 0.342f, z};
        m_Ticker = CreateTextControl("NewsTicker", s_NewsTickerStyle, &position, nullptr, 1.35f,
                                     0.03f, 2.7f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {-0.535f, -0.111f, m_BasePosition.z};
        Vector const half = {0.03f, 0.03f, 0.0f};
        m_StoryIcon = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                          "NewsStoryIcon", HEADLINE_ICON_MESH, &position, nullptr,
                                          &half, &zero);
    }
    sprintf(name, "NewsStoryHeadline");
    {
        Vector const position = {x + 0.02f, y - 0.006f, z};
        m_StoryHeadline = CreateTextControl(name, "Normal", &position, nullptr, 1.18f, 0.03f, 1.8f,
                                            NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                            TEXT_ANCHOR_CENTER);
    }
    {
        Vector const position = {x - 0.556f, y - 0.051f, z};
        m_StoryText = CreateRichTextWin("NewsStoryText", 1.08f, 0.27f, &position,
                                        RICH_TEXT_AUTO_SCROLLBAR);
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
    MirrorPropertyBucket<NewsBroadcastProperties>* const bucket =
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
    wchar_t buffer[0x400];
    int row = 0;
    for (int index = m_ScrollOffset; index < (int)m_News.size(); ++index)
    {
        NewsBroadcastProperties const& item = m_News[index];
        CWinControl* const controls[ROW_CONTROL_COUNT] = {m_HeadlineIcons[row], m_IconFrames[row], m_HeadlineBoxes[row],
                                         m_Headlines[row]};

        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Enable();
        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Show();

        char const* path = nullptr;
        int ids = 0;
        NewsIconFor(item.Icon, &path, &ids);
        m_HeadlineIcons[row]->SetMesh(path, nullptr);
        m_IconFrames[row]->SetToolTipIDs(ids);

        item.Headline.Sprintf(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
        m_Headlines[row]->SetText(buffer);

        Vector moved = m_HeadlinePositions[row];
        unsigned const lines = (unsigned)(
            (m_Headlines[row]->GetFontString())->ChildCount());
        if (lines < 2)
            moved.y -= SINGLE_LINE_HEADLINE_DROP;
        m_Headlines[row]->SetOwnOffset(moved);

        bool const selected = index == m_Selected;
        m_IconFrames[row]->SetLit(selected);
        m_HeadlineBoxes[row]->SetLit(selected);

        ++row;
        if (row >= NEWS_ROWS)
            return;
    }

    for (; row < NEWS_ROWS; ++row)
    {
        CWinControl* const controls[ROW_CONTROL_COUNT] = {m_HeadlineIcons[row], m_IconFrames[row], m_HeadlineBoxes[row],
                                         m_Headlines[row]};
        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Disable();
        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Hide();
        m_HeadlineIcons[row]->SetMesh(NEWS_ICON_MESHES[0], nullptr);
        m_HeadlineBoxes[row]->SetTextIDs(NO_TEXT);
        m_Headlines[row]->SetTextIDs(NO_TEXT);
    }
}

// Retail: 0x004a5580
void CNNNews::ShowSelected()
{
    // See RevealSelected.
    if (m_Selected == -1 || m_Selected >= (int)m_News.size())
        return;

    wchar_t buffer[0x1000];
    NewsBroadcastProperties const& item = m_News[m_Selected];
    item.Headline.Sprintf(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    m_StoryHeadline->SetText(buffer);

    item.Text.Sprintf(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    {
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(buffer, (unsigned)wcslen(buffer), text, false);
        m_StoryText->SetScrollOrigin(0, 0);
        m_StoryText->ClearContent();
        m_StoryText->AppendContent(text);

        char const* const texture = m_News[m_Selected].GetLogoTexture();
        if (m_VideoTexture == nullptr || strcmp(texture, m_VideoTexture) != 0)
        {
            MallocStrfree(&m_VideoTexture);
            m_VideoMaterial.Release();
            m_VideoTexture = nullptr;
            m_VideoMaterial.Reset();
            MallocStrcpy(&m_VideoTexture, texture);
            if (!m_VideoMaterial.Init(VIDEO_MATERIAL_NAME))
                g_Fdump(FDUMP_ERROR, NO_MATERIAL_IN_NEWS_VENDOR, __FILE__, __LINE__, VIDEO_MATERIAL_NAME);
            m_VideoMaterial.Swap(m_VideoTexture, VIDEO_TEXTURE_LIBRARY);
        }

        char const* path = nullptr;
        int ids = 0;
        NewsIconFor(item.Icon, &path, &ids);
        m_StoryIcon->SetMesh(path, nullptr);
        m_StoryIcon->SetToolTipIDs(ids);
    }
}

// Retail: 0x004a5890
void CNNNews::BuildTicker()
{
    wchar_t tickerBuffer[TICKER_BUFFER_CHARS];
    wchar_t part[0x100];
    wchar_t space[0x100];
    wchar_t separator[0x100];
    wchar_t number[0x100];
    tickerBuffer[0] = L'\0';
    int total = 0;

    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, GOOD_CATEGORY_COMMODITY);

    do
    {
        for (NewsBroadcastProperties const& item : m_News)
        {
            if (!item.Breaking)
                continue;
            item.Headline.Sprintf(part, (int)(sizeof(part) / sizeof(part[0])));
            wcscpy(space, L" --- ");
            int const length = (int)wcslen(space) + (int)wcslen(part) + total;
            if (length >= TICKER_BUFFER_CHARS)
                continue;
            wcscat(tickerBuffer, part);
            wcscat(tickerBuffer, space);
            total = length;
        }

        for (ClientMarketGood const* const entry : goods)
        {
            int const type = (int)entry->Info.Type;
            if (type != TRANSACTION_SALE_ONLY && type != TRANSACTION_BUY_AND_SELL)
                continue;
            unsigned const goodID = entry->Info.GoodID;
            int const price = (int)floor(ClientMarketGetPrice(market, goodID));
            CGoodInfo const* const good = GoodList::FindByID(goodID);
            if (price <= 0)
                continue;
            if (good->IDsName == 0)
                continue;
            if (GetIDsStringWWithRawFallback((unsigned)good->IDsName, part,
                                             (int)(sizeof(part) / sizeof(part[0]))) == 0)
            {
                IDString goodName; // the good's nickname id
                goodName.ID = good->ID;
                g_Fdump(FDUMP_WARNING, NO_STRING_FOR_GOOD, __FILE__, __LINE__, good->IDsName,
                      goodName.GetLogString());
            }
            for (size_t charValue = 0; charValue < wcslen(part); ++charValue)
                part[charValue] = (wchar_t)towupper(part[charValue]);
            wcscpy(space, L" ");
            _itow(price, number, 10);
            wcscpy(separator, L" --- ");
            int const length = (int)wcslen(separator) + (int)wcslen(number) +
                               (int)wcslen(space) + (int)wcslen(part) + total;
            if (length >= TICKER_BUFFER_CHARS)
                continue;
            wcscat(tickerBuffer, part);
            wcscat(tickerBuffer, space);
            wcscat(tickerBuffer, number);
            wcscat(tickerBuffer, separator);
            total = length;
        }
    } while (total != 0 && total < TICKER_MIN_CHARS);

    m_TickerText = tickerBuffer;
    m_TickerWidths.assign(m_TickerText.length(), 0);
    int const width =
        FindMenuFontImp(s_NewsTickerStyle)
            ->GetCharWidths(m_TickerText.c_str(), (int)m_TickerText.length(), m_TickerWidths.data());
    // Update would not find the character at the left edge.
    if (width <= 0 && !m_TickerText.empty())
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the font of the text style %s has no character with a width; the "
                "news ticker stays empty\n",
                __FILE__, __LINE__, s_NewsTickerStyle);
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
        if (!(x < limit))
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
    // A row that is clicked is drawn over the one under the cursor.
    int const selectedRow = m_Selected - m_ScrollOffset;
    int const hoveredRow = m_Hovered - m_ScrollOffset;
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
    {
        child->DrawLayer = NN_LAYER_PANEL;
        if (m_Hovered >= 0)
        {
            CWinControl const* const control = child->AsWinControl();
            if (control == RowControl(m_IconFrames, hoveredRow) ||
                control == RowControl(m_HeadlineBoxes, hoveredRow))
                child->DrawLayer = NN_LAYER_HOVERED_ROW;
        }
        if (m_Clicked < 0)
            continue;

        CWinControl const* const control = child->AsWinControl();
        if (control == RowControl(m_IconFrames, selectedRow) ||
            control == RowControl(m_HeadlineBoxes, selectedRow))
            child->DrawLayer = NN_LAYER_CLICKED_ROW;
    }

    CWireStaticControl::JoinColumn(m_HeadlineBoxes, NEWS_ROWS);
    m_Background->DrawLayer = NN_LAYER_BACKGROUND;
    m_StoryText->DrawLayer = NN_LAYER_DETAIL_TEXT;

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

// Retail: 0x004a4d60
intptr_t CNNNews::SetProperty(int msg, uintptr_t control, uintptr_t scrollValue)
{
    switch (msg)
    {
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        CWin3D::DeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        if (msg == WIN_NOTIFY_SCROLL_VALUE && control == PointerArg(m_Scroll) &&
            (int)scrollValue != m_ScrollOffset)
        {
            m_ScrollOffset = (int)scrollValue;
            RefreshRows();
        }

        int row = 0;
        for (; row < NEWS_ROWS; ++row)
        {
            int const item = m_ScrollOffset + row;
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_Hovered = item;
            else if (m_Hovered == item)
                m_Hovered = -1;
            if (control == PointerArg(m_IconFrames[row]) ||
                control == PointerArg(m_HeadlineBoxes[row]))
                break;
        }
        if (row == NEWS_ROWS)
            return 0;

        if (control != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetHighlighted(msg == WIN_NOTIFY_HIGHLIGHT);
        if (control != PointerArg(m_HeadlineBoxes[row]))
            m_HeadlineBoxes[row]->SetHighlighted(msg == WIN_NOTIFY_HIGHLIGHT);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        if (control == PointerArg(m_CloseButton))
        {
            CNavBar::CloseBarService(false);
            CWin3D::DeleteTree(this);
            return 0;
        }

        // A click on another control selects the row above the first visible one.
        m_Clicked = -1;
        for (int row = 0; row < NEWS_ROWS; ++row)
        {
            if (control == PointerArg(m_IconFrames[row]) ||
                control == PointerArg(m_HeadlineBoxes[row]))
            {
                m_Clicked = row;
                break;
            }
        }
        m_Selected = m_ScrollOffset + m_Clicked;
        RefreshRows();
        ShowSelected();
        RevealSelected();
        return 0;
    }
    default:
        return 0;
    }
}

// Retail: 0x004a5f40
bool CNNNews::OnEvent(unsigned msgID)
{
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
    return true;
}
