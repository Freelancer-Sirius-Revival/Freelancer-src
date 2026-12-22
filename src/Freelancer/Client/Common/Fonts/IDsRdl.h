// Turns a string resource (IDS) or a wide text into a RenderDisplayList.
//
// Retail: freelancer.exe, the IDS text-to-RDL helpers.

#pragma once

#include "Common/RenderDisplayList.h"

// Bit positions in TextRenderAttributes::Packed.
const unsigned int TEXT_ATTR_FONT_SHIFT = 3;
const unsigned int TEXT_ATTR_RED_SHIFT = 8;
const unsigned int TEXT_ATTR_GREEN_SHIFT = 16;
const unsigned int TEXT_ATTR_BLUE_SHIFT = 24;

// The list takes over the node.
void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node);

void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node);

void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source);

// Deletes every node.
void RdlClear(RenderDisplayList& rdl);

// Add a text with its line breaks. count is in characters. With useTextPtr the nodes keep a pointer
// to text, which must then outlive the list.
void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr);

// The same for a text that can be XML (RDL).
void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr);

// Remove the last paragraph break, also when text follows it. False when there is none.
bool RdlRemoveLastParagraph(RenderDisplayList& rdl);

// Add the text of a resource: an HTML resource with this id or a string table entry, as XML or as
// plain text. False when the resource does not exist.
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl);

// The same without the last paragraph break. A missing resource is replaced by debugText, centred.
// Returns whether the resource exists.
bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText);

// Replace the contents of the list by the text of a resource.
void LoadIDs(RenderDisplayList& rdl, unsigned ids);

// The same without the last paragraph break.
void LoadIDsCut(RenderDisplayList& rdl, unsigned ids);

// The same with a style in front.
void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids);

// rgb holds red in the low byte. Only the lowest bit of bold, italic and underline counts, and the
// low five bits of fontIndex.
TextRenderAttributes PackTextAttributes(unsigned char bold, unsigned char italic,
                                        unsigned char underline, unsigned char fontIndex,
                                        unsigned long rgb);
