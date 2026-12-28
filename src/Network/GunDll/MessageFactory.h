// Turns received text into message objects and message objects into text.
//
// Retail: gundll.dll, the message factory, its name lookup, the parse and the serialisation of a
// message.

#pragma once

#include <windows.h>

class CGunMessage;
class CXMLDocument;

// Compares without regard to case. 0 for an unknown name.
unsigned long __stdcall GunMessageCodeFromName(const char* name);

// The message owns the document. null for an unknown type or without memory.
CGunMessage* __stdcall GunCreateMessage(unsigned long type, CXMLDocument* document);

// size is in bytes; the last byte must be 0. E_INVALIDARG for an empty text or without that byte,
// GUN_E_MISSINGOBJECT for an unknown element, E_OUTOFMEMORY for a type that is never received;
// otherwise the error of the XML reader or of Parse. The caller deletes *message.
HRESULT __stdcall GunParseMessage(const char* data, unsigned long size, CGunMessage** message);

// The UTF-8 text with its terminator. The caller frees *bytes with GunFree.
HRESULT __stdcall GunSerializeMessage(CGunMessage* message, char** bytes, unsigned long* length);
