// The writers of the parts of an element. They append to out. A name is written as it is; in a value
// '"', '&', '<' and '>' become entities.
//
// Retail: gundll.dll, the XML writer primitives.

#pragma once

#include <string>

void GunXMLAppend(std::wstring& out, const wchar_t* format, ...);

// <name and a space
void GunXMLAppendOpen(std::wstring& out, const char* name);
// name="value" and a space. A null value is written as (null).
void GunXMLAppendAttr(std::wstring& out, const char* name, const wchar_t* value);
void GunXMLAppendAttr(std::wstring& out, const char* name, int value);
// </name> and a space
void GunXMLAppendClose(std::wstring& out, const char* name);

// Closes an element without children, behind its attributes.
inline const wchar_t XML_EMPTY_END[] = L"/>";
// Ends the open tag of an element with children.
inline const wchar_t XML_TAG_END[] = L">";
