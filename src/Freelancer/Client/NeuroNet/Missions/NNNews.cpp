// The news vendor window: loading and sorting the news, Create, update, drawing, the ticker and
// the button handling. See NNNews.h.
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

// Helpers local to this file.
namespace
{
    char const NO_MATERIAL_IN_NEWS_VENDOR[] = "%s(%d) : *** ERROR: Cannot find material %s in News Vendor";
    char const NO_STRING_FOR_GOOD[] = "%s(%d) : *** WARNING: Failed to find string resource %d for good %s\n";
    char const VIDEO_MATERIAL_NAME[] = "MV_vidmaterial";
    char const VIDEO_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\NewsVendor\\NewsVendor.txm";
    char const VIDEO_SCREEN_MESH[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
    char const HEADLINE_ICON_MESH[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    // The ticker's text style and the font whose character widths BuildTicker takes. Nothing
    // writes it.
    char const* s_NewsTickerStyle = "NewsTicker";

    // The seven paths Create stores into m_IconPaths, in that order.
    char const* const NEWS_ICON_MESHES[NEWS_ICON_COUNT] = {
        HEADLINE_ICON_MESH,
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missioncriticalnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_worldnews.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_missionlead.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_system.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_faction.3db",
        "Interface\\NeuroNet\\NewsVendor\\NEWS_universe.3db",
    };
    // The seven tooltip ids Create stores into m_IconIDs.
    int const NEWS_ICON_IDS[NEWS_ICON_COUNT] = {0x4ae, 0x4af, 0x4b0, 0x4b1, 0x67c, 0x67d, 0x67e};
    // The tooltip of an unknown category.
    int const NEWS_DEFAULT_ICON_IDS = 0x42b;

    // The original has three copies of a header float constant here (-0.6f, -0.6f, 0.6f) that
    // nothing reads.

    // The controls of one headline row: icon, icon frame, headline box, headline.
    constexpr int ROW_CONTROL_COUNT = 4;
    // LoadNews's passes: Autoselect, critical, breaking, the rest.
    constexpr int SORT_PASS_COUNT = 4;
    // How far a headline of one line moves down, so that it sits in the middle of its box.
    constexpr double SINGLE_LINE_HEADLINE_DROP = 0.016;
    // The ticker text's buffer, and the length BuildTicker repeats the items up to.
    constexpr int TICKER_BUFFER_CHARS = 0x400;
    constexpr int TICKER_MIN_CHARS = 128;
    // The ticker's visible width as a fraction of the (4:3 equivalent) surface width.
    constexpr float TICKER_WIDTH_FRACTION = 0.73125f;
    constexpr double TICKER_PIXELS_PER_SECOND = 50.0;

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }
} // namespace

// The icon of a news category for RefreshRows and ShowSelected; unsigned compare.
void CNNNews::NewsIconFor(unsigned category, char const** outPath, int* outIDs) const
{
    *outPath = m_IconPaths[0];
    *outIDs = NEWS_DEFAULT_ICON_IDS;
    if (category < m_IconPathCount)
    {
        *outPath = m_IconPaths[category];
        *outIDs = m_IconIDs[category];
    }
}

// Retail: 0x004a3ff0
CNNNews::CNNNews()
    : m_ResultCallback(nullptr)
    , m_ResultContext(nullptr)
    , m_TickerText(nullptr)
    , m_TickerWidths(nullptr)
    , m_TickerLength(0)
    , m_TickerScroll(0.0f)
    , m_TickerIndex(0)
    , m_VideoTexture(nullptr)
    , m_ScrollOffset(0)
    , m_Selected(0)
    , m_News(nullptr)
    , m_NewsCount(0)
    , m_IconPaths(nullptr)
    , m_IconPathCount(0)
    , m_Hovered(-1)
    , m_Clicked(0)
    , m_OpenSoundPlaying(0)
{
    // m_MaterialGroup is not written.
    m_OpenSound.Clear();
    m_VideoMaterial.Reset();
}

// Retail: 0x004a4110
CNNNews::~CNNNews()
{
    if (m_OpenSoundPlaying != 0)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    delete[] m_News;
    ::operator delete(static_cast<void*>(m_IconPaths));
    free(m_TickerText);
    ::operator delete(static_cast<void*>(m_TickerWidths));
    m_TickerText = nullptr;
    m_TickerWidths = nullptr;
    m_TickerLength = 0;
    MallocStrfree(&m_VideoTexture);
    m_VideoMaterial.Release();
    m_VideoTexture = nullptr;
    m_VideoMaterial.Reset();
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup);
    m_MaterialGroup = -1;
}

