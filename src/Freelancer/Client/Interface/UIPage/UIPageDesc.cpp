// UIPageDesc.
//
// Retail: freelancer.exe, the PAGE_*.txt loader.

#include "UIPageDesc.h"

#include "DACOM/DACOM.h"

#include <ctype.h>
#include <locale.h>
#include <stdio.h>

namespace
{
    // CUITextMsgButton replaces it with the path of the standard mesh.
    const char DEFAULT_STYLE[] = "<default>";

    // Only for ASCII: a byte from 0x80 on gives a wrong character.
    std::wstring Widen(const char* text)
    {
        std::wstring wide;
        for (; *text != '\0'; ++text)
            wide += (wchar_t)(signed char)*text;
        return wide;
    }

    // The functions below fill Left, Top, Payload and the texts of entry. False for a wrong number
    // of fields. LoadFromFile has already read the first two, the type and the name.

    bool ParseBoundsLine(const char* line, UIWidgetEntry& entry)
    {
        UIPayloadBounds payload = {};
        const int count = sscanf(line, "%*s %*s %f %f %f %f", &entry.Left, &entry.Top,
                                 &payload.Right, &payload.Bottom);
        entry.Payload = payload;
        return count == 4;
    }

    // Also false for a table without columns.
    bool ParseTableLine(const char* line, UIWidgetEntry& entry)
    {
        UIPayloadTable payload = {};
        float rows = 0.0f;
        float columns = 0.0f;
        const int count = sscanf(line, "%*s %*s %f %f %f %f %f %f", &entry.Left,
                                 &entry.Top, &payload.Right, &payload.Bottom, &rows, &columns);
        payload.RowCount = (int)rows;
        payload.ColumnCount = (int)columns;
        entry.Payload = payload;
        return count == 6 && payload.ColumnCount >= 1 && payload.RowCount >= 0;
    }

    // The last field, horizontal, can be missing.
    bool ParseScrollCycleLine(const char* line, UIWidgetEntry& entry)
    {
        UIPayloadScrollCycle payload = {};
        int horizontal = 0;
        const int count =
            sscanf(line, "%*s %*s %f %f %f %f %f %f %f %f %d", &entry.Left, &entry.Top,
                   &payload.Right, &payload.Bottom, &payload.RangeMin, &payload.RangeMax,
                   &payload.Page, &payload.Step, &horizontal);
        payload.Horizontal = horizontal != 0;
        entry.Payload = payload;
        return count == 8 || count == 9;
    }

    // The text can be missing.
    bool ParseTextLine(const char* line, UIWidgetEntry& entry)
    {
        UIPayloadText payload = {};
        char caption[0x100] = "";
        const int count = sscanf(line, "%*s %*s %f %f %f %f \"%[^\"]", &entry.Left,
                                 &entry.Top, &payload.Right, &payload.Bottom, caption);
        entry.Caption = Widen(caption);
        payload.CaptionUTF16 = entry.Caption.data();
        entry.Payload = payload;
        return count == 4 || count == 5;
    }

    // The fields after the text can be missing. command keeps its value then.
    bool ParseTextMsgButtonLine(const char* line, UIWidgetEntry& entry, float& command)
    {
        UIPayloadTextMsgButton payload = {};
        char caption[0x100] = "";
        char style[0x100] = "";
        const int count =
            sscanf(line, "%*s %*s %f %f %f %f \"%[^\"]\" %f \"%[^\"]\" %d", &entry.Left,
                   &entry.Top, &payload.Right, &payload.Bottom, caption, &command, style,
                   &payload.CaptionID);
        entry.Caption = Widen(caption);
        entry.MeshPath = style[0] != '\0' ? style : DEFAULT_STYLE;
        payload.CaptionUTF16 = entry.Caption.data();
        payload.Command = (int)command;
        payload.StyleName = entry.MeshPath != "<none>" ? entry.MeshPath.c_str() : nullptr;
        entry.Payload = payload;
        return count >= 5 && count <= 8;
    }

    bool ParseWinObjectLine(const char* line, UIWidgetEntry& entry)
    {
        UIPayloadWinObject payload = {};
        char meshPath[0x100] = "";
        const int count = sscanf(line, "%*s %*s %f %f %f %f %f %s", &entry.Left,
                                 &entry.Top, &payload.Right, &payload.Bottom, &payload.Depth,
                                 meshPath);
        entry.MeshPath = meshPath;
        payload.MeshPath = entry.MeshPath.data();
        entry.Payload = payload;
        return count == 6;
    }

    // Also false for an unknown type.
    bool ParseLine(const char* line, UIWidgetEntry& entry, float& command)
    {
        const std::string& type = entry.TypeName;
        if (type == "UIStaticText" || type == "UITextEdit")
            return ParseTextLine(line, entry);
        if (type == "UITextMsgButton")
            return ParseTextMsgButtonLine(line, entry, command);
        if (type == "UIWinObject")
            return ParseWinObjectLine(line, entry);
        if (type == "UIListBox" || type == "UIWinDeform" ||
            type == "UIRichTextWin" || type == "UIShipViewControl")
            return ParseBoundsLine(line, entry);
        if (type == "UITable" || type == "UIFastTable")
            return ParseTableLine(line, entry);
        if (type == "UIScroll" || type == "UICycle")
            return ParseScrollCycleLine(line, entry);
        return false;
    }
} // namespace

// Retail: 0x00592230
bool UIPageDesc::LoadFromFile(const char* fullPath)
{
    m_Data.Entries.clear();
    m_Data.File = fullPath;

    FILE* const file = fopen(fullPath, "rt");
    if (file == nullptr)
        return false;

    // The numbers in the file have a decimal point.
    const std::string savedLocale(setlocale(LC_NUMERIC, nullptr));
    setlocale(LC_NUMERIC, "C");

    bool ok = true;
    char line[0x100];
    // A UITextMsgButton line without a command uses the command of the line before it.
    float command = 0.0f;
    while (ok && fgets(line, sizeof(line), file) != nullptr)
    {
        // Comments, lines that start with a space, and empty lines.
        if (line[0] == '#')
            continue;
        if (isspace((int)(signed char)line[0]) != 0)
            continue;
        char type[0x100] = "";
        char name[0x100] = "";
        if (sscanf(line, "%s %s", type, name) < 1)
            continue;

        UIWidgetEntry& entry = m_Data.Entries.emplace_back();
        entry.TypeName = type;
        entry.InstanceName = name;
        ok = ParseLine(line, entry, command);
        if (!ok)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: %s: the page is not loaded because of this line: %s\n",
                    __FILE__, __LINE__, fullPath, line);
        }
    }
    fclose(file);
    if (!ok)
        m_Data.Entries.clear();

    setlocale(LC_NUMERIC, savedLocale.c_str());
    return ok;
}
