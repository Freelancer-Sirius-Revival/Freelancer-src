// CFontImp, a TrueType font from fonts.ini. Its pixel height follows the resolution.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include "Common/FixedString.h"
#include "IFont.h"

#include <windows.h>

#include <map>

struct IFileSystem;

// The values for CFontImp::Init.
struct FontDesc
{
    char const* Face;  // Windows font name
    float FixedHeight; // "fixed_height", a fraction of the screen height
    bool Bold;
    bool Italic;
    bool Underline;
};

class CFontImp : public IFont
{
public:
    CFontImp();
    // Copy only before Init: a copy shares the GDI handles, and both destructors delete them.
    CFontImp(CFontImp const& other) = default;
    CFontImp& operator=(CFontImp const& other) = delete;
    // Not virtual. Do not delete a font through IFont.
    ~CFontImp();

    // Sets the nickname. Without an id, the nickname becomes the id too.
    void SetName(char const* nickname);
    // Create the font. Always true.
    bool Init(FontDesc const& desc);

    char const* GetID() override;
    char const* GetName() const override;
    float GetFixedHeight() const override;
    HFONT__* GetHFont() override;
    LOGFONTA const* GetLogFont() override;
    float GetGlyphAdvance(wchar_t ch) override;
    int GetLineHeight() override;
    int GetInitLineHeight() const override;
    void MeasureString(int* outWH, wchar_t const* text, int len) override;
    int ProbeString(int maxWidth, wchar_t const* text, int len) override;
    int GetCharWidths(wchar_t const* text, int len, int* outWidths) override;

private:
    // Create the font with this height in pixels. False when Windows cannot create it.
    bool Realize(int height);
    // The width of the calibration text at this height, divided by width.
    double MeasurePangramRatio(int height, int width);
    // How many pixels to add to the height so that the calibration text takes the share target of
    // the screen width.
    int SearchScaleDelta(float fixed, int screenW, int screenH, float target);
    // The same for the current resolution; the target is the share at 800 x 600. The result is
    // stored per width.
    int ComputeScaleDelta();
    // The same with a target that is rounded differently.
    int ComputeScaleDeltaByRatio();
    // Adjust the height when the resolution has changed since the last call.
    void RefreshScale(bool ratioTarget);

    FixedString<64> m_Name;                 // "nickname"
    FixedString<64> m_ID;                   // the name of the Windows font
    FixedString<64> m_Face;
    float m_FixedHeight;
    int m_InitLineHeight;
    HDC m_Dc;
    LOGFONTA m_LogFont = {};
    HFONT m_Font;
    int m_RealizedHeight;               // the height that was asked for
    TEXTMETRICA m_Metrics = {};
    int m_LayoutGeneration;             // compared with g_FontLayoutGeneration
    std::map<int, int> m_ScaleDeltaByWidth; // pixels to add, per screen width
};

// Read the [TrueType] sections of the file; returns the number of fonts created.
int LoadFonts(char const* path, IFileSystem* filesys);

// Null when there is no font with this nickname. Upper and lower case are the same.
IFont* FindMenuFontImp(char const* nickname);

// Release all fonts and the textures of text.
void FontShutdown();
