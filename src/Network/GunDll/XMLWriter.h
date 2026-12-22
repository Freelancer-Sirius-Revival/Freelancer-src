// Formatting with a size limit, and the replacement of '"', '&', '<' and '>' by entities. Names
// are written as they are.
//
// Retail: gundll.dll, the XML writer primitives.

#pragma once

#include <windows.h>

class CXmlDocument;

// Formats that several writers use.
inline const wchar_t XML_FORMAT_OPEN[] = L"<%hs ";
inline const wchar_t XML_FORMAT_STRING_ATTR[] = L"%hs=\"%ls\" ";
inline const wchar_t XML_FORMAT_EMPTY_END[] = L"/>";
inline const wchar_t XML_FORMAT_CLOSE[] = L"</%hs> ";
inline const wchar_t XML_FORMAT_TAG_END[] = L">";

// maxChars and *length are in characters. GUN_E_BUFFERTOOSMALL when the text does not fit.
HRESULT __cdecl GunXMLPrintf(wchar_t* buffer, int maxChars, int* length, const wchar_t* format, ...);

// *escaped is text itself when there is nothing to replace, otherwise a new text that the caller
// frees. null for null.
HRESULT __stdcall GunXMLEscape(const wchar_t* text, wchar_t** escaped);

// With escaped null only the length is computed. length is in characters and can be null.
HRESULT __stdcall GunXMLEscapeTree(CXmlDocument* document, const wchar_t* text, wchar_t** escaped,
                                   unsigned long* length);
