// The news window of a bar: the list of news, the story of the selected one with its picture, and a
// ticker with breaking news and the commodity prices of the base.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#pragma once

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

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


class CNNNews : public CWinControl, public CEventHandler
{
public:
    CNNNews();
    ~CNNNews() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t scrollValue) override;

    bool OnEvent(unsigned msgID) override;

private:
    // The most characters that the ticker shows at once.
    static constexpr int TICKER_VIEW_CHARS = 0x100;

    Vector m_BasePosition;
    std::wstring m_TickerText;
    std::vector<int> m_TickerWidths;        // in pixels, one per character
    float m_TickerScroll;                   // in pixels from the left edge of m_TickerIndex
    int m_TickerIndex;                      // the first visible character
    wchar_t m_TickerView[TICKER_VIEW_CHARS + 2];
    // The materials of the screen that shows the picture.
    int m_MaterialGroup;
    char* m_VideoTexture;                   // the texture in m_VideoMaterial; owned (malloc)
    SwappedMaterial m_VideoMaterial;        // the screen that shows the picture of the story
    int m_ScrollOffset;                     // the news in the first row
    int m_Selected;                         // an index into m_News, -1 for none
    std::vector<NewsBroadcastProperties> m_News;
    CNNButtonControl* m_CloseButton;
    CNNTextControl* m_Ticker;
    CNNStaticControl* m_HeadlineIcons[NEWS_ROWS];
    CWinControl* m_IconFrames[NEWS_ROWS];
    CWinControl* m_HeadlineBoxes[NEWS_ROWS];
    CNNTextControl* m_Headlines[NEWS_ROWS];
    Vector m_HeadlinePositions[NEWS_ROWS];          // for headlines of two lines
    CUIScroll* m_Scroll;
    CNNTextControl* m_StoryHeadline;
    CRichTextWin* m_StoryText;
    CNNStaticControl* m_StoryIcon;
    int m_Hovered;                          // an index into m_News, -1 for none
    int m_Clicked;                          // a row, -1 for none
    IDString m_OpenSound;
    bool m_OpenSoundPlaying;
    CWinControl* m_Background;

private:
    // Copies the news of the base: first Autoselect, then NEWS_ICON_CRITICAL, then Breaking, then
    // the rest.
    void LoadNews();
    void RefreshRows();
    void ShowSelected();
    // Joins the breaking headlines and the prices of the commodities, repeated until the text has
    // TICKER_MIN_CHARS characters.
    void BuildTicker();
    // start is a character, offset the pixels of it that are already out of view.
    void TickerShow(int start, float offset);
    void RevealSelected();
    static CWinControl* RowControl(CWinControl* const (&column)[NEWS_ROWS], int row);

    CNNNews(CNNNews const&) = delete;
    CNNNews& operator=(CNNNews const&) = delete;
};
