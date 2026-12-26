// UIPageDesc: the content of a page file (PAGE_*.page), one widget per line.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#pragma once

#include <deque>
#include <string>
#include <variant>

// For CUIStaticText and CUITextEdit.
struct UIPayloadText
{
    float Right;             // width, as in the other payloads
    float Bottom;            // height
    wchar_t* CaptionUTF16;   // can be empty
};

// For CUITextMsgButton.
struct UIPayloadTextMsgButton
{
    float Right;
    float Bottom;
    wchar_t* CaptionUTF16;
    int Command;             // value of WIN_MSG_COMMAND
    int CaptionID;           // string id of the text, 0 = CaptionUTF16
    // Path of the mesh, "<default>", or null for none ("<none>").
    const char* StyleName;
};

// For CUIListBox, CUIWinDeform, CUIRichTextWin and CUIShipViewControl.
struct UIPayloadBounds
{
    float Right;
    float Bottom;
};

// For CUIWinObject.
struct UIPayloadWinObject
{
    float Right;
    float Bottom;
    char* MeshPath;
    float Depth;             // z of the mesh
};

// For CUITable and CUIFastTable.
struct UIPayloadTable
{
    float Right;
    float Bottom;
    int RowCount;
    int ColumnCount;
};

// For CUIScroll and CUICycle.
struct UIPayloadScrollCycle
{
    float Right;
    float Bottom;
    float RangeMin;
    float RangeMax;
    float Page;              // size of the visible part
    float Step;              // change per click on an arrow
    bool Horizontal;
};

struct UIWidgetEntry
{
    UIWidgetEntry() = default;

    std::string TypeName;          // "UIStaticText", ...
    std::string InstanceName;      // name for CPage::FindWidget
    float Left = 0.0f;
    float Top = 0.0f;
    // The texts that Payload points to.
    std::wstring Caption;
    std::string MeshPath;
    // The widget's Create gets the address of the value.
    std::variant<UIPayloadBounds, UIPayloadText, UIPayloadTextMsgButton, UIPayloadWinObject,
                 UIPayloadTable, UIPayloadScrollCycle>
        Payload;

private:
    UIWidgetEntry(const UIWidgetEntry&) = delete;
    UIWidgetEntry& operator=(const UIWidgetEntry&) = delete;
};

struct UIPageData
{
    // The payloads point to texts of their entries, so an entry must not move.
    std::deque<UIWidgetEntry> Entries;
    std::string File;              // for messages
};

class UIPageDesc
{
public:
    UIPageDesc() = default;

    // False when the file cannot be opened or a line is wrong; a wrong line is logged. The page is
    // empty in both cases.
    bool LoadFromFile(const char* fullPath);

    UIPageData* GetPageData() { return &m_Data; }

private:
    UIPageData m_Data;

    UIPageDesc(const UIPageDesc&) = delete;
    UIPageDesc& operator=(const UIPageDesc&) = delete;
};
