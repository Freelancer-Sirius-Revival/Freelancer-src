// The pixel formats of the render pipeline and the classes of formats that can stand in for one
// another ([TextureFormatClasses]).
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp and Src\RenderPipeline\RPUL\Pixel.cpp.

#include "RP9Internal.h"
#include "DACOM/ProfileValue.h"
#include "Decomp/TextBuffer.h"
#include "Render/PixelFormat.h"
#include "Render/Slots.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

// Constants local to this file.
namespace
{
    // The pixel format ids with a descriptor (Render/PixelFormat.h), and all ids with a D3DFORMAT.
    constexpr unsigned int LAST_DESCRIBED_PIXEL_FORMAT = TEXTURE_FORMAT_DXT5;
    constexpr unsigned int PIXEL_FORMAT_ID_COUNT =
        sizeof(g_PixelFormatD3D) / sizeof(g_PixelFormatD3D[0]);

    // A longer line of [TextureFormatClasses] is cut.
    constexpr unsigned int FORMAT_CLASS_LINE_SIZE = 0x400;
} // namespace

unsigned int PixelFormatBitsPerPixel(unsigned int pfID)
{
    return (unsigned int)PixelFormatGetDesc(pfID <= LAST_DESCRIBED_PIXEL_FORMAT ? (int)pfID : 0)->Bpp;
}

unsigned int CDirectX9::PfIndex(unsigned int format)
{
    return (unsigned int)PixelFormatFromD3D(format);
}

// Retail: 0x06d5cbb0
unsigned int CDirectX9::PfToD3d(unsigned int format)
{
    if (format < PIXEL_FORMAT_ID_COUNT)
        return (unsigned int)PixelFormatGetD3DFormats()[format];
    {
        char text[0x2000];
        FormatToBuffer(text, "pf_to_d3d: unknown pfenum passed (%x)", format);
        Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
    }
    return (unsigned int)PixelFormatGetD3DFormats()[0];
}

bool CDirectX9::CheckTextureFormat(unsigned int format, unsigned long usage, D3DRESOURCETYPE rType)
{
    if (NeedDeviceLifetime("check_texture_format() called outside of device lifetime", __FILE__, __LINE__) != GR_OK)
        return true;
    if (format == TEXTURE_FORMAT_UNKNOWN)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW8_BIT].Value == 0 && format == TEXTURE_FORMAT_P8)
        return false;
    // Formats below 16 bits are allowed only as P8 or as a compressed format.
    if (format != TEXTURE_FORMAT_P8 && PixelFormatBitsPerPixel(format) < 16 &&
        FormatClassKeyFromPfID(format) == 0)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT].Value == 0 &&
        PixelFormatBitsPerPixel(format) > 31)
        return false;
    if (m_PipelineStates[Render::PIPELINE_STATE_TEXTURE_ALLOW_DXT].Value == 0 &&
        (int)format >= TEXTURE_FORMAT_DXT1 && (int)format <= TEXTURE_FORMAT_DXT5)
        return false;
    const unsigned int adapterFormat = PfToD3d(m_DisplayPfIndex);
    const unsigned int checkFormat = PfToD3d(format);
    const HRESULT hr = m_D3D->CheckDeviceFormat(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                               (D3DFORMAT)(adapterFormat), usage, rType,
                                               (D3DFORMAT)(checkFormat));
    return hr == D3D_OK;
}

// 0 when no format fits.
unsigned int CDirectX9::FindPixelFormat(const FormatBits& bits) const
{
    for (int id = TEXTURE_FORMAT_P8; id <= TEXTURE_FORMAT_X8R8G8B8; ++id)
    {
        const PixelFormatDesc* const desc = PixelFormatGetDesc(id);
        if ((int)desc->Bpp == bits.Bpp && (int)desc->Red.Bits == bits.Red && (int)desc->Blue.Bits == bits.Blue &&
            (int)desc->Green.Bits == bits.Green && (int)desc->Alpha.Bits == bits.Alpha)
            return (unsigned int)desc->ID;
    }
    return 0;
}

void CDirectX9::AddFormatToClass(unsigned int key, const FormatBits& bits)
{
    const unsigned int format = FindPixelFormat(bits);
    if (format != 0)
        m_FormatClasses[key].push_back(format);
}

// 0 for an uncompressed format.
unsigned int CDirectX9::FormatClassKeyFromPfID(unsigned int pfID)
{
    const int signedValue = (int)pfID;
    if (signedValue <= TEXTURE_FORMAT_DXT1 - 1)
        return 0;
    if (signedValue < (int)PIXEL_FORMAT_ID_COUNT)
        return (unsigned int)PixelFormatGetD3DFormats()[pfID];
    return pfID;
}

