// UIPageDesc: the content of a page file (PAGE_*.page), one widget per line.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#pragma once

#include <list>
#include <set>

struct UIWidgetEntry
{
    char* TypeName;          // "UIStaticText", ...
    void* Payload;           // a UIPayload... for the type
    char* InstanceName;      // name for CPage::FindWidget
    float Left;
    float Top;
    float Right;             // width
    float Bottom;            // height
    // Ends with null. The page file cannot define children, so this is null.
    UIWidgetEntry** NestedChildren;
};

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
    char* StyleName;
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

struct UIPageData
{
    UIWidgetEntry** Entries;       // ends with null; null before LoadFromFile
    char const* File;              // for messages; null before LoadFromFile
};

extern char g_UIPageDefaultStyle[];

// Owns all memory of the entries. LoadFromFile and the destructor free it.
class UIPageDesc
{
public:
    UIPageDesc();
    ~UIPageDesc();

    // False when the file cannot be opened or a line is wrong; a wrong line is logged. The old
    // content is lost in both cases.
    bool LoadFromFile(char const* fullPath);

    UIPageData* GetPageData() { return &m_Data; }

private:
    void ClearAllocations();
    // The memory is freed by ClearAllocations.
    void* TrackedNew(unsigned size);
    char* TrackedDup(char const* src);
    wchar_t* TrackedWiden(char const* src);
    UIWidgetEntry* NewEntry(char const* type, char const* name, float left, float top,
                             float right, float bottom);
    // type is the first word of the line. Null for an unknown type or a wrong number of fields.
    // command keeps its value when the line has none.
    UIWidgetEntry* ParseLine(char const* line, char const* type, float const& command);
    // Null for a wrong number of fields, and for a table without columns.
    UIWidgetEntry* ParseTextLine(char const* line, char const* type, char const* name);
    UIWidgetEntry* ParseTextMsgButtonLine(char const* line, char const* type, char const* name,
                                          float const& command);
    UIWidgetEntry* ParseWinObjectLine(char const* line, char const* type, char const* name);
    UIWidgetEntry* ParseBoundsLine(char const* line, char const* type, char const* name);
    UIWidgetEntry* ParseTableLine(char const* line, char const* type, char const* name);
    UIWidgetEntry* ParseScrollCycleLine(char const* line, char const* type, char const* name);
    // Fills m_Data.
    void PublishEntries();

    std::list<UIWidgetEntry*> m_EntryList;
    UIPageData m_Data;
    std::set<void*> m_Allocations;

    UIPageDesc(UIPageDesc const&) = delete;
    UIPageDesc& operator=(UIPageDesc const&) = delete;
};
