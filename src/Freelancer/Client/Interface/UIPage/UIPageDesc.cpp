// UIPageDesc.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#include "UIPageDesc.h"

#include "DACOM/DACOM.h"

#include <ctype.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

#include <new>
#include <string>

namespace
{
    // CUITextMsgButton replaces it with the path of the standard mesh.
    char const DEFAULT_STYLE[] = "<default>";

    bool TypeIs(char const* type, char const* name)
    {
        return strcmp(type, name) == 0;
    }

    int Ftol(float value)
    {
        return (int)value;
    }
} // namespace

UIPageDesc::UIPageDesc()
{
    m_Data.Entries = nullptr;
    m_Data.File = nullptr;
}

// Retail: 0x00592080
UIPageDesc::~UIPageDesc()
{
    ClearAllocations();
}

// Retail: 0x00594540
void UIPageDesc::ClearAllocations()
{
    std::set<void*>::iterator it = m_Allocations.begin();
    while (it != m_Allocations.end())
    {
        ::operator delete(*it);
        it = m_Allocations.erase(it);
    }
}

void* UIPageDesc::TrackedNew(unsigned size)
{
    void* block = ::operator new(size);
    m_Allocations.insert(block);
    return block;
}

char* UIPageDesc::TrackedDup(char const* src)
{
    unsigned length = (unsigned)strlen(src);
    char* copy = static_cast<char*>(TrackedNew(length + 1));
    unsigned index = 0;
    while (src[index] != '\0')
    {
        copy[index] = src[index];
        ++index;
    }
    copy[index] = '\0';
    return copy;
}

wchar_t* UIPageDesc::TrackedWiden(char const* src)
{
    // Only for ASCII: a byte from 0x80 on gives a wrong character.
    unsigned length = (unsigned)strlen(src);
    wchar_t* wide = static_cast<wchar_t*>(TrackedNew((length + 1) * sizeof(wchar_t)));
    unsigned index = 0;
    while (src[index] != '\0')
    {
        wide[index] = (wchar_t)(short)(signed char)src[index];
        ++index;
    }
    wide[index] = 0;
    return wide;
}

