// The news window of a bar: the list of news, the story of the selected one with its picture, and a
// ticker with breaking news and the commodity prices of the base.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#pragma once

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"

#include "Common/FLIDMaker.h"

#include <stdint.h>
#include <string>
#include <vector>

class NewsBroadcastProperties;
class CNNButtonControl;
class CNNStaticControl;
class CNNTextControl;
class CRichTextWin;
class CUIScroll;

int const NEWS_ROWS = 5;
int const NEWS_ICON_COUNT = 7;


struct NewsRow : ListRow
{
    CNNStaticControl* Icon = nullptr;
    CNNTextControl* Headline = nullptr;
    Vector HeadlinePosition = {0.0f, 0.0f, 0.0f};   // for a headline of two lines
};

class CNNNews : public CWinControl, public CEventHandler
{
public:
    CNNNews();
    ~CNNNews() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

    bool OnEvent(unsigned msgID) override;

private:
    // The most characters that the ticker shows at once.
    static constexpr int TICKER_VIEW_CHARS = 0x100;

    Vector m_BasePosition = {0.0f, 0.0f, 0.0f};
    std::wstring m_TickerText;
    std::vector<int> m_TickerWidths;        // in pixels, one per character
    float m_TickerScroll = 0.0f;            // in pixels from the left edge of m_TickerIndex
    int m_TickerIndex = 0;                  // the first visible character
    wchar_t m_TickerView[TICKER_VIEW_CHARS + 2] = {};
    // The materials of the screen that shows the picture.
    int m_MaterialGroup = -1;           // -1 without the video screen
    std::string m_VideoTexture;         // the texture in m_VideoMaterial
    SwappedMaterial m_VideoMaterial;    // the screen that shows the picture of the story
    int m_ScrollOffset = 0;             // the news in the first row
    int m_Selected = 0;                 // an index into m_News, -1 for none
    std::vector<NewsBroadcastProperties> m_News;
    CNNButtonControl* m_CloseButton = nullptr;
    CNNTextControl* m_Ticker = nullptr;
    NewsRow m_Rows[NEWS_ROWS];
    CUIScroll* m_Scroll = nullptr;
    CNNTextControl* m_StoryHeadline = nullptr;
    CRichTextWin* m_StoryText = nullptr;
    CNNStaticControl* m_StoryIcon = nullptr;
    int m_HoveredRow = -1;              // -1 for none
    int m_Clicked = 0;                  // a row, -1 for none
    IDString m_OpenSound;
    bool m_OpenSoundPlaying = false;
    CWinControl* m_Background = nullptr;

private:
    void CreateRow(int row);
    // Copies the news of the base: first Autoselect, then NEWS_ICON_CRITICAL, then Breaking, then
    // the rest.
    void LoadNews();
    void RefreshRows();
    void ShowSelected();
    // Joins the breaking headlines and the prices of the commodities, repeated until the text has
    // TICKER_MIN_CHARS characters.
    void BuildTicker();
    void AddTickerEntry(std::wstring const& entry);
    void AddTickerPrice(TradeGoodID goodID, int price);
    // start is a character, offset the pixels of it that are already out of view.
    void TickerShow(int start, float offset);
    void RevealSelected();
    static void ShowHeadline(NewsRow& row, NewsBroadcastProperties const& item);
    static void ClearRow(NewsRow& row);
    // The row of a frame, -1 for another control.
    int FindRow(CWinControl const* control) const;
    void OnClick(CWinControl const* sender);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(CWinControl const* sender, bool highlighted);
    // Nothing when no row shows the selected news.
    void SetSelectedDrawLayer(unsigned layer);

    CNNNews(CNNNews const&) = delete;
    CNNNews& operator=(CNNNews const&) = delete;
};
