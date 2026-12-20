// The news vendor of a base: five rows of the base's news, the selected item's headline and
// story, its icon, a video window showing the item's logo and a ticker of flagged headlines and
// the base's commodity prices.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#pragma once

// Five rows of the base's news (the LocationController's NewsBroadcastProperties bucket, copied
// and sorted once by LoadNews), a scroll bar, the selected item's headline and story, its icon, a
// video window whose material "MV_vidmaterial" gets the item's logo texture swapped in, and a
// ticker scrolling the flagged headlines and the base's commodity prices.

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

#include "Common/FLIDMaker.h"

#include <stdint.h>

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
    // (context): called when the window is closed by its button or USER_STACKABLE_CANCEL.
    // Nothing sets m_ResultCallback or m_ResultContext besides the constructor's zero.
    typedef void (*ResultCallback)(void* context);

    CNNNews();
    ~CNNNews() override;

    // Every control, the news, the ticker, the open sound,
    // CWin3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // The ticker scrolled by the frame time, then CWin3D's Update.
    void Update() override;
    // Row layers and the box column, CWinControl's Draw, then the button
    // montage flushed.
    void Draw() override;
    // Clicks (WIN_NOTIFY_CLICK), hover (WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT), scroll
    // (WIN_NOTIFY_SCROLL_VALUE, which falls into the hover walk), move
    // (WIN_PROP_PLACE_AT_OFFSET), close (WIN_PROP_CLOSE_FROM_OUTSIDE); returns 0.
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // The CEventHandler face: USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

private:
    // The most ticker characters TickerShow puts on screen.
    static constexpr int TICKER_VIEW_CHARS = 0x100;

    Vector m_BasePosition;                  // {0, -0.1, -1.498}, set by Create
    ResultCallback m_ResultCallback;
    void* m_ResultContext;
    wchar_t* m_TickerText;                  // _wcsdup (CRT free)
    int* m_TickerWidths;                    // width of each ticker character in pixels
    int m_TickerLength;
    float m_TickerScroll;                   // pixels into m_TickerText[m_TickerIndex]
    int m_TickerIndex;                      // first character shown
    wchar_t m_TickerView[TICKER_VIEW_CHARS + 2];    // the visible slice and its NUL
    // MV_videoscreen.3db's material group; the ctor leaves it unwritten
    int m_MaterialGroup;
    char* m_VideoTexture;                   // MallocStrcpy of the swapped-in texture name
    SwappedMaterial m_VideoMaterial;        // "MV_vidmaterial"
    int m_ScrollOffset;                     // first item in row 0
    // The original has an int here that the constructor, LoadNews(), Create() and
    // SetProperty WIN_NOTIFY_CLICK zero; nothing reads it.
    int m_Selected;                         // item index, -1 none
    NewsBroadcastProperties* m_News;        // new[] sorted copy of the bucket
    int m_NewsCount;
    char const** m_IconPaths;               // mesh paths indexed by news category
    unsigned m_IconPathCount;               // 7
    int m_IconIDs[NEWS_ICON_COUNT];                       // the icons' tooltip ids
    // The original has a dword here that nothing writes or reads.
    CNNButtonControl* m_CloseButton;        // "NewsCloseButton"
    CNNTextControl* m_Ticker;               // "NewsTicker"
    CNNStaticControl* m_HeadlineIcons[NEWS_ROWS];   // "NewsHeadlineIcon%d"
    CWinControl* m_IconFrames[NEWS_ROWS];           // "NewsHeadlineIconFrame%d"
    CWinControl* m_HeadlineBoxes[NEWS_ROWS];        // "NewsHeadlineBox%d"
    CNNTextControl* m_Headlines[NEWS_ROWS];         // "NewsHeadlineHeadline%d"
    Vector m_HeadlinePositions[NEWS_ROWS];          // each headline's position, from Create
    CUIScroll* m_Scroll;                    // "NewsHeadlineScroll"
    CNNTextControl* m_StoryHeadline;        // "NewsStoryHeadline"
    CRichTextWin* m_StoryText;              // "NewsStoryText"
    // The original has a dword here that nothing writes or reads.
    CNNStaticControl* m_StoryIcon;          // "NewsStoryIcon"
    // The original has a dword here that nothing writes or reads.
    int m_Hovered;                          // item index under the mouse, -1 none
    int m_Clicked;                          // row last clicked, -1 none
    IDString m_OpenSound;                   // "news_vendor_open"
    unsigned char m_OpenSoundPlaying;
    CWinControl* m_Background;              // "NewsBackground"

private:
    // Copy the current base's news: Autoselect items first, then NEWS_ICON_CRITICAL ones, then
    // Breaking ones, then the rest; rows from the top, item 0 selected.
    void LoadNews();
    // Fill the five rows from m_ScrollOffset.
    void RefreshRows();
    // The selected item's headline, story, logo texture and icon.
    void ShowSelected();
    // The ticker text (flagged headlines, then commodity prices, repeated until
    // at least 128 characters), its character widths, then TickerShow(0, 0).
    void BuildTicker();
    // The slice of the ticker that fits from start, shifted by offset.
    void TickerShow(int start, float offset);
    // The two KnowledgeMapRevealFmtStr calls on the selected item (Create, a click).
    void RevealSelected();
    // The control of a row in a column of row controls, null for a row outside 0..4.
    static CWinControl* RowControl(CWinControl* const (&column)[NEWS_ROWS], int row);

    // The icon mesh path and tooltip ids of a news category (the default ones past the table).
    void NewsIconFor(unsigned category, char const** outPath, int* outIDs) const;

    CNNNews(CNNNews const&) = delete;
    CNNNews& operator=(CNNNews const&) = delete;
};
