// The PAGE_*.page loader: parses a page file into a list of widget entries. Declared in
// UIPageDesc.h.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#include "UIPageDesc.h"

#include <ctype.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

#include <new>
#include <string>

char g_UIPageDefaultStyle[] = "<default>";

// Helpers local to this file.
namespace
{
    // An exact match: the literal's NUL is part of the compare, as retail.
    template <unsigned n>
    bool TypeIs(char const* type, char const (&literal)[n])
    {
        return memcmp(type, literal, n) == 0;
    }

    // Truncation toward zero.
    int Ftol(float value)
    {
        return (int)value;
    }
} // namespace

UIPageDesc::UIPageDesc()
{
    m_Data.Aspect = 0.0f;
    m_Data.Entries = nullptr;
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

// Keep every block until the descriptor is reloaded or destroyed.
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
    // Each byte is sign-extended into a 16-bit unit, so bytes >= 0x80 become 0xff80..0xffff.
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
    // The common head of every branch of the loader.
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

UIWidgetEntry* UIPageDesc::ParseBoundsLine(char const* line, char* type, char* name)
{
    // UIListBox / UIWinDeform / UIRichTextWin / UIShipViewControl.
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

UIWidgetEntry* UIPageDesc::ParseTableLine(char const* line, char* type, char* name)
{
    // Read both counts as floats, then truncate the column count first.
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    float rows = 0.0f;
    float columns = 0.0f;
    int count = sscanf(line, "%s %s %f %f %f %f %f %f", type, name, &left, &top, &right,
                       &bottom, &rows, &columns);
    if (count != 8)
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

UIWidgetEntry* UIPageDesc::ParseScrollCycleLine(char const* line, char* type, char* name)
{
    // UIScroll / UICycle: 10 or 11 fields; the trailing %d slot is zeroed before the scan.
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
    payload->Horizontal = horizontal != 0 ? 1 : 0;
    return entry;
}

// Discard the previous layout before opening the file. Only a complete parse publishes the
// null-terminated widget array.
// Retail: 0x00592230
bool UIPageDesc::LoadFromFile(char const* fullPath)
{
    // The original keeps setlocale(LC_NUMERIC, "C")'s return value (the new locale's name) and
    // "restores" it at the end, so it never restores the previous locale; here the current
    // locale is saved first. Both are "C" in practice: nothing in the process sets
    // another numeric locale.
    std::string savedLocale(setlocale(LC_NUMERIC, nullptr));
    setlocale(LC_NUMERIC, "C");
    bool ok = false;

    ClearAllocations();
    m_EntryList.clear();
    m_Data.Aspect = 0.0f;
    m_Data.Entries = nullptr;

    FILE* file = fopen(fullPath, "rt");
    if (file != nullptr)
    {
        ok = true;

        char line[0x100];
        char type[0x100];
        char name[0x100];
        char caption[0x100];
        char style[0x100];
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
        float depth = 0.0f;
        // UITextMsgButton's command follows the caption. It is not reset per
        // line, so a 7-field line reuses the previous line's value; the original's first use
        // reads an unset value, here it starts at zero.
        float command = 0.0f;

        while (fgets(line, sizeof(line), file) != nullptr)
        {
            // Skip '#', leading whitespace (isspace on the sign-extended char) and lines
            // without a first token.
            if (line[0] == '#')
                continue;
            if (isspace((int)(signed char)line[0]) != 0)
                continue;
            if (sscanf(line, "%s", type) != 1)
                continue;

            // The caption buffer is cleared for every line that reaches the chain.
            caption[0] = '\0';
            UIWidgetEntry* entry = nullptr;

            if (TypeIs(type, "UIStaticText"))
            {
                int count = sscanf(line, "%s %s %f %f %f %f \"%[^\"]", type, name, &left, &top, &right,
                                   &bottom, caption);
                if (count == 6 || count == 7)
                {
                    entry = NewEntry(type, name, left, top, right, bottom);
                    UIPayloadText* payload =
                        static_cast<UIPayloadText*>(TrackedNew(sizeof(UIPayloadText)));
                    entry->Payload = payload;
                    payload->Right = right;
                    payload->Bottom = bottom;
                    payload->CaptionUTF16 = TrackedWiden(caption);
                }
            }
            else if (TypeIs(type, "UITextMsgButton"))
            {
                int captionID = 0;
                style[0] = '\0';
                int count = sscanf(line, "%s %s %f %f %f %f \"%[^\"]\" %f \"%[^\"]\" %d", type,
                                   name, &left, &top, &right, &bottom, caption, &command, style,
                                   &captionID);
                if (count == 7 || count == 8 || count == 9 || count == 10)
                {
                    entry = NewEntry(type, name, left, top, right, bottom);
                    UIPayloadTextMsgButton* payload = static_cast<UIPayloadTextMsgButton*>(
                        TrackedNew(sizeof(UIPayloadTextMsgButton)));
                    entry->Payload = payload;
                    payload->Right = right;
                    payload->Bottom = bottom;
                    payload->CaptionUTF16 = TrackedWiden(caption);
                    payload->Command = Ftol(command);
                    payload->CaptionID = captionID;
                    // "<none>" -> null; empty or "<default>" -> g_UIPageDefaultStyle;
                    // otherwise a tracked copy.
                    if (TypeIs(style, "<none>"))
                        payload->StyleName = nullptr;
                    else if (style[0] == '\0' || strcmp(style, g_UIPageDefaultStyle) == 0)
                        payload->StyleName = g_UIPageDefaultStyle;
                    else
                        payload->StyleName = TrackedDup(style);
                }
            }
            else if (TypeIs(type, "UITextEdit"))
            {
                int count = sscanf(line, "%s %s %f %f %f %f \"%[^\"]", type, name, &left, &top, &right,
                                   &bottom, caption);
                if (count == 6 || count == 7)
                {
                    entry = NewEntry(type, name, left, top, right, bottom);
                    UIPayloadText* payload =
                        static_cast<UIPayloadText*>(TrackedNew(sizeof(UIPayloadText)));
                    entry->Payload = payload;
                    payload->Right = right;
                    payload->Bottom = bottom;
                    payload->CaptionUTF16 = TrackedWiden(caption);
                }
            }
            else if (TypeIs(type, "UIListBox"))
            {
                entry = ParseBoundsLine(line, type, name);
            }
            else if (TypeIs(type, "UIWinObject"))
            {
                // The trailing %s lands in the caption buffer.
                int count = sscanf(line, "%s %s %f %f %f %f %f %s", type, name, &left, &top, &right,
                                   &bottom, &depth, caption);
                if (count == 8)
                {
                    entry = NewEntry(type, name, left, top, right, bottom);
                    UIPayloadWinObject* payload = static_cast<UIPayloadWinObject*>(
                        TrackedNew(sizeof(UIPayloadWinObject)));
                    entry->Payload = payload;
                    payload->Right = right;
                    payload->Bottom = bottom;
                    payload->MeshPath = TrackedDup(caption);
                    payload->Depth = depth;
                }
            }
            else if (TypeIs(type, "UIWinDeform"))
            {
                entry = ParseBoundsLine(line, type, name);
            }
            else if (TypeIs(type, "UIRichTextWin"))
            {
                entry = ParseBoundsLine(line, type, name);
            }
            else if (TypeIs(type, "UIShipViewControl"))
            {
                entry = ParseBoundsLine(line, type, name);
            }
            else if (TypeIs(type, "UITable"))
            {
                entry = ParseTableLine(line, type, name);
            }
            else if (TypeIs(type, "UIFastTable"))
            {
                entry = ParseTableLine(line, type, name);
            }
            else if (TypeIs(type, "UIScroll"))
            {
                entry = ParseScrollCycleLine(line, type, name);
            }
            else if (TypeIs(type, "UICycle"))
            {
                entry = ParseScrollCycleLine(line, type, name);
            }

            if (entry == nullptr)
            {
                // Unknown type or a field-count miss: failure, and the loop ends. Entries already
                // pushed stay in the list. m_Data stays zero.
                ok = false;
                break;
            }

            m_EntryList.push_back(entry);
        }

        fclose(file);

        if (ok)
        {
            m_Data.Aspect = 1.3333f;
            unsigned count = (unsigned)m_EntryList.size();
            UIWidgetEntry** array =
                static_cast<UIWidgetEntry**>(TrackedNew((count + 1) * sizeof(UIWidgetEntry*)));
            m_Data.Entries = array;
            unsigned index = 0;
            for (std::list<UIWidgetEntry*>::iterator it = m_EntryList.begin(); it != m_EntryList.end();
                 ++it)
            {
                array[index] = *it;
                ++index;
            }
            array[index] = nullptr;
        }
    }

    setlocale(LC_NUMERIC, savedLocale.c_str());
    return ok;
}
