// The textures of text: a string is drawn with GDI into a shared bitmap and copied into 16-bit
// texture pages.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include <windows.h>

class IFont;
struct RpTextureHandle;

// One texture with a part of a string. NextX links the pages of a row, NextY the first pages of the
// rows.
struct FontAtlasPage
{
    RpTextureHandle* Texture;
    unsigned PageW;         // a power of two
    unsigned PageH;         // a power of two
    unsigned ContentH;      // height of the whole string, set after it was drawn
    int SrcX;               // position of this part in the string
    int SrcY;
    unsigned UsedW;         // size of this part
    unsigned UsedH;
    FontAtlasPage* NextX;
    FontAtlasPage* NextY;
};

// Create the shared 256 x 256 bitmap. An old one must be released first.
void FontAtlasEnsureScratch();

// Discard the layouts, the number glyphs and the shared bitmap after a change of the display.
void FontDeviceReset();

void FontAtlasReleaseScratch();

// Destroy the free pages and their textures.
void FontAtlasReleasePagePool();

// Give a string's pages back for reuse. The textures stay. Sets head to null.
void FontAtlasFreePages(FontAtlasPage*& head);

class CFontStringChild;

// For ScreenQuadSetMaterialKey.
unsigned FontAtlasMaterialKey();
void FontAtlasSetMaterialKey(unsigned key);

// The colour of the text that is drawn next: 0xAABBGGRR (PackRGBA).
unsigned FontAtlasDrawColor();
void FontAtlasSetDrawColor(unsigned packedRGBA);
