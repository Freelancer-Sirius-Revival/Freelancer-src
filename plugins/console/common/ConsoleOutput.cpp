// The output both parts of the console share (ConsoleOutput.h).
//
// Decomp-only: no retail counterpart.

#include "ConsoleOutput.h"
#include "ConsoleCommands.h"
#include "Decomp/TextBuffer.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cwchar>

// Variables local to this file.
namespace
{
    DecompPluginHost const* s_Host = nullptr;
    Console::PostDisplayListFn s_PostDisplayList = nullptr;
} // namespace

namespace Console
{
    void SetOutput(DecompPluginHost const* host, PostDisplayListFn post)
    {
        s_Host = host;
        s_PostDisplayList = post;
    }

    void Print(unsigned int colour, wchar_t const* text)
    {
        wchar_t tags[64];
        swprintf(tags, sizeof(tags) / sizeof(tags[0]),
                 L"<TRA data=\"0x%08x\" mask=\"0xffffff00\"/>", colour);
        PrintTagged(tags, text);
    }

    void Printf(unsigned int colour, wchar_t const* format, ...)
    {
        wchar_t text[0x400];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(text, sizeof(text) / sizeof(text[0]), _TRUNCATE, format, args);
        va_end(args);
        Print(colour, text);
    }

    void PrintTagged(wchar_t const* tags, wchar_t const* text)
    {
        // The log gets every line, so a run without a screen shows the output.
        wchar_t logged[0x400];
        _snwprintf_s(logged, sizeof(logged) / sizeof(logged[0]), _TRUNCATE, L"> %s", text);
        Log(logged);

        wchar_t const CLOSE[] = L"</TEXT><POP/></RDL>";
        size_t const capacity = 0x800;
        wchar_t xml[capacity];
        swprintf(xml, capacity, L"<RDL><PUSH/>%s<TEXT>", tags);
        AppendXmlEscaped(xml, capacity - sizeof(CLOSE) / sizeof(CLOSE[0]), text);
        AppendToBuffer(xml, CLOSE);
        unsigned char rdl[0x1000];
        unsigned int size = 0;
        if (s_Host->RdlFromXml(xml, rdl, sizeof(rdl), &size) != 0)
            s_PostDisplayList(rdl, size);
    }

    void Log(wchar_t const* text)
    {
        char line[0x400];
        if (WideCharToMultiByte(CP_UTF8, 0, text, -1, line, sizeof(line), nullptr, nullptr) == 0)
            line[0] = '\0';
        line[sizeof(line) - 1] = '\0';
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, line);
    }
} // namespace Console
