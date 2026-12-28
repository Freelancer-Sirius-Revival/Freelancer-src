// The news window of a bar: the list of news, the story of the selected one with its picture, and a
// ticker with breaking news and the commodity prices of the base.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#pragma once

#include "BarBoard.h"

#include "Common/FLIDMaker.h"

#include <string>
#include <vector>

class NewsBroadcastProperties;
class CNNStaticControl;
class CNNTextControl;

struct NewsRow : ListRow
{
    CNNStaticControl* Icon = nullptr;
    CNNTextControl* Headline = nullptr;
    Vector HeadlinePosition = {0.0f, 0.0f, 0.0f};   // for a headline of two lines
};

class CNNNews : public CBarBoard
{
public:
    CNNNews();
    ~CNNNews() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;

private:
    // The most characters that the ticker shows at once.
    static constexpr int TICKER_VIEW_CHARS = 0x100;

    std::wstring m_TickerText;
    std::vector<int> m_TickerWidths;        // in pixels, one per character
    float m_TickerScroll = 0.0f;            // in pixels from the left edge of m_TickerIndex
    int m_TickerIndex = 0;                  // the first visible character
    wchar_t m_TickerView[TICKER_VIEW_CHARS + 2] = {};
    std::vector<NewsBroadcastProperties> m_News;
    CNNTextControl* m_Ticker = nullptr;
    NewsRow m_Rows[ROWS];
    CNNTextControl* m_StoryHeadline = nullptr;
    IDString m_OpenSound;
    bool m_OpenSoundPlaying = false;

private:
    ListRow& GetRow(int row) override { return m_Rows[row]; }
    void RefreshRows() override;
    void ShowSelected() override;
    void RevealSelected() override;

    void CreateRow(int row);
    // Copies the news of the base: first Autoselect, then NEWS_ICON_CRITICAL, then Breaking, then
    // the rest.
    void LoadNews();
    // Joins the breaking headlines and the prices of the commodities, repeated until the text has
    // TICKER_MIN_CHARS characters.
    void BuildTicker();
    void AddTickerEntry(std::wstring const& entry);
    void AddTickerPrice(TradeGoodID goodID, int price);
    // start is a character, offset the pixels of it that are already out of view.
    void TickerShow(int start, float offset);
    static RowIcon GetNewsIcon(NewsBroadcastProperties const& item);
    static void ShowHeadline(NewsRow& row, NewsBroadcastProperties const& item);
    static void ClearRow(NewsRow& row);

    CNNNews(CNNNews const&) = delete;
    CNNNews& operator=(CNNNews const&) = delete;
};
