// The PAGE_*.page layout descriptor: the list of widget entries a page file parses into, kept by
// every PAGE screen and loaded on demand.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#pragma once

#include <list>
#include <set>

// One widget line.
struct UIWidgetEntry
{
    char* TypeName;          // "UIStaticText", ... (the widget factory key)
    void* Payload;           // type-specific blob (one of the UIPayload* structs below)
    char* InstanceName;      // nickname; key of the UIPage::CPage name map
    float Left;              // 1st float -- translation X in CPage::Instantiate
    float Top;               // 2nd float -- translation Y
    float Right;             // 3rd float -- also the payload's Right
    float Bottom;            // 4th float -- also the payload's Bottom
    // Child entry array (null-terminated) walked by Instantiate's recursion. The loader always
    // writes 0 here.
    UIWidgetEntry** NestedChildren;
};

// CUIStaticText / CUITextEdit payload
struct UIPayloadText
{
    float Right;             // 3rd float
    float Bottom;            // 4th float
    wchar_t* CaptionUTF16;   // optional "%[^"]" caption, each byte sign-extended
};

// CUITextMsgButton payload
struct UIPayloadTextMsgButton
{
    float Right;
    float Bottom;
    wchar_t* CaptionUTF16;   // caption, each byte sign-extended
    int Command;             // the float after the caption, truncated
    int CaptionID;           // nonzero overrides CaptionUTF16
    // "<none>" → nullptr; "" / "<default>" → g_UIPageDefaultStyle; anything else → a copy
    char* StyleName;
};

// CUIListBox / CUIWinDeform / CUIRichTextWin / CUIShipViewControl payload
struct UIPayloadBounds
{
    float Right;
    float Bottom;
};

// CUIWinObject payload
struct UIPayloadWinObject
{
    float Right;
    float Bottom;
    char* MeshPath;          // trailing %s (mesh path)
    float Depth;             // 5th float
};

// CUITable / CUIFastTable payload
struct UIPayloadTable
{
    float Right;
    float Bottom;
    int RowCount;            // fifth float, truncated
    int ColumnCount;         // sixth float, truncated
};

// CUIScroll / CUICycle payload
struct UIPayloadScrollCycle
{
    float Right;
    float Bottom;
    float RangeMin;          // 5th float
    float RangeMax;          // 6th float
    float Page;              // 7th float
    float Step;              // 8th float
    bool Horizontal;      // trailing %d != 0 (false when absent)
};

// What GetPageData returns and UIPage::CMasterWin keeps in m_PageData.
struct UIPageData
{
    // The original has an aspect here (1.3333f after a successful load) that nothing reads.
    UIWidgetEntry** Entries;       // null-terminated copy of the list, or null
};

// The shared StyleName for "" and "<default>".
extern char g_UIPageDefaultStyle[];

// A parsed PAGE_*.page file: the entry list in file order, the UIPageData CMasterWin keeps, and
// the set of every block the loader allocated (deleted on reload and on destruction).
class UIPageDesc
{
public:
    UIPageDesc();
    // Every tracked block is deleted, then the containers go.
    ~UIPageDesc();

    // True when the file opened and every line parsed.
    bool LoadFromFile(char const* fullPath);

    UIPageData* GetPageData() { return &m_Data; }

private:
    // Delete every tracked block and erase it from the set.
    void ClearAllocations();
    // operator new, recorded in m_Allocations.
    void* TrackedNew(unsigned size);
    char* TrackedDup(char const* src);
    wchar_t* TrackedWiden(char const* src);
    UIWidgetEntry* NewEntry(char const* type, char const* name, float left, float top,
                             float right, float bottom);
    // One line of a page file as an entry; type holds its first word. Null for an unknown type or
    // a wrong number of fields. command keeps the value of the last UITextMsgButton line that
    // had one.
    UIWidgetEntry* ParseLine(char const* line, char* type, float& command);
    // The lines of one type or of several types with the same fields; null on a field-count miss.
    UIWidgetEntry* ParseTextLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseTextMsgButtonLine(char const* line, char* type, char* name,
                                          float& command);
    UIWidgetEntry* ParseWinObjectLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseBoundsLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseTableLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseScrollCycleLine(char const* line, char* type, char* name);
    // m_EntryList as the null-terminated array m_Data.Entries.
    void PublishEntries();

    std::list<UIWidgetEntry*> m_EntryList;
    UIPageData m_Data;
    std::set<void*> m_Allocations;

    UIPageDesc(UIPageDesc const&) = delete;
    UIPageDesc& operator=(UIPageDesc const&) = delete;
};
