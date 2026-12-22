// The fonts and styles of rich text (rich_fonts.ini). LoadFonts in FontImp.h reads the plain fonts.
//
// Retail: freelancer.exe, the rich_fonts.ini loader.

#pragma once

struct IFileSystem;

// "font" of [TrueType] sets a standard font; each [Style] is registered under the CRC-16 of its
// "name".
void LoadRichFontsFromINI(char const* relPath, IFileSystem* filesys);