void CDirectX9::AddDefaultFormatClasses()
{
    const FormatBits PALETTE_8 = {8, 0, 0, 0, 0};
    const FormatBits RGB_565 = {16, 5, 6, 5, 0};
    const FormatBits RGB_555 = {16, 5, 5, 5, 0};
    const FormatBits ARGB_1555 = {16, 5, 5, 5, 1};
    const FormatBits ARGB_4444 = {16, 4, 4, 4, 4};
    const FormatBits RGB_888 = {24, 8, 8, 8, 0};
    const FormatBits ARGB_8888 = {32, 8, 8, 8, 8};

    const std::map<unsigned int, std::vector<FormatBits>> DEFAULT_CLASSES = {
        {MAKEFOURCC('D', 'A', 'O', 'P'), {PALETTE_8, RGB_565, RGB_555, ARGB_1555, RGB_888, ARGB_8888}},
        {MAKEFOURCC('D', 'A', 'O', 'T'), {RGB_565, RGB_555, ARGB_1555, RGB_888, ARGB_8888}},
        {MAKEFOURCC('D', 'A', 'A', '1'), {ARGB_1555, ARGB_4444, ARGB_8888}},
        {MAKEFOURCC('D', 'A', 'A', '4'), {ARGB_4444, ARGB_8888, ARGB_1555}},
        {MAKEFOURCC('D', 'A', 'A', '8'), {ARGB_8888, ARGB_4444, ARGB_1555}},
        {D3DFMT_DXT1, {ARGB_1555, ARGB_4444}},
        {D3DFMT_DXT2, {ARGB_8888, ARGB_4444}},
        {D3DFMT_DXT3, {ARGB_8888, ARGB_4444}},
        {D3DFMT_DXT4, {ARGB_8888, ARGB_4444}},
        {D3DFMT_DXT5, {ARGB_8888, ARGB_4444}},
    };
    for (const std::pair<const unsigned int, std::vector<FormatBits>>& formatClass : DEFAULT_CLASSES)
    {
        for (const FormatBits& bits : formatClass.second)
            AddFormatToClass(formatClass.first, bits);
    }
}

// Line format: KEY = bpp:r:g:b:a, bpp:r:g:b:a, ... The formats replace those of the class. A line
// that starts with "cle" removes all classes. The text after a semicolon is ignored.
void CDirectX9::ApplyFormatClassLine(char* line)
{
    char* semicolon = strchr(line, ';');
    if (semicolon != nullptr)
        *semicolon = '\0';
    char* cursor = line;
    while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
        ++cursor;
    char const* tokenStart = cursor;
    if (_strnicmp(cursor, "clear", 3) == 0)
    {
        m_FormatClasses.clear();
        return;
    }
    unsigned int key = 0;
    memcpy(&key, tokenStart, sizeof(key));
    m_FormatClasses[key].clear();
    while (*cursor != '\0' && *cursor != '=')
        ++cursor;
    // Also steps past the terminator when there is no '='; the caller's buffer has room for it.
    ++cursor;
    while (*cursor != '\0')
    {
        while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
            ++cursor;
        char const* valueStart = cursor;
        while (*cursor != '\0' && *cursor != ',')
            ++cursor;
        if (*cursor != '\0')
        {
            *cursor = '\0';
            ++cursor;
        }
        if (valueStart == cursor)
            continue;

        FormatBits bits = {};
        sscanf(valueStart, "%d:%d:%d:%d:%d", &bits.Bpp, &bits.Red, &bits.Green, &bits.Blue, &bits.Alpha);
        AddFormatToClass(key, bits);
    }
}

void CDirectX9::LoadFormatClasses()
{
    m_FormatClasses.clear();
    AddDefaultFormatClasses();

    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(IID_IProfileParser, (void**)(&parser)) >= 0)
    {
        void* section = parser->OpenSection("TextureFormatClasses", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            // One more byte, because ApplyFormatClassLine reads one past the end of a line without
            // '='.
            char line[FORMAT_CLASS_LINE_SIZE + 1];
            line[FORMAT_CLASS_LINE_SIZE] = '\0';
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, FORMAT_CLASS_LINE_SIZE) != 0)
            {
                ++lineIndex;
                ApplyFormatClassLine(line);
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
    {
        parser->Release();
        parser = nullptr;
    }
}