// The control of a visible row (0..4) in one of the row columns; null for a row outside them,
// which no child of the window is.
CWinControl* CNNNews::RowControl(CWinControl* const (&column)[NEWS_ROWS], int row)
{
    if (row < 0 || row >= NEWS_ROWS)
        return nullptr;
    return column[row];
}

// Reading a story reveals objects named in its headline or body.
void CNNNews::RevealSelected()
{
    // The selection lies past the list when the base has no news left: the server can remove
    // news after the NavBar showed the news button.
    if (m_Selected < 0 || m_Selected >= m_NewsCount)
        return;
    NewsBroadcastProperties const& item = m_News[m_Selected];
    KnowledgeMapRevealFmtStr(&item.Headline);
    KnowledgeMapRevealFmtStr(&item.Text);
}

// Select and reveal the first story when the window opens, before the player clicks a headline.
// Retail: 0x004a4250
bool CNNNews::Create(CWin3D* newParent, void* data)
{
    // Extents, hit offset and the base position.
    HalfExtents = {0.43f, 0.3f, 0.0f};
    m_HitOffset = {0.0f, 0.033f, -1.0f};
    m_BasePosition = {0.0f, -0.1f, -1.498f};
    float const x = m_BasePosition.x;
    float const y = m_BasePosition.y;
    float const z = m_BasePosition.z;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    // A zero offset is added here.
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

    float const top[3] = {x - 0.39f, y + 0.36f, z};
    char name[0x100];
    for (int row = 0; row < NEWS_ROWS; ++row)
    {
        // Stored once as float; the product and the difference are exact in double.
        float const rowY = (float)((double)top[1] -
                                              (double)row * (double)0.0615f);

        sprintf(name, "NewsHeadlineIcon%d", row);
        {
            Vector const position = {top[0] - 0.125f, rowY, top[2]};
            m_HeadlineIcons[row] = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name, HEADLINE_ICON_MESH,
                &position, nullptr, &zero, &zero);
        }
        sprintf(name, "NewsHeadlineIconFrame%d", row);
        {
            Vector const position = {top[0] - 0.125f, rowY, top[2]};
            Vector const half = {0.03f, 0.03f, 0.0f};
            m_IconFrames[row] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &position, &half, IDS_TIP_SELECT_NEWS_STORY,
                                                        NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "NewsHeadlineBox%d", row);
        {
            Vector const position = {top[0] + 0.19f, rowY, top[2]};
            Vector const half = {0.245f, 0.031f, 0.0f};
            m_HeadlineBoxes[row] = CreateWireButtonControl(
                WIRE_FLAGS_NONE, name, nullptr, &position, &half, IDS_TIP_SELECT_NEWS_STORY,
                NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "NewsHeadlineHeadline%d", row);
        {
            m_HeadlinePositions[row].x = top[0] - 0.045f;
            m_HeadlinePositions[row].y = rowY + 0.036f;
            m_HeadlinePositions[row].z = top[2];
            m_Headlines[row] = CreateTextControl(
                name, "NewsMission", &m_HeadlinePositions[row], nullptr, 0.475f, 0.03f, 1.5f,
                NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        }
        // The headline goes multi-line.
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
    // Fixed x / y, the base's z.
    {
        Vector const position = {-0.535f, -0.111f, m_BasePosition.z};
        Vector const half = {0.03f, 0.03f, 0.0f};
        m_StoryIcon = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                          "NewsStoryIcon", HEADLINE_ICON_MESH, &position, nullptr,
                                          &half, &zero);
    }
    // The name goes through the buffer first.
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

    m_IconPathCount = NEWS_ICON_COUNT;
    m_IconPaths = static_cast<char const**>(::operator new(NEWS_ICON_COUNT * sizeof(char const*)));
    for (int index = 0; index < NEWS_ICON_COUNT; ++index)
        m_IconPaths[index] = NEWS_ICON_MESHES[index];
    for (int index = 0; index < NEWS_ICON_COUNT; ++index)
        m_IconIDs[index] = NEWS_ICON_IDS[index];

    LoadNews();
    BuildTicker();
    RefreshRows();
    ShowSelected();
    RevealSelected();

    // The open sound is stopped if it is still going, then (re)started.
    PushCancelHandler(0);
    if (m_OpenSoundPlaying != 0)
        StopClientSoundArch(LookupClientSoundArch(&m_OpenSound));
    m_OpenSound.ID = CreateID("news_vendor_open");
    PlayClientSoundArch(LookupClientSoundArch(&m_OpenSound), nullptr,
                        nullptr, 0);
    m_OpenSoundPlaying = 1;

    return CWin3D::Create(newParent, data);
}

// Keep base order within each group. Autoselect takes priority over critical and then breaking news.
// Retail: 0x004a4fd0
void CNNNews::LoadNews()
{
    // The news of the base the player is in.
    MirrorPropertyBucket<NewsBroadcastProperties>* const bucket =
        GetClientLocationBaseNews(GetClientLocationCurrentBase());
    int count = 0;
    MetaNode<NewsBroadcastProperties>* node = nullptr;
    while (bucket->List.Traverse(node, true))
        ++count;

    m_News = new NewsBroadcastProperties[count];
    m_NewsCount = count;

    unsigned char* const taken = static_cast<unsigned char*>(::operator new((size_t)count));
    if (count > 0)
        memset(taken, 0, (size_t)count);

    // Four passes over the nodes in list order, each copying the not-yet-taken nodes that pass
    // its test into the next slot.
    int next = 0;
    for (int pass = 0; pass < SORT_PASS_COUNT; ++pass)
    {
        node = nullptr;
        for (int index = 0; index < count; ++index)
        {
            bucket->List.Traverse(node, true);
            if (taken[index] != 0)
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
            m_News[next] = item;
            ++next;
            taken[index] = 1;
        }
    }

    m_ScrollOffset = 0;
    m_Selected = 0;
    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(m_NewsCount - 1));
    ::operator delete(static_cast<void*>(taken));
}