UIWidgetEntry* UIPageDesc::NewEntry(char const* type, char const* name, float left, float top,
                                      float right, float bottom)
{
    UIWidgetEntry* entry = static_cast<UIWidgetEntry*>(TrackedNew(sizeof(UIWidgetEntry)));
    entry->Bottom = bottom;
    entry->Right = right;
    entry->Left = left;
    entry->Top = top;
    entry->NestedChildren = nullptr;
    entry->TypeName = TrackedDup(type);
    entry->InstanceName = TrackedDup(name);
    entry->Payload = nullptr;
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseBoundsLine(char const* line, char const* type, char const* name)
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    int count = sscanf(line, "%s %s %f %f %f %f", type, name, &left, &top, &right, &bottom);
    if (count != 6)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadBounds* payload = static_cast<UIPayloadBounds*>(TrackedNew(sizeof(UIPayloadBounds)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseTableLine(char const* line, char const* type, char const* name)
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float rows = 0.0f;
    float columns = 0.0f;
    int count = sscanf(line, "%s %s %f %f %f %f %f %f", type, name, &left, &top, &right,
                       &bottom, &rows, &columns);
    if (count != 8 || Ftol(columns) < 1 || Ftol(rows) < 0)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadTable* payload = static_cast<UIPayloadTable*>(TrackedNew(sizeof(UIPayloadTable)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    payload->ColumnCount = Ftol(columns);
    payload->RowCount = Ftol(rows);
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseScrollCycleLine(char const* line, char const* type, char const* name)
{
    // The last field, horizontal, can be missing.
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float rangeMin = 0.0f;
    float rangeMax = 0.0f;
    float page = 0.0f;
    float step = 0.0f;
    int horizontal = 0;
    int count = sscanf(line, "%s %s %f %f %f %f %f %f %f %f %d", type, name, &left, &top,
                       &right, &bottom, &rangeMin, &rangeMax, &page, &step, &horizontal);
    if (count != 10 && count != 11)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadScrollCycle* payload =
        static_cast<UIPayloadScrollCycle*>(TrackedNew(sizeof(UIPayloadScrollCycle)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    payload->RangeMin = rangeMin;
    payload->RangeMax = rangeMax;
    payload->Page = page;
    payload->Step = step;
    payload->Horizontal = horizontal != 0;
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseTextLine(char const* line, char const* type, char const* name)
{
    // The text can be missing.
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    char caption[0x100];
    caption[0] = '\0';
    int count = sscanf(line, "%s %s %f %f %f %f \"%[^\"]", type, name, &left, &top, &right,
                       &bottom, caption);
    if (count != 6 && count != 7)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadText* payload =
        static_cast<UIPayloadText*>(TrackedNew(sizeof(UIPayloadText)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    payload->CaptionUTF16 = TrackedWiden(caption);
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseTextMsgButtonLine(char const* line, char const* type, char const* name,
                                                  float const& command)
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    char caption[0x100];
    caption[0] = '\0';
    char style[0x100];
    int captionID = 0;
    style[0] = '\0';
    int count = sscanf(line, "%s %s %f %f %f %f \"%[^\"]\" %f \"%[^\"]\" %d", type,
                       name, &left, &top, &right, &bottom, caption, &command, style,
                       &captionID);
    if (count != 7 && count != 8 && count != 9 && count != 10)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadTextMsgButton* payload = static_cast<UIPayloadTextMsgButton*>(
        TrackedNew(sizeof(UIPayloadTextMsgButton)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    payload->CaptionUTF16 = TrackedWiden(caption);
    payload->Command = Ftol(command);
    payload->CaptionID = captionID;
    if (TypeIs(style, "<none>"))
        payload->StyleName = nullptr;
    else if (style[0] == '\0' || strcmp(style, DEFAULT_STYLE) == 0)
        payload->StyleName = DEFAULT_STYLE;
    else
        payload->StyleName = TrackedDup(style);
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseWinObjectLine(char const* line, char const* type, char const* name)
{
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float depth = 0.0f;
    char meshPath[0x100];
    int count = sscanf(line, "%s %s %f %f %f %f %f %s", type, name, &left, &top, &right,
                       &bottom, &depth, meshPath);
    if (count != 8)
        return nullptr;
    UIWidgetEntry* entry = NewEntry(type, name, left, top, right, bottom);
    UIPayloadWinObject* payload = static_cast<UIPayloadWinObject*>(
        TrackedNew(sizeof(UIPayloadWinObject)));
    entry->Payload = payload;
    payload->Right = right;
    payload->Bottom = bottom;
    payload->MeshPath = TrackedDup(meshPath);
    payload->Depth = depth;
    return entry;
}

UIWidgetEntry* UIPageDesc::ParseLine(char const* line, char const* type, float const& command)
{
    char name[0x100];
    if (TypeIs(type, "UIStaticText") || TypeIs(type, "UITextEdit"))
        return ParseTextLine(line, type, name);
    if (TypeIs(type, "UITextMsgButton"))
        return ParseTextMsgButtonLine(line, type, name, command);
    if (TypeIs(type, "UIWinObject"))
        return ParseWinObjectLine(line, type, name);
    if (TypeIs(type, "UIListBox") || TypeIs(type, "UIWinDeform") ||
        TypeIs(type, "UIRichTextWin") || TypeIs(type, "UIShipViewControl"))
        return ParseBoundsLine(line, type, name);
    if (TypeIs(type, "UITable") || TypeIs(type, "UIFastTable"))
        return ParseTableLine(line, type, name);
    if (TypeIs(type, "UIScroll") || TypeIs(type, "UICycle"))
        return ParseScrollCycleLine(line, type, name);
    return nullptr;
}

void UIPageDesc::PublishEntries()
{
    unsigned count = (unsigned)m_EntryList.size();
    UIWidgetEntry** array =
        static_cast<UIWidgetEntry**>(TrackedNew((count + 1) * sizeof(UIWidgetEntry*)));
    m_Data.Entries = array;
    unsigned index = 0;
    for (UIWidgetEntry* const entry : m_EntryList)
    {
        array[index] = entry;
        ++index;
    }
    array[index] = nullptr;
}

// Retail: 0x00592230
bool UIPageDesc::LoadFromFile(char const* fullPath)
{
    // The numbers in the file have a decimal point.
    std::string savedLocale(setlocale(LC_NUMERIC, nullptr));
    setlocale(LC_NUMERIC, "C");
    bool ok = false;

    ClearAllocations();
    m_EntryList.clear();
    m_Data.Entries = nullptr;
    m_Data.File = TrackedDup(fullPath);

    FILE* file = fopen(fullPath, "rt");
    if (file != nullptr)
    {
        ok = true;

        char line[0x100];
        char type[0x100];
        // A UITextMsgButton line without a command uses the command of the line before it.
        float command = 0.0f;

        while (fgets(line, sizeof(line), file) != nullptr)
        {
            // Comments, lines that start with a space, and empty lines.
            if (line[0] == '#')
                continue;
            if (isspace((int)(signed char)line[0]) != 0)
                continue;
            if (sscanf(line, "%s", type) != 1)
                continue;

            UIWidgetEntry* const entry = ParseLine(line, type, command);
            if (entry == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: %s: the page is not loaded because of this line: %s\n",
                        __FILE__, __LINE__, fullPath, line);
                ok = false;
                break;
            }

            m_EntryList.push_back(entry);
        }

        fclose(file);

        if (ok)
            PublishEntries();
    }

    setlocale(LC_NUMERIC, savedLocale.c_str());
    return ok;
}
