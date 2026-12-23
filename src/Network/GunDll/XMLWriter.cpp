// Formatting and the entities.
//
// Retail: gundll.dll, the XML writer primitives.

#include "XMLWriter.h"

#include <stdarg.h>
#include <stdio.h>

// Helpers local to this file.
namespace
{
    const wchar_t* EntityOf(wchar_t character)
    {
        switch (character)
        {
        case L'"':
            return L"&quot;";
        case L'&':
            return L"&amp;";
        case L'<':
            return L"&lt;";
        case L'>':
            return L"&gt;";
        default:
            return nullptr;
        }
    }
} // namespace

// Retail: 0x1001c660
void GunXMLAppend(std::wstring& out, const wchar_t* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    const int length = _vscwprintf(format, arguments);
    const size_t start = out.size();
    if (length > 0)
    {
        out.resize(start + length);
        _vsnwprintf(&out[start], length, format, arguments);
    }
    va_end(arguments);
}

void GunXMLAppendOpen(std::wstring& out, const char* name)
{
    GunXMLAppend(out, L"<%hs ", name);
}

void GunXMLAppendAttr(std::wstring& out, const char* name, const wchar_t* value)
{
    if (value == nullptr)
        value = L"(null)";
    GunXMLAppend(out, L"%hs=\"", name);
    for (; *value != 0; ++value)
    {
        const wchar_t* const entity = EntityOf(*value);
        if (entity != nullptr)
            out += entity;
        else
            out += *value;
    }
    out += L"\" ";
}

void GunXMLAppendAttr(std::wstring& out, const char* name, int value)
{
    GunXMLAppend(out, L"%hs=\"%d\" ", name, value);
}

void GunXMLAppendClose(std::wstring& out, const char* name)
{
    GunXMLAppend(out, L"</%hs> ", name);
}
