// The XML reader of gundll.dll. It builds a document (XMLDocument.h) from received text.
//
// Retail: gundll.dll, the XML reader: driver, handler and lexer.

#pragma once

#include <windows.h>

#include <memory>

class CXMLDocument;

// Replaces the four entities in place and writes the terminator. GUN_E_XML_AMPERSAND for any
// other '&'. For a text without '&' or of length 0 nothing is written.
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length);

// length is in characters. With takeText the document owns text after a success; without it text
// is copied. errorLine and errorColumn get the position of a syntax error and can be null.
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, std::unique_ptr<CXMLDocument>* document,
                              int* errorLine, int* errorColumn);