// Retail: 0x004a5270
void CNNNews::RefreshRows()
{
    wchar_t buffer[0x400];
    int row = 0;
    for (int index = m_ScrollOffset; index < m_NewsCount; ++index)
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
        m_HeadlineIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
        m_IconFrames[row]->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);

        item.Headline.Sprintf(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
        m_Headlines[row]->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

        // A headline of fewer than two lines (unsigned) moves 0.016 down. For each of Create's
        // five m_HeadlinePositions the double difference rounds to the same float as the extended
        // one.
        Vector const* const stored = &m_HeadlinePositions[row];
        Vector moved = {stored->x, stored->y, stored->z};
        unsigned const lines = (unsigned)(
            (m_Headlines[row]->GetFontString())->ChildCount());
        if (lines < 2)
            moved.y = (float)((double)stored->y - SINGLE_LINE_HEADLINE_DROP);
        m_Headlines[row]->SetProperty(WIN_PROP_OFFSET, PointerArg(&moved), 0);

        uintptr_t const selected = (index == m_Selected) ? 1u : 0u;
        m_IconFrames[row]->SetProperty(WIN_PROP_LIT, selected, 0);
        m_HeadlineBoxes[row]->SetProperty(WIN_PROP_LIT, selected, 0);

        ++row;
        if (row >= NEWS_ROWS)
            return;
    }

    // The unused rows.
    for (; row < NEWS_ROWS; ++row)
    {
        CWinControl* const controls[ROW_CONTROL_COUNT] = {m_HeadlineIcons[row], m_IconFrames[row], m_HeadlineBoxes[row],
                                         m_Headlines[row]};
        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Disable();
        for (int slot = 0; slot < ROW_CONTROL_COUNT; ++slot)
            controls[slot]->Hide();
        m_HeadlineIcons[row]->SetProperty(WIN_PROP_MESH, PointerArg(m_IconPaths[0]), 0);
        m_HeadlineBoxes[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
        m_Headlines[row]->SetProperty(TEXT_PROP_SET_IDS, 0, 0);
    }
}

// Refresh the story and icon, reusing the video material when the logo is unchanged.
// Retail: 0x004a5580
void CNNNews::ShowSelected()
{
    // The selection lies past the list when the base has no news left (see RevealSelected).
    if (m_Selected == -1 || m_Selected >= m_NewsCount)
        return;

    wchar_t buffer[0x1000];
    NewsBroadcastProperties const& item = m_News[m_Selected];
    item.Headline.Sprintf(buffer, (int)(sizeof(buffer) / sizeof(buffer[0])));
    m_StoryHeadline->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(buffer), 0);

    // The item's text as the story.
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

        // The logo texture is swapped into "MV_vidmaterial" unless it already is.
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

        // Not shown or hidden here.
        char const* path = nullptr;
        int ids = 0;
        NewsIconFor(item.Icon, &path, &ids);
        m_StoryIcon->SetProperty(WIN_PROP_MESH, PointerArg(path), 0);
        m_StoryIcon->SetProperty(WIN_PROP_TOOL_TIP, (uintptr_t)ids, 0);
    }
}

// Repeat breaking headlines and local commodity prices until the ticker has at least
// TICKER_MIN_CHARS characters.
// Retail: 0x004a5890
void CNNNews::BuildTicker()
{
    wchar_t tickerBuffer[TICKER_BUFFER_CHARS];
    wchar_t part[0x100];
    wchar_t space[0x100];        // the headline separator shares it
    wchar_t separator[0x100];
    wchar_t number[0x100];
    tickerBuffer[0] = L'\0';
    int total = 0;

    // The base's commodities (category 0).
    ClientMarket* const market = GetClientLocationBaseMarket(GetClientLocationCurrentBase());
    std::list<ClientMarketGood const*> goods;
    ClientMarketCollectCategory(market, &goods, GOOD_CATEGORY_COMMODITY);

    do
    {
        // Every Breaking news item, when it still fits.
        for (int index = 0; index < m_NewsCount; ++index)
        {
            NewsBroadcastProperties const& item = m_News[index];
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

        // Every commodity the base trades (TRANSACTION_SALE_ONLY or TRANSACTION_BUY_AND_SELL)
        // with a positive price and a name: "NAME price --- ", when it still fits.
        for (std::list<ClientMarketGood const*>::const_iterator it = goods.begin();
             it != goods.end(); ++it)
        {
            ClientMarketGood const* const entry = *it;
            int const type = (int)entry->Info.Type;
            if (type != TRANSACTION_SALE_ONLY && type != TRANSACTION_BUY_AND_SELL)
                continue;
            unsigned const goodID = entry->Info.GoodID;
            int const price = (int)(
                floor((double)ClientMarketGetPrice(market, goodID)));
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
            // wcslen is taken again every pass.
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

    // A width per character from the ticker font.
    m_TickerText = _wcsdup(tickerBuffer);
    m_TickerLength = (int)wcslen(m_TickerText);
    m_TickerWidths = static_cast<int*>(::operator new((size_t)m_TickerLength * sizeof(*m_TickerWidths)));
    FindMenuFontImp(s_NewsTickerStyle)->GetCharWidths(m_TickerText, -1, m_TickerWidths);

    TickerShow(0, 0.0f);
}

// Wrap at the end of the ticker and trim the first and last characters in pixels.
// Retail: 0x004a5ca0
void CNNNews::TickerShow(int start, float offset)
{
    if (m_TickerLength == 0)
        return;

    // Every value here is exact in double (an integer-valued float, integer widths, a 24-bit
    // float times a small integer).
    double x = -(double)offset;
    // Decomp-only: the ticker is interface, as wide as on a 4:3 surface of this height.
    double const limit = WidescreenEquivalentSurfaceWidth() * (double)TICKER_WIDTH_FRACTION;

    // Characters from start (wrapping) while fewer than TICKER_VIEW_CHARS are taken and x is
    // below limit (unordered stops).
    int count = 0;
    if (m_TickerLength > 0)
    {
        do
        {
            int const index = (count + start) % m_TickerLength;
            if (count >= TICKER_VIEW_CHARS)
                break;
            if (!(x < limit))
                break;
            m_TickerView[count] = m_TickerText[index];
            x += (double)m_TickerWidths[index];
            ++count;
        } while (count < m_TickerLength);
    }

    // TEXT_PROP_TRIM takes the left trim (offset) and right trim (overhang) as float bits.
    m_TickerView[count] = L'\0';
    float const overhang = (float)(x - limit);
    m_Ticker->SetProperty(TEXT_PROP_SET_TEXT, PointerArg(m_TickerView), 0);
    m_Ticker->SetProperty(TEXT_PROP_UNKNOWN_22, 0, 1);
    m_Ticker->SetProperty(TEXT_PROP_TRIM, BitCast<uintptr_t>(offset), BitCast<uintptr_t>(overhang));
}

// Retail: 0x004a5d80
void CNNNews::Draw()
{
    // The selected row draws above the hovered row when m_Clicked is set. An item
    // scrolled out of the five rows highlights nothing.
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

    // Only the box column is joined.
    CWireStaticControl::JoinColumn(m_HeadlineBoxes, NEWS_ROWS);
    m_Background->DrawLayer = NN_LAYER_BACKGROUND;
    m_StoryText->DrawLayer = NN_LAYER_DETAIL_TEXT;

    CWinControl::Draw();
    NNMontageFlushButtons();
    ButtonMontageEnsure();
}

// Scroll at TICKER_PIXELS_PER_SECOND and retain the fractional offset for the next frame.
// Retail: 0x004a5e50
void CNNNews::Update()
{
    // The frame time scrolls the ticker TICKER_PIXELS_PER_SECOND.
    double const dt = GetClientFrameTimeCapped();
    if (m_TickerLength != 0)
    {
        m_TickerScroll = (float)(dt * TICKER_PIXELS_PER_SECOND + (double)m_TickerScroll);

        // Whole characters scrolled past are dropped.
        int width = m_TickerWidths[m_TickerIndex];
        if ((double)m_TickerScroll >= (double)width)
        {
            do
            {
                m_TickerScroll = (float)((double)m_TickerScroll -
                                                  (double)width);
                ++m_TickerIndex;
                if (!(m_TickerIndex < m_TickerLength))
                    m_TickerIndex = 0;
                width = m_TickerWidths[m_TickerIndex];
            } while ((double)width <= (double)m_TickerScroll);
        }

        // The remainder rounded to whole pixels.
        float const offset = (float)(
            (int)floor((double)m_TickerScroll + 0.5));
        TickerShow(m_TickerIndex, offset);
    }
    CWin3D::Update();
}

// A click reveals the selected story. Scrolling also updates the hover state.
// Retail: 0x004a4d60
intptr_t CNNNews::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Every path returns 0.
    switch (msg)
    {
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        // Closed from outside: no callback, no NavBar.
        CWin3D::DeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        // WIN_NOTIFY_SCROLL_VALUE falls through into the hover walk below.
        if (msg == WIN_NOTIFY_SCROLL_VALUE && param2 == PointerArg(m_Scroll) &&
            (int)param3 != m_ScrollOffset)
        {
            m_ScrollOffset = (int)param3;
            RefreshRows();
        }

        // m_Hovered is written (WIN_NOTIFY_HIGHLIGHT) or cleared (anything else) on every pass
        // until the control is found.
        int row = 0;
        for (; row < NEWS_ROWS; ++row)
        {
            int const item = m_ScrollOffset + row;
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_Hovered = item;
            else if (m_Hovered == item)
                m_Hovered = -1;
            if (param2 == PointerArg(m_IconFrames[row]) ||
                param2 == PointerArg(m_HeadlineBoxes[row]))
                break;
        }
        if (row == NEWS_ROWS)
            return 0;

        // The row's other wire button gets the same message.
        if (param2 != PointerArg(m_IconFrames[row]))
            m_IconFrames[row]->SetProperty(msg, 0, 0);
        if (param2 != PointerArg(m_HeadlineBoxes[row]))
            m_HeadlineBoxes[row]->SetProperty(msg, 0, 0);
        return 0;
    }
    case WIN_PROP_PLACE_AT_OFFSET:
    {
        Vector const& target = *reinterpret_cast<Vector const*>(param2);
        SetOffset(target.x, target.y, target.z);
        SetPosition(&Placement.translation);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        if (param2 == PointerArg(m_CloseButton))
        {
            if (m_ResultCallback != nullptr)
                m_ResultCallback(m_ResultContext);
            CNavBar::CloseBarService(false);
            CWin3D::DeleteTree(this);
            return 0;
        }

        // A row clicked. No match leaves m_Clicked at -1 and selects m_ScrollOffset - 1.
        m_Clicked = -1;
        for (int row = 0; row < NEWS_ROWS; ++row)
        {
            if (param2 == PointerArg(m_IconFrames[row]) ||
                param2 == PointerArg(m_HeadlineBoxes[row]))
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
    // USER_STACKABLE_CANCEL closes the window like the close button.
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    if (m_ResultCallback != nullptr)
        m_ResultCallback(m_ResultContext);
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
    return true;
}
