// The texture library service: loads the "Texture library" node of a file (DDS and TGA mip
// levels, cube maps, animated frames), chooses pixel formats from the texture format table,
// uploads the levels through the render pipeline, and finds textures by name CRC. Declared in
// TextureLibrary.h.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp and DX8TexLoader_inl.h.

#include "TextureLibrary.h"
#include "Decomp/BitCast.h"
#include "Decomp/MsvcrtCompat.h"
#include "Render/Slots.h"

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "SDK/D3D8Min.h"

// Constants local to this file.
namespace
{
    // The group id LoadTextureGroup hands out when the file has no texture library; no group
    // has it.
    constexpr int NO_TEXTURE_GROUP = -1;
    // ReleasePlaybackReference's result for an id without playback.
    constexpr int UNKNOWN_PLAYBACK = -1;

    // The fixed part of a TGA file before the image id, and the byte offsets of its fields.
    constexpr unsigned long TGA_HEADER_SIZE = 18;
    constexpr unsigned long TGA_ID_LENGTH = 0;        // bytes of image id after the header
    constexpr unsigned long TGA_COLOR_MAP_TYPE = 1;   // 1 when a palette follows the image id
    constexpr unsigned long TGA_IMAGE_TYPE = 2;       // TGAImageType; bit 3 marks run-length coding
    constexpr unsigned long TGA_COLOR_MAP_FIRST = 3;  // 16-bit first palette entry
    constexpr unsigned long TGA_COLOR_MAP_LENGTH = 5; // 16-bit palette entry count
    constexpr unsigned long TGA_COLOR_MAP_BITS = 7;   // bits per palette entry
    constexpr unsigned long TGA_WIDTH = 12;           // 16-bit
    constexpr unsigned long TGA_HEIGHT = 14;          // 16-bit
    constexpr unsigned long TGA_PIXEL_BITS = 16;      // bits per pixel
    constexpr unsigned long TGA_DESCRIPTOR = 17;      // TGA_ORIGIN_TOP, TGA_ORIGIN_RIGHT
    // The image type without the run-length bit, and the run-length bit.
    constexpr unsigned char TGA_IMAGE_TYPE_MASK = 0x7;
    constexpr unsigned char TGA_IMAGE_TYPE_RLE = 0x8;
    // The palette entries a colour-mapped image is read with.
    constexpr unsigned int TGA_PALETTE_ENTRIES = 256;

    // The fields of a [TextureFormatMaps] row: bits per pixel, red, green, blue and alpha bits,
    // and a sixth field that is also matched against the alpha bits.
    constexpr int FORMAT_MAP_FIELDS = 6;
    // TEXTURE_FORMAT_P8 matches the first four fields of a row with this value.
    constexpr unsigned long P8_FORMAT_MAP_BITS = 8;

    // A texture without an "FPS" property plays at this rate.
    constexpr float DEFAULT_FRAMES_PER_SECOND = 24.0f;
    // A playback rate at or below this magnitude leaves the duration unset.
    constexpr float MIN_PLAYBACK_RATE = 1e-5f;
    // Subtracted from a playback's duration in seconds.
    constexpr double PLAYBACK_DURATION_EPSILON = 1e-6;
    constexpr double MILLISECONDS_PER_SECOND = 1000.0;
    constexpr float SECONDS_PER_MILLISECOND = 0.001f;

    // Where a ping-pong playback turns: nowhere, below zero, past the duration.
    constexpr int NO_REFLECTION = 0;
    constexpr int REFLECT_AT_START = 1;
    constexpr int REFLECT_AT_END = 2;
} // namespace

// Types and helpers local to this file.
namespace
{
    static const unsigned long FOUR_CC_DAOP = MAKEFOURCC('D', 'A', 'O', 'P');
    static const unsigned long FOUR_CC_DAOT = MAKEFOURCC('D', 'A', 'O', 'T');
    static const unsigned long FOUR_CC_DAA1 = MAKEFOURCC('D', 'A', 'A', '1');
    static const unsigned long FOUR_CC_DAA4 = MAKEFOURCC('D', 'A', 'A', '4');
    static const unsigned long FOUR_CC_DAA8 = MAKEFOURCC('D', 'A', 'A', '8');
    static const unsigned long SHADING_DDSD_PITCH = 0x8; // DDSD_PITCH in the DDS header flags

    // The start of a DDS file: the "DDS " magic and the DDS_HEADER. The mip levels follow.
    struct DDSPixelFormat
    {
        unsigned long Size;
        unsigned long Flags;
        unsigned long FourCC;
        unsigned long RGBBitCount;
        unsigned long RBitMask;
        unsigned long GBitMask;
        unsigned long BBitMask;
        unsigned long ABitMask;
    };

    struct DDSFileHeader
    {
        unsigned long Magic;
        unsigned long Size;
        unsigned long Flags;
        unsigned long Height;
        unsigned long Width;
        unsigned long PitchOrLinearSize;
        unsigned long Depth;
        unsigned long MipMapCount;
        unsigned long Reserved1[11];
        DDSPixelFormat PixelFormat;
        unsigned long Caps;
        unsigned long Caps2;
        unsigned long Caps3;
        unsigned long Caps4;
        unsigned long Reserved2;
    };

    static_assert(sizeof(DDSFileHeader) == 0x80, "DDS magic and DDS_HEADER");

    // A DXT block covers this many pixels across.
    static const unsigned long DXT_BLOCK_WIDTH = 4;

    // One [TextureFormatMaps] row: each field is a value and a mask that is all ones when the
    // field is set.
    struct TextureFormatMap
    {
        unsigned long Value[FORMAT_MAP_FIELDS];
        unsigned long Mask[FORMAT_MAP_FIELDS];
        unsigned long FourCc;
    };

    std::vector<TextureFormatMap> s_FormatMaps;

    // Profile numbers accept a narrower syntax than general C integer parsing.
    char s_ProfileValue[0x401]; // shared profile scratch

    unsigned long ParseProfileInteger(char* value)
    {
        const size_t span = std::strspn(value, "0123456789truefalsynoxTRUEFALSYNOX+-");
        if (span != 0)
            value[span] = '\0';
        if (_stricmp(value, "true") == 0 || _stricmp(value, "yes") == 0)
            return 1;
        if (_stricmp(value, "false") == 0 || _stricmp(value, "no") == 0)
            return 0;
        if (std::strchr(value, 'x') != nullptr || std::strchr(value, 'X') != nullptr)
            return std::strtoul(value, nullptr, 16);
        // MsvcrtAtoi wraps out-of-range values mod 2^32 like MSVCRT.DLL; the UCRT atoi
        // saturates.
        return (unsigned long)MsvcrtAtoi(value);
    }

    // The supplied output survives a failed parser acquisition.
    // Retail: 0x06ec09a0
    unsigned long ReadProfileInteger(ICOManager* manager, IProfileParser* suppliedParser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out)
    {
        unsigned long localValue;
        unsigned long* value = out != nullptr ? out : &localValue;
        IProfileParser* parser = suppliedParser;
        if (parser != nullptr)
            parser->AddRef();
        else if (manager->QueryInterface(IID_IProfileParser,
                                        (void**)&parser) != GR_OK)
        {
            const unsigned long result = *value;
            if (parser != nullptr)
                parser->Release();
            return result;
        }
        *value = defaultValue;
        void* section = parser->OpenSection(sectionName, IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            if (parser->GetString(section, key, s_ProfileValue, sizeof(s_ProfileValue) - 1) != 0)
                *value = ParseProfileInteger(s_ProfileValue);
            parser->CloseSection(section);
        }
        const unsigned long result = *value;
        parser->Release();
        return result;
    }

    void FormatMapClear()
    {
        s_FormatMaps.clear();
    }

    // A negative field acts as a wildcard because its mask and value both stay zero.
    // Retail: 0x06ebea90
    void FormatMapAppend(int bitsPerPixel, int redBits, int greenBits, int blueBits, int alphaBits, int field5,
                         unsigned long fourCc)
    {
        TextureFormatMap entry;
        std::memset(&entry, 0, sizeof(entry));
        const int fields[FORMAT_MAP_FIELDS] = {bitsPerPixel, redBits, greenBits, blueBits, alphaBits, field5};
        for (int index = 0; index < FORMAT_MAP_FIELDS; ++index)
        {
            if (fields[index] >= 0)
            {
                entry.Value[index] = (unsigned long)fields[index];
                entry.Mask[index] = 0xFFFFFFFF;
            }
        }
        entry.FourCc = fourCc;
        s_FormatMaps.push_back(entry);
    }

    void FormatMapLoadDefaults()
    {
        // The built-in rows, loaded before the [TextureFormatMaps] section.
        FormatMapClear();
        FormatMapAppend(8, 8, 8, 8, -1, 0, FOUR_CC_DAOP);
        FormatMapAppend(-1, -1, -1, -1, 1, 0, FOUR_CC_DAA1);
        FormatMapAppend(-1, -1, -1, -1, 4, 0, FOUR_CC_DAA4);
        FormatMapAppend(-1, -1, -1, -1, 8, 0, FOUR_CC_DAA8);
        FormatMapAppend(-1, -1, -1, -1, -1, 0, FOUR_CC_DAOT);
        FormatMapAppend(-1, -1, -1, -1, -1, 1, FOUR_CC_DAA1);
        FormatMapAppend(-1, -1, -1, -1, -1, 4, FOUR_CC_DAA4);
        FormatMapAppend(-1, -1, -1, -1, -1, -1, FOUR_CC_DAA8);
    }

    void SkipFormatMapCharacters(char*& cursor, const char* characters)
    {
        while (*cursor != '\0' && std::strchr(characters, *cursor) != nullptr)
            ++cursor;
    }

    int ParseFormatMapField(char*& cursor, const char* whitespace, bool advance)
    {
        // The token start is taken before whitespace is skipped.
        char* start = cursor;
        SkipFormatMapCharacters(cursor, whitespace);
        SkipFormatMapCharacters(cursor, "1234567890*");
        *cursor = '\0';
        if (advance)
            ++cursor; // Includes a NUL terminator, which is not restored.
        return std::strchr(start, '*') == nullptr ? MsvcrtAtoi(start) : -1;
    }

    // Read six selectors and a four-byte format code. Only the first three letters of clear are tested.
    void FormatMapParseLine(char* line)
    {
        char* semi = std::strchr(line, ';');
        if (semi != nullptr)
            *semi = '\0';
        char* key = line;
        SkipFormatMapCharacters(key, " \t");
        if (_strnicmp(key, "clear", 3) == 0)
        {
            FormatMapClear();
            return;
        }
        char* value = key;
        while (*value != '\0' && *value != '=')
            ++value;
        *value = '\0';
        ++value;
        SkipFormatMapCharacters(value, " \t");
        if (*value == '\0')
            return;

        char* field = key;
        const int bitsPerPixel = ParseFormatMapField(field, " \t", true);
        const int redBits = ParseFormatMapField(field, " \t:", true);
        const int greenBits = ParseFormatMapField(field, " \t:", true);
        const int blueBits = ParseFormatMapField(field, " \t:", true);
        const int alphaBits = ParseFormatMapField(field, " \t:", true);
        const int field5 = ParseFormatMapField(field, " \t:", false);
        const unsigned long fourCc = MAKEFOURCC(value[0], value[1], value[2], value[3]);
        FormatMapAppend(bitsPerPixel, redBits, greenBits, blueBits, alphaBits, field5, fourCc);
    }

    void FormatMapLoadFromParser(IProfileParser* parser)
    {
        void* section = parser->OpenSection("TextureFormatMaps", IProfileParser::OPEN_SECTION_FLAGS);
        if (section == nullptr)
            return;
        char line[1024]; // Not cleared between reads.
        unsigned long lineIndex = 0;
        while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
        {
            ++lineIndex;
            FormatMapParseLine(line);
        }
        parser->CloseSection(section);
    }

    // Retail: 0x06ebec10
    Genresult InitializeFormatMaps()
    {
        // The defaults come before the separate profile-parser query.
        FormatMapLoadDefaults();
        ICOManager* manager = DACOM_Acquire();
        IProfileParser* parser = nullptr;
        if (manager->QueryInterface(IID_IProfileParser,
                                    (void**)&parser) >= 0)
            FormatMapLoadFromParser(parser);
        if (parser != nullptr)
            parser->Release();
        return GR_OK;
    }

    // Retail: 0x06ed0b80
    int FourCcToFormatID(unsigned long fourCc)
    {
        // Scan the ids after TEXTURE_FORMAT_X8R8G8B8 in PixelFormatGetD3DFormats(); a miss gives 0.
        const unsigned long* const formats = PixelFormatGetD3DFormats();
        for (int index = TEXTURE_FORMAT_X8R8G8B8 + 1; index < (int)_countof(g_PixelFormatD3D); ++index)
        {
            if (formats[index] == fourCc)
                return index;
        }
        return TEXTURE_FORMAT_UNKNOWN;
    }

    void PixelFormatMatchFields(int formatID, unsigned long* out)
    {
        const PixelFormatDesc* descriptor = PixelFormatGetDesc(formatID);
        out[0] = descriptor->Bpp;
        out[1] = descriptor->Red.Bits;
        out[2] = descriptor->Green.Bits;
        out[3] = descriptor->Blue.Bits;
        out[4] = descriptor->Alpha.Bits;
    }

    bool FormatMapRowMatches(const TextureFormatMap& row, int srcID)
    {
        // TEXTURE_FORMAT_P8 uses P8_FORMAT_MAP_BITS for the first four fields; other formats use
        // the pixel-format descriptor.
        if (srcID == TEXTURE_FORMAT_P8)
        {
            if ((row.Mask[0] & P8_FORMAT_MAP_BITS) != row.Value[0])
                return false;
            if ((row.Mask[1] & P8_FORMAT_MAP_BITS) != row.Value[1])
                return false;
            if ((row.Mask[2] & P8_FORMAT_MAP_BITS) != row.Value[2])
                return false;
            if ((row.Mask[3] & P8_FORMAT_MAP_BITS) != row.Value[3])
                return false;
            if (row.Value[4] != 0)
                return false;
            unsigned long fields[5];
            PixelFormatMatchFields(srcID, fields);
            return (row.Mask[5] & fields[4]) == row.Value[5];
        }
        unsigned long fields[5];
        PixelFormatMatchFields(srcID, fields);
        if ((row.Mask[0] & fields[0]) != row.Value[0])
            return false;
        if ((row.Mask[1] & fields[1]) != row.Value[1])
            return false;
        if ((row.Mask[2] & fields[2]) != row.Value[2])
            return false;
        if ((row.Mask[3] & fields[3]) != row.Value[3])
            return false;
        if ((row.Mask[4] & fields[4]) != row.Value[4])
            return false;
        return (row.Mask[5] & fields[4]) == row.Value[5];
    }

    unsigned short ReadU16(const unsigned char* bytes, unsigned long offset)
    {
        return (unsigned short)(bytes[offset] | (bytes[offset + 1] << 8));
    }

    // TGA header: image type (byte 2, bit 3 = run-length coded) and image descriptor (byte 17).
    enum TGAImageType
    {
        TGA_COLOR_MAPPED = 1,
        TGA_GRAYSCALE = 3,
    };
    static const unsigned char TGA_ORIGIN_TOP = 0x20;       // image descriptor bit 5: rows are stored top to bottom
    static const unsigned char TGA_ORIGIN_RIGHT = 0x10;     // image descriptor bit 4: columns are stored right to left

    // The pixel format of the TGA's pixels.
    bool GetTGASourceFormat(const unsigned char* blob, unsigned long* outFormat)
    {
        const unsigned char type = blob[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK;
        if (type == TGA_COLOR_MAPPED && blob[TGA_COLOR_MAP_TYPE] == 1)
            return PixelFormatFind(outFormat, 8, 0, 0, 0, 0);
        if (blob[TGA_PIXEL_BITS] == 16)
            return PixelFormatFind(outFormat, 16, 5, 5, 5, 0);
        if (type == TGA_GRAYSCALE)
            return PixelFormatFind(outFormat, 8, 8, 0, 0, 0);
        const unsigned char bits = type == TGA_COLOR_MAPPED ? blob[TGA_COLOR_MAP_BITS] : blob[TGA_PIXEL_BITS];
        return bits == 32 ? PixelFormatFind(outFormat, 32, 8, 8, 8, 8)
                          : PixelFormatFind(outFormat, 24, 8, 8, 8, 0);
    }

    bool IsTGAHeaderSupported(const unsigned char* blob)
    {
        // The run-length bit (bit 3) is accepted, but run-length packets are not decompressed.
        const unsigned char bits = blob[TGA_PIXEL_BITS];
        return blob[TGA_COLOR_MAP_TYPE] <= 1 && (blob[TGA_IMAGE_TYPE] & (unsigned char)~TGA_IMAGE_TYPE_RLE) <= TGA_GRAYSCALE &&
            (bits == 8 || bits == 15 || bits == 16 || bits == 24 || bits == 32);
    }

    // Retail: 0x06ebf2b0
    bool DecodeTGATexture(const unsigned char* blob, unsigned long* outFormat,
                          unsigned char* palette, unsigned char** outPixels)
    {
        // Source pixels in their own format, the palette, and byte-wise origin flips.
        if (!IsTGAHeaderSupported(blob))
            return false;
        GetTGASourceFormat(blob, outFormat);
        const unsigned char type = blob[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK;
        if (type == TGA_COLOR_MAPPED)
        {
            const unsigned int entryBytes = blob[TGA_COLOR_MAP_BITS] >> 3;
            const unsigned char* sourcePalette = blob + blob[TGA_ID_LENGTH] + TGA_HEADER_SIZE;
            for (unsigned int entry = 0; entry < TGA_PALETTE_ENTRIES; ++entry)
            {
                for (unsigned int byte = 0; byte < entryBytes; ++byte)
                    palette[entry * entryBytes + byte] =
                        sourcePalette[entry * entryBytes + entryBytes - byte - 1];
            }
        }
        const int width = (short)ReadU16(blob, TGA_WIDTH);
        const int height = (short)ReadU16(blob, TGA_HEIGHT);
        const unsigned long pitch = ((PixelFormatGetDesc(*outFormat)->Bpp + 7) >> 3) * width;
        unsigned char* pixels = new unsigned char[height * pitch];
        *outPixels = pixels;
        const unsigned char* source = blob + blob[TGA_ID_LENGTH] + TGA_HEADER_SIZE;
        if (type == TGA_COLOR_MAPPED)
            source += ((short)ReadU16(blob, TGA_COLOR_MAP_FIRST) +
                       (short)ReadU16(blob, TGA_COLOR_MAP_LENGTH)) * 3;
        const bool originTop = (blob[TGA_DESCRIPTOR] & TGA_ORIGIN_TOP) != 0;
        const bool originRight = (blob[TGA_DESCRIPTOR] & TGA_ORIGIN_RIGHT) != 0;
        if (!originTop && !originRight)
            std::memcpy(pixels, source, height * pitch);
        else if (!originRight)
        {
            for (int row = 0; row < height; ++row)
                std::memcpy(pixels + (height - row - 1) * pitch, source + row * pitch, pitch);
        }
        else if (*outFormat == TEXTURE_FORMAT_P8)
        {
            // A top-right origin keeps row order. A bottom-right origin reverses rows too.
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = originTop ? row : height - row - 1;
                for (int column = 0; column < width; ++column)
                    pixels[destinationRow * pitch + width - column - 1] = source[row * pitch + column];
            }
        }
        else
        {
            // Reverses each byte, not each multi-byte pixel.
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = originTop ? row : height - row - 1;
                for (unsigned long byte = 0; byte < pitch; ++byte)
                    pixels[destinationRow * pitch + pitch - byte - 1] = source[row * pitch + byte];
            }
        }
        return true;
    }

    // Whether a TGA file of size bytes, with a supported header, holds everything
    // DecodeTGATexture reads: the header, the image id, the palette of a colour-mapped image
    // and height rows of pixels. Run-length packets are not decompressed, so a run-length file
    // is shorter than its rows.
    bool TGAImageFitsFile(const unsigned char* blob, unsigned long size)
    {
        unsigned long format = 0;
        GetTGASourceFormat(blob, &format);
        const long long width = (short)ReadU16(blob, TGA_WIDTH);
        const long long height = (short)ReadU16(blob, TGA_HEIGHT);
        if (width < 0 || height < 0)
            return false;
        const long long pitch = (long long)((PixelFormatGetDesc(format)->Bpp + 7) >> 3) * width;
        long long pixelStart = (long long)TGA_HEADER_SIZE + blob[TGA_ID_LENGTH];
        if ((blob[TGA_IMAGE_TYPE] & TGA_IMAGE_TYPE_MASK) == TGA_COLOR_MAPPED)
        {
            const long long paletteEnd = pixelStart + (long long)TGA_PALETTE_ENTRIES * (blob[TGA_COLOR_MAP_BITS] >> 3);
            if (paletteEnd > (long long)size)
                return false;
            const long long mapEntries = (long long)(short)ReadU16(blob, TGA_COLOR_MAP_FIRST) + (short)ReadU16(blob, TGA_COLOR_MAP_LENGTH);
            if (mapEntries < 0)
                return false;
            pixelStart += mapEntries * 3;
        }
        return pixelStart + height * pitch <= (long long)size;
    }

    Genresult PipeDestroyTexture(IRenderPipeline* pipeline, RpTextureHandle* handle)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->DestroyTexture(handle);
    }

    const TextureEntry* PlaybackSource(const TexturePlayback* entry)
    {
        return entry->Source;
    }

    float EffectivePlaybackRate(const TexturePlayback* entry)
    {
        return entry->UseLocalRate ? entry->LocalRate : PlaybackSource(entry)->TileRate;
    }

    double PlaybackDuration(unsigned int count, float rate)
    {
        // The zero-extended count converts as a 64-bit integer, is divided by the float rate,
        // and the epsilon is subtracted in double. The count is a frame vector's size, below
        // 2^31, so its conversion is exact in every precision mode.
        return (double)(long long)count / rate - PLAYBACK_DURATION_EPSILON;
    }

    void RecomputePlaybackDuration(TexturePlayback* entry)
    {
        const float rate = EffectivePlaybackRate(entry);
        if (std::fabs(rate) > MIN_PLAYBACK_RATE)
            entry->TotalDuration = PlaybackDuration((unsigned int)entry->Source->Frames.size(), rate);
    }

    unsigned int TruncatePlaybackFrame(double value)
    {
        // The low 32 bits of a truncating signed 64-bit conversion (the integer-indefinite
        // value for NaN and overflow).
        return (unsigned int)(long long)value;
    }
} // namespace

// Use the source's TileRate until SetLocalRate supplies an override.
// Retail: 0x06ebe5d0
void TexturePlayback::Initialize(TextureEntry* entry)
{
    Source = entry;
    UseLocalRate = false;
    PlaybackDirection = 1.0f;
    CurrentFrame = 0;
    FrameCount = (unsigned int)entry->Frames.size();
    ElapsedTime = 0.0;
    TotalDuration = 0.0;
    WrapMode = TEXTURE_WRAP_LOOP;
    const float rate = entry->TileRate;
    if (std::fabs(rate) > MIN_PLAYBACK_RATE)
        TotalDuration = PlaybackDuration(FrameCount, rate);
}

// Checks the live source count; the cached count is not updated.
// Retail: 0x06ebe940
Genresult TexturePlayback::SetFrame(unsigned int index)
{
    if (Source->Frames.data() == nullptr || index >= Source->Frames.size())
        return GR_GENERIC;
    CurrentFrame = index;
    return GR_OK;
}

// Computes fmod even for an empty source; it writes the result before
// calling the bounds setter and discards that return.
// Retail: 0x06ebe8c0
void TexturePlayback::SetElapsed(float seconds)
{
    ElapsedTime = (double)seconds;
    const double count = (double)Source->Frames.size();
    const double cyclicFrame =
        std::fmod((double)EffectivePlaybackRate(this) * ElapsedTime, count);
    CurrentFrame = TruncatePlaybackFrame(std::floor(cyclicFrame));
    SetFrame(CurrentFrame);
}

// Convert milliseconds to seconds and apply the wrap mode before selecting the frame.
// Retail: 0x06ebe660
void TexturePlayback::Advance(float milliseconds)
{
    // Each sum is rounded to double when it is stored to ElapsedTime, and the
    // comparisons use that rounded value.
    if (FrameCount == 0)
        FrameCount = (unsigned int)Source->Frames.size();
    if (FrameCount <= 1)
        return;
    const double zero = 0.0;
    const double delta = milliseconds * SECONDS_PER_MILLISECOND;
    double* elapsed = &ElapsedTime;
    const double* duration = &TotalDuration;
    float* direction = &PlaybackDirection;
    float seconds = 0.0f;
    switch (WrapMode)
    {
    case TEXTURE_WRAP_CLAMP:
    {
        // Below the duration the sum, otherwise the duration (NaN too); then anything not
        // above zero (NaN too) becomes zero.
        const double next = delta + *elapsed;
        *elapsed = next;
        double clamped = *duration;
        if (next < *duration)
            clamped = next;
        if (!(clamped > zero))
            clamped = zero;
        seconds = (float)clamped;
        break;
    }
    case TEXTURE_WRAP_LOOP:
    {
        const double roundedNext = delta + *elapsed;
        *elapsed = roundedNext;
        seconds = (float)std::fmod(roundedNext, *duration);
        break;
    }
    case TEXTURE_WRAP_PING_PONG:
    {
        const double roundedNext = *direction * delta + *elapsed;
        *elapsed = roundedNext;
        int reflection = NO_REFLECTION;
        if (*direction < zero && roundedNext < zero)
            reflection = REFLECT_AT_START;
        else if (*direction > zero && roundedNext > *duration)
            reflection = REFLECT_AT_END;
        else
            seconds = (float)roundedNext;
        if (reflection == NO_REFLECTION)
            break;

        const double remainder = std::fmod(roundedNext, *duration);
        if (reflection == REFLECT_AT_START)
            seconds = static_cast<float>(-remainder);
        else
            seconds = static_cast<float>(*duration - remainder);
        *direction = -*direction;
        break;
    }
    default:
        break;
    }
    SetElapsed(seconds);
}

CTexLibAggregate::CTexLibAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CTexLibAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CTexLibAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CTexLibAggregate::Release()
{
    return m_Owner->Release();
}

CTextureLibraryController::CTextureLibraryController(CTextureLibrary* owner) : m_Owner(owner) {}

// Retail: 0x06ec6880
Genresult DACOM_API CTextureLibraryController::QueryInterface(const char* iid, void** out)
{
    // Exact IID match; the face is AddRef'd before *out is written.
    IDAComponent* face = nullptr;
    if (std::strcmp(iid, IID_ITextureLibraryA) == 0 ||
        std::strcmp(iid, IID_ITextureLibrary2) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        face = &m_Owner->m_Aggregate;
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CTextureLibraryController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

// Retail: 0x06ec6940
unsigned long DACOM_API CTextureLibraryController::Release()
{
    if (m_Owner->m_RefCount != 0)
        --m_Owner->m_RefCount;
    const unsigned long next = m_Owner->m_RefCount;
    if (next == 0)
    {
        CTextureLibrary* deleteOwner = m_Owner;
        deleteOwner->m_RefCount = 1;
        delete deleteOwner;
    }
    return next;
}

// Retail: 0x06ec06f0
Genresult DACOM_API CTexLibAggregate::Initialize()
{
    m_Owner->m_SquareTexturesOnly = 0;
    m_Owner->m_MaxTextureWidth = 0;
    m_Owner->m_MaxTextureHeight = 0;
    const Genresult pipelineResult = m_Owner->m_AggregateOwner->QueryInterface(
        IID_IRenderPipeline8B, (void**)&m_Owner->m_Pipeline);
    if (pipelineResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__, __LINE__,
              "TextureLibrary: init: unable to acquire IID_IRenderPipeline");
        return GR_GENERIC;
    }
    m_Owner->m_Pipeline->Release(); // borrowed for the aggregate lifetime.

    InitializeFormatMaps();

    ICOManager* manager = DACOM_Acquire();
    IProfileParser* parser = nullptr;
    if (manager->QueryInterface(IID_IProfileParser,
                                (void**)&parser) >= 0)
    {
        parser->AddRef();
        unsigned long value = 1;
        void* section = parser->OpenSection("TextureLibrary", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            if (parser->GetString(section, "TEXTURE_LOD_LOAD", s_ProfileValue, sizeof(s_ProfileValue) - 1) != 0)
                value = ParseProfileInteger(s_ProfileValue);
            parser->CloseSection(section);
        }
        parser->Release();
        m_Owner->SetGenericSlot(TEXTURE_SLOT_LOD_LOAD, value);
        ReadProfileInteger(manager, parser, "TextureLibrary", "TEXTURE_LOD_LOAD_MIN", 0, &value);
        m_Owner->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, value);
    }
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

void CTextureLibrary::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_Outer = outer;
    if (m_Outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CTextureLibrary::CTextureLibrary()
    : m_RefCount(1), m_AggregateOwner(nullptr), m_Outer(nullptr), m_Controller(this), m_Pipeline(nullptr), m_CapabilitiesCached(false), m_SquareTexturesOnly(1), m_MaxTextureWidth(256), m_MaxTextureHeight(256), m_NextPlaybackID(1), m_NextGroupID(1)
{
    m_Aggregate.SetOwner(this);
    std::memset(m_GenericSlots, 0, sizeof(m_GenericSlots));
}

// Retail: 0x06ec0b80
Genresult CTextureLibrary::RefreshDeviceAbilities()
{
    // All three fields are refreshed whatever the results.
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &m_SquareTexturesOnly);
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, &m_MaxTextureWidth);
    m_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, &m_MaxTextureHeight);
    m_CapabilitiesCached = true;
    return GR_OK;
}

void CTextureLibrary::DestroyEntry(TextureEntry* entry)
{
    if (entry == nullptr)
        return;
    // Frames select borrowed children. Only the canonical record owns its handle.
    if (entry->GPUHandle != nullptr)
        PipeDestroyTexture(m_Pipeline, entry->GPUHandle);
    delete entry;
}

// The recursion comes before the signed decrement and passes cleanup on.
// Retail: 0x06ec0bd0
int CTextureLibrary::ReleaseEntryReference(TextureEntry* entry, bool cleanup)
{
    if (entry->Frames.data() != nullptr && entry->Frames.size() > 1)
    {
        for (size_t index = 0; index < entry->Children.size(); ++index)
            ReleaseEntryReference(entry->Children[index], cleanup);
    }
    entry->RefCount = (int)((unsigned int)entry->RefCount - 1);
    const int remaining = entry->RefCount;
    if (remaining > 0 || !cleanup)
        return remaining;

    const unsigned long key = DACOM_CRC::GetCRC32(entry->GetName());
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(key);
    TextureEntry* indexed = found->second;
    DestroyEntry(indexed);
    m_CanonicalRecords.erase(found);
    return remaining;
}

// Retail: 0x06ec0e50
void CTextureLibrary::StoreByNameCRC(TextureEntry* entry)
{
    // Unique unsigned CRC key; a duplicate insert leaves the stored entry.
    entry->CRC = DACOM_CRC::GetCRC32(entry->GetName());
    m_CanonicalRecords.insert(std::make_pair(entry->CRC, entry));
}

// *out is written before the two owned vectors are filled.
// Retail: 0x06ec0f10
bool CTextureLibrary::CreateTextureRecord(RpTextureHandle* gpuHandle, const char* name,
                                          TextureEntry** out, bool retain)
{
    TextureEntry* entry = new TextureEntry();
    entry->SetName(name);
    *out = entry;
    entry->GPUHandle = gpuHandle;
    StoredTextureFrame frame = {};
    frame.UV[2] = 1.0f;
    frame.UV[3] = 1.0f;
    entry->Frames.push_back(frame);
    entry->Children.push_back(entry);
    StoreByNameCRC(entry);
    if (retain)
        AddRefEntryRecursive(entry);
    return true;
}

// Retail: 0x06ec0540
CTextureLibrary::~CTextureLibrary()
{
    // Clears the format maps; the canonical records are released by GarbageCollect, not by
    // the map node destructor.
    FormatMapClear();
}

// Retail: 0x06ec0bc0
Genresult CTextureLibrary::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    m_AggregateOwner = desc->Outer;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CTextureLibrary::AddRef()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->AddRef();
}

unsigned long DACOM_API CTextureLibrary::Release()
{
    IDAComponent* controlling = m_Outer != nullptr ? m_Outer : &m_Controller;
    return controlling->Release();
}

// Helpers local to this file.
namespace
{
    FileSystemDesc MakeTextureDescriptor(const char* name)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        return desc;
    }

    bool ReadTextureProperty(IFileSystem* fileSystem, const char* name, void* buffer,
                             unsigned long size)
    {
        FileSystemDesc desc = MakeTextureDescriptor(name);
        const int handle = fileSystem->OpenByDesc(&desc);
        if (handle == NO_FILE_HANDLE)
            return false;
        unsigned long bytesRead = 0;
        const int result = fileSystem->Read((unsigned long)handle, buffer,
                                            size, &bytesRead, 0);
        fileSystem->CloseFile((unsigned long)handle);
        return result != 0 && bytesRead == size;
    }
} // namespace

// Load numbered child textures first. Each frame selects a child and a UV rectangle.
Genresult CTextureLibrary::LoadLegacyTextureRecord(IFileSystem* rootFileSystem,
                                                  IFileSystem* textureFileSystem,
                                                  const char* name, TextureEntry** out,
                                                  bool retain)
{
    unsigned long textureCount = 0;
    if (!ReadTextureProperty(textureFileSystem, "Texture count", &textureCount, sizeof(textureCount)))
        return GR_NOT_FOUND;
    std::vector<TextureEntry*> children;
    children.reserve(textureCount);
    for (unsigned long index = 0; index < textureCount; ++index)
    {
        const std::string childName = std::string(name) + "_" + std::to_string(index);
        FileSystemDesc desc = MakeTextureDescriptor(childName.c_str());
        TextureEntry* child;
        if (LoadTextureRecord(rootFileSystem, &desc, &child, true) < 0)
        {
            for (size_t childIndex = 0; childIndex < children.size(); ++childIndex)
            {
                if (children[childIndex] != nullptr)
                    ReleaseEntryReference(children[childIndex], true);
            }
            return GR_GENERIC;
        }
        children.push_back(child);
    }
    float framesPerSecond = DEFAULT_FRAMES_PER_SECOND;
    float storedFramesPerSecond;
    if (ReadTextureProperty(textureFileSystem, "FPS", &storedFramesPerSecond, sizeof(storedFramesPerSecond)))
        framesPerSecond = storedFramesPerSecond;
    unsigned long frameCount = 0;
    // Late-property failures do not release earlier child refs.
    if (!ReadTextureProperty(textureFileSystem, "Frame count", &frameCount, sizeof(frameCount)))
        return GR_GENERIC;
    StoredTextureFrame defaultFrame = {};
    defaultFrame.UV[2] = 1.0f;
    defaultFrame.UV[3] = 1.0f;
    std::vector<StoredTextureFrame> frames(frameCount, defaultFrame);
    unsigned long frameBytes = frameCount * sizeof(StoredTextureFrame);
    FileSystemDesc rectDesc = MakeTextureDescriptor("Frame rects");
    const int rectHandle = textureFileSystem->OpenByDesc(&rectDesc);
    if (rectHandle == NO_FILE_HANDLE)
        return GR_GENERIC;
    if (frameBytes == 0)
        frameBytes = textureFileSystem->GetSize((unsigned long)rectHandle, 0);
    unsigned long bytesRead = 0;
    const int readResult = textureFileSystem->Read((unsigned long)rectHandle,
                                                  frames.data(), frameBytes, &bytesRead, 0);
    textureFileSystem->CloseFile((unsigned long)rectHandle);
    if (readResult == 0 || bytesRead != frameBytes)
        return GR_GENERIC;
    TextureEntry* entry = new TextureEntry();
    entry->SetName(name);
    *out = entry;
    entry->Frames.resize(frameCount, defaultFrame);
    for (unsigned long index = 0; index < frameCount; ++index)
    {
        const StoredTextureFrame* source = &frames[index];
        StoredTextureFrame* destination = &entry->Frames[index];
        destination->ChildIndex = source->ChildIndex;
        // Plain float copies (docs/deviations.md, "Float copies through the x87 stack are plain
        // assignments").
        for (int corner = 0; corner < 4; ++corner)
            destination->UV[corner] = source->UV[corner];
    }
    entry->TileRate = framesPerSecond;
    entry->Children.resize(textureCount, nullptr);
    for (unsigned long index = 0; index < textureCount; ++index)
    {
        if (children[index] != nullptr)
        {
            entry->Children[index] = children[index];
            ReleaseEntryReference(children[index], false);
        }
    }
    StoreByNameCRC(entry);
    if (retain && *out != nullptr)
        AddRefEntryRecursive(*out);
    return GR_OK;
}

// Types and helpers local to this file.
namespace
{
    struct TextureFileMap
    {
        IFileSystem* FileSystem;
        int File;
        int Mapping;
        unsigned long Size;
        unsigned char* View;

        TextureFileMap(IFileSystem* fileSystem, const char* name)
            : FileSystem(fileSystem), File(NO_FILE_HANDLE), Mapping(NO_FILE_HANDLE), Size(0), View(nullptr)
        {
            FileSystem->AddRef();
            FileSystemDesc desc = MakeTextureDescriptor(name);
            File = FileSystem->OpenByDesc(&desc);
            if (File == NO_FILE_HANDLE)
                return;

            Size = FileSystem->GetSize(File, 0);
            Mapping = FileSystem->CreateMapping(File, 0, PAGE_READONLY, 0, 0, 0);
            if (Mapping != NO_FILE_HANDLE)
                View = static_cast<unsigned char*>(FileSystem->MapFileView(Mapping, FILE_MAP_READ, 0, 0, 0));
        }

        // Retail: 0x06ec02b0
        ~TextureFileMap()
        {
            // The mapping and the file are both closed with CloseFile.
            if (File != NO_FILE_HANDLE)
            {
                if (Mapping != NO_FILE_HANDLE)
                {
                    if (View != nullptr)
                        FileSystem->UnmapFileView(View);
                    FileSystem->CloseFile(Mapping);
                }
                FileSystem->CloseFile(File);
            }
            FileSystem->Release();
        }
    };

    struct TextureDDSCursor
    {
        const unsigned char* Pixels;
        unsigned long Bytes;
        unsigned long MinimumBlock;
        unsigned long Width;
        unsigned long Height;

        // Retail: 0x06ec0310
        void Advance()
        {
            // No dimension floor and no block-grid recalculation.
            Pixels += Bytes;
            Bytes >>= 2;
            if (Bytes < MinimumBlock)
                Bytes = MinimumBlock;
            Width >>= 1;
            Height >>= 1;
        }
    };

    void TextureDDSWarning(int line, const char* format, const char* name, int mip = 0)
    {
        char message[8192];
        std::sprintf(message, format, name, mip);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__,
              line, message);
    }

    unsigned long RoundTexturePowerOfTwo(unsigned long value)
    {
        if ((value & (value - 1)) == 0)
            return value;
        unsigned int shift = 0;
        while (value != 1)
        {
            value >>= 1;
            ++shift;
        }
        return 1UL << ((shift + 1) & 31);
    }
} // namespace

// Halve both dimensions in place and return the number of leading mip levels to skip.
// Retail: 0x06ec1110
unsigned long CTextureLibrary::SelectTextureMipLevels(unsigned long* width, unsigned long* height)
{
    unsigned long count = 0;
    const unsigned long limit = m_GenericSlots[TEXTURE_SLOT_LOD_SIZE_LIMIT];
    if (limit == 0)
        return count;

    while (*width > limit || *height > limit)
    {
        *width >>= 1;
        *height >>= 1;
        ++count;
    }
    return count;
}

// Retail: 0x06ec0d50
Genresult CTextureLibrary::SelectTextureDimensions(unsigned long width, unsigned long height,
                                                  unsigned long* outWidth, unsigned long* outHeight)
{
    // The inputs are written out before the zero test, then the power-of-two and square
    // policies apply.
    *outWidth = width;
    *outHeight = height;
    if (width == 0 || height == 0)
        return GR_GENERIC;
    if (m_GenericSlots[TEXTURE_SLOT_POWER_OF_TWO] == 1 || m_GenericSlots[TEXTURE_SLOT_POWER_OF_TWO] == 2)
    {
        *outWidth = RoundTexturePowerOfTwo(*outWidth);
        *outHeight = RoundTexturePowerOfTwo(*outHeight);
    }
    bool square = m_GenericSlots[TEXTURE_SLOT_SQUARE] == 2;
    if (m_GenericSlots[TEXTURE_SLOT_SQUARE] == 1)
    {
        RefreshDeviceAbilities();
        square = *outWidth != *outHeight && m_SquareTexturesOnly != 0;
    }
    if (square)
    {
        const unsigned long maximum = *outWidth > *outHeight ? *outWidth : *outHeight;
        *outWidth = maximum;
        *outHeight = maximum;
    }
    return GR_OK;
}

// Uploads in the DDS source format, walking the mapped file's mip levels.
// Retail: 0x06ebfd20
Genresult CTextureLibrary::LoadDDSTexture(IFileSystem* fileSystem, const char* name, RpTextureHandle** outHandle)
{
    TextureFileMap map(fileSystem, "MIPS");
    if (map.File == NO_FILE_HANDLE || map.Mapping == NO_FILE_HANDLE || map.View == nullptr)
        return GR_NOT_FOUND;
    struct TextureReference
    {
        IRPTexture* Pointer;
        TextureReference() : Pointer(nullptr) {}
        ~TextureReference() { if (Pointer != nullptr) Pointer->Release(); }
    } texture;
    if (m_Pipeline->QueryInterface(IID_IRPTexture, (void**)&texture.Pointer) != GR_OK)
    {
        TextureDDSWarning(__LINE__, "load_dds_mips: %s: couldnt acquire IRPTexture!", name);
        return GR_GENERIC;
    }
    D3DXIMAGE_INFO info;
    if (texture.Pointer->GetImageInfo(&info, map.Size, map.View) < 0 || info.ImageFileFormat != D3DXIFF_DDS)
    {
        TextureDDSWarning(__LINE__, "load_dds_mips: %s: couldnt load dds info!", name);
        return GR_GENERIC;
    }
    unsigned long sourceFormat = (unsigned long)PixelFormatFromD3D(info.Format);
    const DDSFileHeader* header = (const DDSFileHeader*)map.View;
    const bool pitchFlag = (header->Flags & SHADING_DDSD_PITCH) != 0;
    unsigned long minimumBlock = 1;
    if (!pitchFlag)
    {
        switch (header->PixelFormat.FourCC)
        {
        case D3DFMT_DXT1: minimumBlock = 8; break;
        case D3DFMT_DXT2:
        case D3DFMT_DXT3:
        case D3DFMT_DXT4:
        case D3DFMT_DXT5: minimumBlock = 16; break;
        default:
            TextureDDSWarning(__LINE__, "load_dds_mips: %s: unknown dds format!", name);
            return GR_GENERIC;
        }
    }
    unsigned long width = info.Width;
    unsigned long height = info.Height;
    unsigned long skip = 0;
    unsigned long levels = 1;
    if (m_GenericSlots[TEXTURE_SLOT_LOD_LOAD] != 0)
    {
        skip = SelectTextureMipLevels(&width, &height);
        levels = info.MipLevels - skip;
        if ((int)levels <= 0)
            return GR_GENERIC;
    }
    unsigned long destinationWidth;
    unsigned long destinationHeight;
    SelectTextureDimensions(width, height, &destinationWidth, &destinationHeight);
    unsigned long targetFormat = (unsigned long)PixelFormatFromD3D(0);
    PickGPUFormat(&sourceFormat, &targetFormat);
    unsigned int gpuFormat = targetFormat;
    RpTextureHandle* handle = nullptr;
    if (m_Pipeline->CreateTexture(destinationWidth, destinationHeight, &gpuFormat, levels, 0, &handle) < 0)
    {
        TextureDDSWarning(__LINE__, "load_dds_mips: %s: failed to create texture!", name);
        return GR_GENERIC;
    }
    TextureDDSCursor cursor = {map.View + sizeof(DDSFileHeader),
        pitchFlag ? header->PitchOrLinearSize * header->Height : header->PitchOrLinearSize,
        minimumBlock, header->Width, header->Height};
    for (unsigned long index = 0; index < skip; ++index)
        cursor.Advance();
    unsigned int uploadFormat = sourceFormat;
    for (unsigned long level = 0; level < levels; ++level)
    {
        // The linear byte size is divided by the width's block count.
        const unsigned long pitch = pitchFlag ? header->PixelFormat.RGBBitCount / 8 * cursor.Width
            : cursor.Bytes / ((cursor.Width + DXT_BLOCK_WIDTH - 1) / DXT_BLOCK_WIDTH);
        if (m_Pipeline->SetTextureLevelData(handle, level, cursor.Width, cursor.Height, pitch,
                                          &uploadFormat, cursor.Pixels, nullptr, nullptr) < 0)
        {
            TextureDDSWarning(__LINE__, "load_dds_mips: %s: dx couldnt load mip %d !", name,
                              (int)(skip + level));
            return GR_GENERIC;
        }
        cursor.Advance();
    }
    // Upload errors do not destroy the allocated handle.
    *outHandle = handle;
    return handle != nullptr ? GR_OK : GR_GENERIC;
}

// Types and helpers local to this file.
namespace
{
    struct TextureTGAMap
    {
        int File;
        unsigned long Size;
        int Mapping;
        unsigned char* View;
        IFileSystem* FileSystem;

        TextureTGAMap() : File(NO_FILE_HANDLE), Size(0), Mapping(0), View(nullptr), FileSystem(nullptr) {}

        void CloseResources()
        {
            if (File != NO_FILE_HANDLE)
            {
                if (Mapping != NO_FILE_HANDLE)
                {
                    if (View != nullptr)
                    {
                        FileSystem->UnmapFileView(View);
                        View = nullptr;
                    }
                    FileSystem->CloseFile(Mapping);
                }
                FileSystem->CloseFile(File);
                File = NO_FILE_HANDLE;
            }
            if (FileSystem != nullptr)
            {
                FileSystem->Release();
                FileSystem = nullptr;
            }
        }

        ~TextureTGAMap()
        {
            // The static array is torn down in reverse, all ten records.
            CloseResources();
        }

        void Open(IFileSystem* source, const char* name, int findHandle)
        {
            if (FileSystem != source)
            {
                if (FileSystem != nullptr)
                    FileSystem->Release();
                FileSystem = source;
                source->AddRef();
            }
            FileSystemDesc desc = MakeTextureDescriptor(name);
            desc.FindHandle = findHandle;
            File = FileSystem->OpenByDesc(&desc);
            if (File == NO_FILE_HANDLE)
                return;

            Size = FileSystem->GetSize(File, 0);
            Mapping = FileSystem->CreateMapping(File, 0, PAGE_READONLY, 0, 0, 0);
            if (Mapping != NO_FILE_HANDLE)
                View = static_cast<unsigned char*>(FileSystem->MapFileView(Mapping, FILE_MAP_READ, 0, 0, 0));
        }
    };

    // One mapped record per mip file, MIP0 to MIP9.
    const int TGA_MIP_RECORD_COUNT = 10;

    TextureTGAMap* TGAMappedResources()
    {
        // Lazily constructed persistent records, kept also for failed mappings.
        static TextureTGAMap records[TGA_MIP_RECORD_COUNT];
        return records;
    }

    // Closes every record that holds a mapped view; records whose mapping failed are left to
    // the atexit teardown.
    void CloseMappedTGARecords(TextureTGAMap* maps)
    {
        for (int index = 0; index < TGA_MIP_RECORD_COUNT; ++index)
        {
            if (maps[index].View != nullptr)
                maps[index].CloseResources();
        }
    }

    void TextureTGAWarning(int line, const char* format, ...)
    {
        char message[8192];
        va_list arguments;
        va_start(arguments, format);
        std::vsprintf(message, format, arguments);
        va_end(arguments);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__,
              line, message);
    }

    // Maps the files MIP0 to MIP9 of the texture. outCount is the number of valid ones. False when
    // there is no such file or too many.
    bool MapTGALevels(IFileSystem* fileSystem, const char* name, TextureTGAMap* maps, int& outCount)
    {
        WIN32_FIND_DATAA findData;
        const int findHandle = fileSystem->FindFirst("MIP*",
                                                 &findData);
        if (findHandle == NO_FILE_HANDLE || (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            return false;
        int count = 0;
        int largestIndex = 0;
        do
        {
            if (findData.cFileName[4] != '\0')
            {
                TextureTGAWarning(__LINE__, "load_tga_mips: %s: too many mips; switch file to dxtn", name);
                // The search ends and the mips mapped so far are closed, so no later texture reads
                // them.
                fileSystem->FindClose(findHandle);
                CloseMappedTGARecords(maps);
                return false;
            }
            const int index = (signed char)findData.cFileName[3] - '0';
            // Mip files are MIP0 to MIP9, one record each.
            if (index < 0 || index >= TGA_MIP_RECORD_COUNT)
            {
                TextureTGAWarning(__LINE__, "load_tga_mips: %s: %s is no mip name from MIP0 to MIP9; "
                                  "the file is left out", name, findData.cFileName);
                continue;
            }
            if (index >= largestIndex)
                largestIndex = index;
            TextureTGAMap& map = maps[index];
            map.Open(fileSystem, findData.cFileName, findHandle);
            if (map.File == NO_FILE_HANDLE || map.Mapping == NO_FILE_HANDLE || map.View == nullptr)
                TextureTGAWarning(__LINE__, "load_tga_mips: %s: mip %d invalid", name, index);
            else
                ++count;
        } while (fileSystem->FindNext(findHandle, &findData) != 0);
        fileSystem->FindClose(findHandle);
        if (largestIndex + 1 != count)
            TextureTGAWarning(__LINE__,
                "load_tga_mips: %s: detected missing mips; expected %d mips; largest found %d",
                name, count, largestIndex);
        outCount = count;
        return true;
    }
} // namespace

// Uploads the mapped mip file to the texture level. A missing or unsupported file leaves the level
// as it is.
void CTextureLibrary::UploadTGALevel(RpTextureHandle* handle, int level, unsigned long mip, const char* name)
{
    const TextureTGAMap& map = TGAMappedResources()[mip];
    const unsigned char* blob = map.View;
    if (blob == nullptr)
        return;
    const unsigned long size = map.Size;
    if (size < TGA_HEADER_SIZE)
    {
        TextureTGAWarning(__LINE__, "load_tga_mips: %s: mip %lu holds %lu bytes, fewer than a "
                          "TGA header; the mip is left out", name, mip, size);
        return;
    }
    if (!IsTGAHeaderSupported(blob))
    {
        TextureTGAWarning(__LINE__, "load_tga_mips: %s: mip invalid!", name);
        return;
    }
    if (!TGAImageFitsFile(blob, size))
    {
        TextureTGAWarning(__LINE__, "load_tga_mips: %s: mip %lu holds %lu bytes, fewer than "
                          "its header describes (run-length TGA files are not supported); "
                          "the mip is left out", name, mip, size);
        return;
    }
    unsigned long uploadFormat = 0;
    unsigned char palette[TGA_PALETTE_ENTRIES * (0xff >> 3)]; // Byte-sized palette depth: at most 31 bytes/entry.
    unsigned char* pixels = nullptr;
    DecodeTGATexture(blob, &uploadFormat, palette, &pixels);
    const int width = (short)ReadU16(blob, TGA_WIDTH);
    const int height = (short)ReadU16(blob, TGA_HEIGHT);
    const unsigned long pitch = ((PixelFormatGetDesc(uploadFormat)->Bpp + 7) >> 3) * width;
    unsigned int format = uploadFormat;
    const Genresult result = m_Pipeline->SetTextureLevelData(handle, level, width, height, pitch,
        &format, pixels, nullptr, uploadFormat == TEXTURE_FORMAT_P8 ? palette : nullptr);
    delete[] pixels;
    if (result < 0)
        TextureTGAWarning(__LINE__, "load_tga_mips: %s: dx couldnt load mip %d !", name, mip);
}

// Enumerates the MIP files by wildcard and uploads in the source format; the levels are
// not read in sequence from MIP0.
// Retail: 0x06ebf670
Genresult CTextureLibrary::LoadTGATexture(IFileSystem* fileSystem, const char* name, RpTextureHandle** outHandle)
{
    TextureTGAMap* maps = TGAMappedResources();
    int count;
    if (!MapTGALevels(fileSystem, name, maps, count))
        return GR_NOT_FOUND;

    RpTextureHandle* handle = nullptr;
    unsigned long sourceFormat = 0;
    unsigned long skip = 0;
    int levels = 0;
    const unsigned char* header = maps[0].View;
    // MIP0 gives the texture's format and size; a texture without it is not created.
    if (header == nullptr || maps[0].Size < TGA_HEADER_SIZE)
        TextureTGAWarning(__LINE__, "load_tga_mips: %s: has no readable MIP0; the texture is not "
                          "loaded", name);
    else if (GetTGASourceFormat(header, &sourceFormat))
    {
        unsigned long width = (short)ReadU16(header, TGA_WIDTH);
        unsigned long height = (short)ReadU16(header, TGA_HEIGHT);
        levels = 1;
        if (m_GenericSlots[TEXTURE_SLOT_LOD_LOAD] != 0)
        {
            skip = SelectTextureMipLevels(&width, &height);
            levels = count - skip;
            if (levels <= 0)
            {
                levels = 1;
                if ((int)skip >= count)
                    skip = count - 1;
            }
        }
        unsigned long targetFormat = 0;
        PickGPUFormat(&sourceFormat, &targetFormat);
        unsigned long destinationWidth;
        unsigned long destinationHeight;
        SelectTextureDimensions(width, height, &destinationWidth, &destinationHeight);
        unsigned int gpuFormat = targetFormat;
        if (m_Pipeline->CreateTexture(destinationWidth, destinationHeight, &gpuFormat,
                                     levels, 0, &handle) < 0)
            TextureTGAWarning(__LINE__, "load_tga_mips: %s: failed to create texture!", name);
    }
    for (int level = 0; level < levels; ++level, ++skip)
        UploadTGALevel(handle, level, skip, name);
    CloseMappedTGARecords(maps);
    *outHandle = handle;
    return handle != nullptr ? GR_OK : GR_GENERIC;
}

// Retail: 0x06ec0360
Genresult CTextureLibrary::ProbeTextureCubemap(IFileSystem* fileSystem, RpTextureHandle** outHandle)
{
    // Only the unsupported-format result GR_NOT_IMPLEMENTED of LoadCubemap becomes the loaders' GR_NOT_FOUND.
    IRPTexture* texture = nullptr;
    Genresult result = GR_GENERIC;
    if (m_Pipeline->QueryInterface(IID_IRPTexture, (void**)&texture) == GR_OK)
    {
        result = texture->LoadCubemap(fileSystem, "CUBE", outHandle);
        if (result == GR_NOT_IMPLEMENTED)
            result = GR_NOT_FOUND;
    }
    if (texture != nullptr)
        texture->Release();
    return result;
}

// Only GR_NOT_FOUND tries the next format, in DDS, TGA, cube map and legacy animation order.
Genresult CTextureLibrary::LoadTextureRecord(IFileSystem* rootFileSystem, FileSystemDesc* desc,
                                            TextureEntry** out, bool retain)
{
    const char* childName = desc->Path;
    TextureEntry* existing = FindEntryByCRC(DACOM_CRC::GetCRC32(childName));
    if (existing != nullptr)
    {
        *out = existing;
        if (retain)
            AddRefEntryRecursive(existing);
        return GR_OK;
    }
    IFileSystem* textureFileSystem = nullptr;
    const Genresult createResult = rootFileSystem->CreateInstance(desc,
                                             (void**)&textureFileSystem);
    if (createResult < 0)
    {
        if (textureFileSystem != nullptr)
            textureFileSystem->Release();
        return GR_GENERIC;
    }
    RpTextureHandle* handle = nullptr;
    Genresult result = LoadDDSTexture(textureFileSystem, childName, &handle);
    if (result == GR_NOT_FOUND)
        result = LoadTGATexture(textureFileSystem, childName, &handle);
    if (result == GR_NOT_FOUND)
        result = ProbeTextureCubemap(textureFileSystem, &handle);
    if (result == GR_NOT_FOUND)
        result = LoadLegacyTextureRecord(rootFileSystem, textureFileSystem, childName, out, retain);
    if (result == GR_NOT_FOUND)
    {
        char message[8192];
        std::sprintf(message, "load texture: file contains an old or unknown format, ignoring\n%s", childName);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__, message);
    }
    if (handle != nullptr && result >= 0)
    {
        if (!CreateTextureRecord(handle, childName, out, retain))
        {
            m_Pipeline->DestroyTexture(handle);
            result = GR_GENERIC;
        }
    }
    if (textureFileSystem != nullptr)
        textureFileSystem->Release();
    return result;
}

// Retail: 0x06ec18b0
Genresult DACOM_API CTextureLibrary::LoadTextureLibrary(IFileSystem* fileSystem, const char* name)
{
    RefreshDeviceAbilities();
    IFileSystem* source = fileSystem;
    const int opened = source->OpenNode("Texture library");
    FileSystemDesc desc = MakeTextureDescriptor(name);
    TextureEntry* entry;
    const Genresult result = LoadTextureRecord(source, &desc, &entry, false);
    if (opened != 0)
        source->OpenNode("..");
    return result;
}

// Create playback IDs for every successful load, even if the caller omits the group ID output.
// Retail: 0x06ec1c40
Genresult DACOM_API CTextureLibrary::LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID)
{
    IFileSystem* source = fileSystem;
    if (source == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__, "IFileSystem argument is NULL in load_library");
        return GR_GENERIC; // Output is unchanged on this early return.
    }
    RefreshDeviceAbilities();
    std::vector<int> members;
    const bool opened = source->OpenNode("Texture library") != 0;
    if (opened)
    {
        WIN32_FIND_DATAA findData;
        const int findHandle = source->FindFirst("*.*", &findData);
        if (findHandle != NO_FILE_HANDLE)
        {
            do
            {
                if (findData.cFileName[0] == '.')
                    continue;

                FileSystemDesc desc = MakeTextureDescriptor(findData.cFileName);
                desc.FindHandle = (unsigned long)findHandle;
                TextureEntry* entry;
                const Genresult result = LoadTextureRecord(source, &desc, &entry, false);
                if (result >= 0)
                {
                    int playbackID;
                    if (CreatePlaybackGroup(entry, &playbackID) >= 0)
                        members.push_back(playbackID);
                }
                else if (result != GR_NOT_IMPLEMENTED)
                {
                    char message[0x2000];
                    _snprintf(message, sizeof(message), "failed to load '%s'", findData.cFileName);
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                          __FILE__, __LINE__, message);
                }
            } while (source->FindNext((unsigned long)findHandle, &findData) != 0);
            source->FindClose((unsigned long)findHandle);
        }
        source->OpenNode("..");
    }
    if (outGroupID != nullptr)
    {
        if (opened)
        {
            TextureGroup& group = m_GroupRecords.try_emplace(m_NextGroupID).first->second;
            group.SetName(nullptr);
            group.Members = members;
            *outGroupID = m_NextGroupID;
            m_NextGroupID = (int)((unsigned int)m_NextGroupID + 1);
        }
        else
            *outGroupID = NO_TEXTURE_GROUP;
    }
    return opened ? GR_OK : GR_GENERIC;
}

TexturePlayback* CTextureLibrary::FindPlayback(int id)
{
    if (id == NO_TEXTURE_PLAYBACK)
        return nullptr;
    const std::map<int, TexturePlayback>::iterator found = m_PlaybackRecords.find(id);
    return found == m_PlaybackRecords.end() ? nullptr : &found->second;
}

TextureGroup* CTextureLibrary::FindGroup(int id)
{
    const std::map<int, TextureGroup>::iterator found = m_GroupRecords.find(id);
    return found == m_GroupRecords.end() ? nullptr : &found->second;
}

TextureEntry* CTextureLibrary::FindEntryByCRC(unsigned long crc)
{
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(crc);
    return found == m_CanonicalRecords.end() ? nullptr : found->second;
}

// Retains the record first, then all children of a multi-frame record.
// Retail: 0x06ebe560
void CTextureLibrary::AddRefEntryRecursive(TextureEntry* entry)
{
    entry->RefCount = (int)((unsigned int)entry->RefCount + 1);
    if (entry->Frames.data() == nullptr || entry->Frames.size() <= 1)
        return;
    for (size_t index = 0; index < entry->Children.size(); ++index)
        AddRefEntryRecursive(entry->Children[index]);
}

// Helpers local to this file.
namespace
{
    void WriteEmptyFrame(TextureFrame* out)
    {
        out->Handle = nullptr;
        out->U0 = 0.0f;
        out->V0 = 0.0f;
        out->U1 = 1.0f;
        out->V1 = 1.0f;
    }

    // The frame's texture is the GPU handle of the child its first word selects. The UVs are
    // copied bit for bit.
    void WriteStoredFrame(TextureFrame* out, const TextureEntry* source,
                          const StoredTextureFrame& value)
    {
        out->Handle = source->Children[value.ChildIndex]->GPUHandle;
        BitCopy(out->U0, value.UV[0]);
        BitCopy(out->V0, value.UV[1]);
        BitCopy(out->U1, value.UV[2]);
        BitCopy(out->V1, value.UV[3]);
    }
} // namespace

// Retail: 0x06ebe7f0
Genresult TexturePlayback::ReadFrame(unsigned int frame, TextureFrame* out)
{
    // Caches the count lazily, then selects the child through the frame's first word.
    if (FrameCount == 0)
        FrameCount = (unsigned int)Source->Frames.size();
    const unsigned int count = FrameCount;
    if (count == 0)
    {
        WriteEmptyFrame(out);
        return GR_GENERIC;
    }
    unsigned int selected = frame;
    if (selected == (unsigned int)TEXTURE_FRAME_CURRENT)
        selected = count <= 1 ? 0 : CurrentFrame;
    else if (selected >= count)
        selected = count - 1;
    WriteStoredFrame(out, Source, Source->Frames[selected]);
    return GR_OK;
}

// A valid playback ID returns success even if ReadFrame writes an empty frame.
// Retail: 0x06ec3310
Genresult DACOM_API CTextureLibrary::GetFrame(int id, int frame, TextureFrame* out)
{
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    playback->ReadFrame((unsigned int)frame, out);
    return GR_OK;
}

// Read a canonical frame. TEXTURE_FRAME_LAST selects the last entry and invalid indices fail.
// Retail: 0x06ec2ee0
Genresult DACOM_API CTextureLibrary::GetTextureFrame(void* tex, int frame, TextureFrame* out)
{
    TextureEntry* source = static_cast<TextureEntry*>(tex);
    if (source != nullptr)
    {
        const unsigned int count = (unsigned int)source->Frames.size();
        unsigned int selected = (unsigned int)frame;
        if (selected == (unsigned int)TEXTURE_FRAME_LAST)
            selected = count - 1;
        if (selected < count)
        {
            WriteStoredFrame(out, source, source->Frames[selected]);
            return GR_OK;
        }
    }
    WriteEmptyFrame(out);
    return GR_GENERIC;
}

// A null output tests existence without retaining the entry.
// Retail: 0x06ec2810
Genresult DACOM_API CTextureLibrary::FindTextureByCRC(const NameKey* query, void** outTex)
{
    const unsigned long crc = query->CRC;
    TextureEntry* entry = FindEntryByCRC(crc);
    if (entry == nullptr)
        return GR_GENERIC;
    // A returned record owns a reference only when the caller requests it.
    if (outTex != nullptr)
    {
        AddRefEntryRecursive(entry);
        *outTex = entry;
    }
    return GR_OK;
}

// Keep compressed DXT formats and use the first matching map row for other sources.
// Retail: 0x06ec37f0
Genresult DACOM_API CTextureLibrary::PickGPUFormat(const unsigned long* src, unsigned long* outID)
{
    const int srcID = (int)*src;
    if (srcID >= TEXTURE_FORMAT_DXT1 && srcID <= TEXTURE_FORMAT_DXT5)
    {
        *outID = (unsigned long)srcID;
        return GR_OK;
    }
    for (size_t index = 0; index < s_FormatMaps.size(); ++index)
    {
        if (FormatMapRowMatches(s_FormatMaps[index], srcID))
        {
            *outID = (unsigned long)FourCcToFormatID(s_FormatMaps[index].FourCc);
            return GR_OK;
        }
    }
    return GR_GENERIC; // Empty/miss leaves mandatory output unchanged.
}

// Retail: 0x06ec0d10
Genresult DACOM_API CTextureLibrary::SetGenericSlot(int index, unsigned long value)
{
    // index is not bounds-checked.
    m_GenericSlots[index] = value;
    return GR_OK;
}

// Retail: 0x06ec0d30
Genresult DACOM_API CTextureLibrary::GetGenericSlot(int index, unsigned long* out)
{
    // index is not bounds-checked and out is not null-checked.
    *out = m_GenericSlots[index];
    return GR_OK;
}

// Release the requested group's playback IDs, then sweep all unreferenced canonical entries.
// Retail: 0x06ec1f30
Genresult DACOM_API CTextureLibrary::GarbageCollect(int groupID)
{
    if (groupID != 0)
    {
        const std::map<int, TextureGroup>::iterator group = m_GroupRecords.find(groupID);
        if (group != m_GroupRecords.end())
        {
            for (size_t index = 0; index < group->second.Members.size(); ++index)
                ReleasePlaybackReference(group->second.Members[index]);
            m_GroupRecords.erase(group);
        }
    }
    for (std::map<unsigned long, TextureEntry*>::iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end();)
    {
        TextureEntry* entry = it->second;
        if (entry->RefCount <= 0)
        {
            DestroyEntry(entry);
            it = m_CanonicalRecords.erase(it);
        }
        else
            ++it;
    }
    return GR_OK;
}

// Only filter zero advances playback. All active IDs share the same rounded millisecond step.
// Retail: 0x06ec2060
Genresult DACOM_API CTextureLibrary::TickAllPlayback(int filter, float deltaSeconds)
{
    if (filter != 0)
        return GR_OK;
    if (m_ActivePlayback.empty())
        return GR_OK;

    const float milliseconds = (float)((double)deltaSeconds * MILLISECONDS_PER_SECOND);
    for (std::map<int, TexturePlayback*>::iterator it = m_ActivePlayback.begin();
         it != m_ActivePlayback.end(); ++it)
    {
        it->second->Advance(milliseconds);
    }
    return GR_OK;
}

// Query the first child's texture even if the current frame selects a different child.
// Retail: 0x06ec3780
Genresult DACOM_API CTextureLibrary::GetGroupPixelFormat(void* record, void* param2, int* outFormat)
{
    (void)param2;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry != nullptr && !entry->Frames.empty())
    {
        RpTextureHandle* const handle = entry->Children[0]->GPUHandle;
        if (handle != nullptr)
            return PipeGetTextureFormat(m_Pipeline, handle, outFormat);
    }
    *outFormat = 0;
    return GR_GENERIC;
}

// Retail: 0x06ec20f0
Genresult DACOM_API CTextureLibrary::SetGroupName(int id, const char* name)
{
    if (id == NO_TEXTURE_GROUP || id == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    group->SetName(name);
    return GR_OK;
}

// Retail: 0x06ec21a0
Genresult DACOM_API CTextureLibrary::GetGroupName(int id, char* buf, unsigned long size)
{
    if (id == NO_TEXTURE_GROUP || id == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    if (group->Name != nullptr)
    {
        std::strncpy(buf, group->Name.get(), size);
        buf[size - 1] = '\0';
    }
    else
        *buf = '\0';
    return GR_OK;
}

// Returns -1 for an existing CRC; only a miss creates the record and then queries it.
// Retail: 0x06ec2760
Genresult DACOM_API CTextureLibrary::FindOrCreateByName(const char* name, void** outTex)
{
    const unsigned long nameCRC = DACOM_CRC::GetCRC32(name);
    if (FindEntryByCRC(nameCRC) != nullptr)
        return GR_GENERIC;
    TextureEntry* entry;
    CreateTextureRecord(nullptr, name, &entry, false);
    const NameKey query = { nullptr, DACOM_CRC::GetCRC32(name) };
    return FindTextureByCRC(&query, outTex);
}

// Retain the source even without an output ID. Only multi-frame groups enter the tick list.
// Retail: 0x06ec3050
Genresult DACOM_API CTextureLibrary::CreatePlaybackGroup(void* sourceRecord, int* outID)
{
    if (outID != nullptr)
        *outID = NO_TEXTURE_PLAYBACK;
    TextureEntry* source = static_cast<TextureEntry*>(sourceRecord);
    if (source == nullptr)
        return GR_GENERIC;
    AddRefEntryRecursive(source);
    if (outID == nullptr)
        return GR_OK;

    const int id = m_NextPlaybackID;
    m_NextPlaybackID = (int)((unsigned int)m_NextPlaybackID + 1);
    TexturePlayback& playback = m_PlaybackRecords.try_emplace(id).first->second;
    playback.Initialize(source);
    ++playback.RefCount;
    if (playback.FrameCount > 1)
        m_ActivePlayback[id] = &playback;
    *outID = id;
    return GR_OK;
}

// Retail: 0x06ec2870
Genresult DACOM_API CTextureLibrary::ReleaseTextureRecord(void* record)
{
    // record is a pointer from FindTextureByCRC, not an id.
    if (record == nullptr)
        return GR_GENERIC;
    ReleaseEntryReference(static_cast<TextureEntry*>(record));
    return GR_OK;
}

// Retail: 0x06ec3140
Genresult DACOM_API CTextureLibrary::AddRefByID(int id)
{
    // The playback record has its own count; the source count is unchanged.
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    ++playback->RefCount;
    return GR_OK;
}

// The unsigned decrement is unconditional, also at zero.
// Retail: 0x06ec31a0
int CTextureLibrary::ReleasePlaybackReference(int id)
{
    const std::map<int, TexturePlayback>::iterator found = m_PlaybackRecords.find(id);
    if (id == NO_TEXTURE_PLAYBACK || found == m_PlaybackRecords.end())
        return UNKNOWN_PLAYBACK;
    const unsigned int remaining = --found->second.RefCount;
    if (remaining == 0)
    {
        ReleaseEntryReference(found->second.Source);
        m_PlaybackRecords.erase(found);
        m_ActivePlayback.erase(id);
    }
    return (int)remaining;
}

// Retail: 0x06ec3260
Genresult DACOM_API CTextureLibrary::DecRefByID(int id)
{
    // Only UNKNOWN_PLAYBACK maps to failure; every other count returns 0.
    return ReleasePlaybackReference(id) == UNKNOWN_PLAYBACK ? GR_GENERIC : GR_OK;
}

// Retail: 0x06ec2890
Genresult DACOM_API CTextureLibrary::CopyName(void* node, char* buf, unsigned long size)
{
    // Clears first, then copies min(strlen, size - 1) characters, compared unsigned.
    *buf = '\0';
    TextureEntry* entry = static_cast<TextureEntry*>(node);
    if (entry == nullptr)
        return GR_GENERIC;
    const char* source = entry->GetName();
    const unsigned long length = (unsigned long)std::strlen(source);
    const unsigned long capacity = size - 1;
    const unsigned long count = length < capacity ? length : capacity;
    std::memcpy(buf, source, count);
    buf[count] = '\0';
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    StoredTextureFrame* FindMutableFrame(TextureEntry* entry, int index)
    {
        if (entry == nullptr)
            return nullptr;
        const unsigned int count = (unsigned int)entry->Frames.size();
        unsigned int selected = (unsigned int)index;
        if (selected == (unsigned int)TEXTURE_FRAME_LAST)
            selected = count - 1;
        if (selected >= count)
            return nullptr;
        return &entry->Frames[selected];
    }
} // namespace

// Store an index into the child list. Frame reads resolve it to a GPU handle.
// Retail: 0x06ec2bf0
Genresult DACOM_API CTextureLibrary::SetFrameHandle(void* record, int index, unsigned long childIndex)
{
    StoredTextureFrame* frame = FindMutableFrame(static_cast<TextureEntry*>(record), index);
    if (frame == nullptr)
        return GR_GENERIC;
    frame->ChildIndex = childIndex;
    return GR_OK;
}

// Retail: 0x06ec2d60
Genresult DACOM_API CTextureLibrary::SetFrameRect(void* record, int index, float u0, float v0,
                                                  float u1, float v1)
{
    StoredTextureFrame* frame = FindMutableFrame(static_cast<TextureEntry*>(record), index);
    if (frame == nullptr)
        return GR_GENERIC;
    frame->UV[0] = u0;
    frame->UV[1] = v0;
    frame->UV[2] = u1;
    frame->UV[3] = v1;
    return GR_OK;
}

// Retail: 0x06ec2fc0
Genresult DACOM_API CTextureLibrary::SetTileRate(void* record, float value)
{
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->TileRate = value;
    return GR_OK;
}

// Retail: 0x06ec2fe0
Genresult DACOM_API CTextureLibrary::GetTileRate(void* record, float* out)
{
    *out = 0.0f;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->TileRate;
    return GR_OK;
}

// Retail: 0x06ec3000
Genresult DACOM_API CTextureLibrary::GetFrameCount(void* record, int* out)
{
    *out = 0;
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    // A null frame buffer returns -1; an allocated empty one succeeds.
    if (entry->Frames.data() == nullptr)
        return GR_GENERIC;
    *out = (int)entry->Frames.size();
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetElapsedTime(int id, float seconds)
{
    // Sets the absolute time, then recomputes the current frame.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->SetElapsed(seconds);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetElapsedTime(int id, float* out)
{
    // A miss leaves *out untouched, also for id NO_TEXTURE_PLAYBACK.
    if (id == NO_TEXTURE_PLAYBACK)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = (float)entry->ElapsedTime;
    return GR_OK;
}

// A valid playback ID returns success even when SetFrame rejects the index.
Genresult DACOM_API CTextureLibrary::SetFrameIndex(int id, unsigned int index)
{
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->SetFrame(index);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetFrameIndex(int id, unsigned int* out)
{
    // A miss leaves *out untouched, also for id NO_TEXTURE_PLAYBACK.
    if (id == NO_TEXTURE_PLAYBACK)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->CurrentFrame;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetLocalRate(int id, float value)
{
    // Stores a local rate and makes it the active rate. Only the duration is recomputed; the
    // elapsed time and the current frame stay.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->LocalRate = value;
    entry->UseLocalRate = true;
    RecomputePlaybackDuration(entry);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetEffectiveRate(int id, float* out)
{
    // A miss leaves *out untouched, also for id NO_TEXTURE_PLAYBACK.
    if (id == NO_TEXTURE_PLAYBACK)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = EffectivePlaybackRate(entry);
    return GR_OK;
}

// Retail: 0x06ec3620
Genresult DACOM_API CTextureLibrary::SetWrapMode(int id, int mode)
{
    // mode is a TexturePlaybackWrap. The setter does not recompute the elapsed time or the
    // current frame.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->WrapMode = mode;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetWrapMode(int id, int* out)
{
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->WrapMode;
    return GR_OK;
}

// Retail: 0x06ec3700
Genresult DACOM_API CTextureLibrary::AdvanceTime(int id, float deltaSeconds)
{
    // deltaSeconds in milliseconds is rounded to float before TexturePlayback::Advance.
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    const float milliseconds = (float)((double)deltaSeconds * MILLISECONDS_PER_SECOND);
    entry->Advance(milliseconds);
    return GR_OK;
}

// Reads the group count, not the id counter m_NextGroupID.
// Retail: 0x06ec2240
Genresult DACOM_API CTextureLibrary::PeekNextGroupID(unsigned long* out)
{
    *out = (unsigned long)m_GroupRecords.size() + 1;
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetSubCount(int id, int* out)
{
    if (id == 0)
    {
        *out = (int)m_CanonicalRecords.size();
        return GR_OK;
    }
    TextureGroup* group = FindGroup(id);
    if (group == nullptr)
        return GR_GENERIC;
    *out = (int)group->Members.size();
    return GR_OK;
}

// Group zero enumerates canonical entries by CRC. Other groups resolve their playback IDs.
Genresult DACOM_API CTextureLibrary::EnumTexture(int id, int index, void** outRecord)
{
    if (id == 0)
    {
        std::map<unsigned long, TextureEntry*>::iterator it = m_CanonicalRecords.begin();
        unsigned int ordinal = 0;
        while (it != m_CanonicalRecords.end() && ordinal < (unsigned int)index)
        {
            ++it;
            ++ordinal;
        }
        if (it == m_CanonicalRecords.end())
            return GR_GENERIC;
        if (outRecord != nullptr)
        {
            AddRefEntryRecursive(it->second);
            *outRecord = it->second;
        }
        return GR_OK;
    }
    TextureGroup* group = FindGroup(id);
    if (group == nullptr || (unsigned int)index >= group->Members.size())
        return GR_GENERIC;
    ResolveTextureRecord(group->Members[(unsigned int)index], outRecord);
    return GR_OK; // The resolver HRESULT is discarded.
}

Genresult DACOM_API CTextureLibrary::AddSubTexture(int groupID, void* record)
{
    if (groupID == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    int playbackID;
    if (CreatePlaybackGroup(record, &playbackID) < 0)
        return GR_GENERIC;
    group->Members.push_back(playbackID);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::RemoveSubTexture(int groupID, void* record)
{
    if (groupID == 0)
        return GR_GENERIC;
    TextureGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    size_t index = 0;
    while (index != group->Members.size())
    {
        void* resolved;
        if (ResolveTextureRecord(group->Members[index], &resolved) < 0)
        {
            // The loop moves on to the next member; the original retries the same one forever.
            ++index;
            continue;
        }

        ReleaseTextureRecord(resolved);
        if (resolved == record)
        {
            DecRefByID(group->Members[index]);
            group->Members.erase(group->Members.begin() + index);
            return GR_OK;
        }
        ++index;
    }
    return GR_GENERIC;
}

// Creates an empty group, no canonical texture.
// Retail: 0x06ec1950
Genresult DACOM_API CTextureLibrary::AllocateNewTextureID(int* outID)
{
    TextureGroup& group = m_GroupRecords.try_emplace(m_NextGroupID).first->second;
    group.SetName(nullptr);
    group.Members.clear();
    *outID = m_NextGroupID;
    m_NextGroupID = (int)((unsigned int)m_NextGroupID + 1);
    return GR_OK;
}

// The node of the incoming name is erased, not the record's old key, before the record is
// renamed.
// Retail: 0x06ec28e0
Genresult DACOM_API CTextureLibrary::SetRecordName(void* record, const char* name)
{
    const unsigned long key = DACOM_CRC::GetCRC32(name);
    const std::map<unsigned long, TextureEntry*>::iterator found = m_CanonicalRecords.find(key);
    TextureEntry* entry = static_cast<TextureEntry*>(record);
    if (found == m_CanonicalRecords.end() || entry == nullptr)
        return GR_GENERIC;
    m_CanonicalRecords.erase(found);
    entry->SetName(name);
    StoreByNameCRC(entry);
    return GR_OK;
}

// An unknown pipeline handle creates a self-referencing entry.
// Retail: 0x06ec29d0
Genresult DACOM_API CTextureLibrary::SetSubTexture(void* record, int index, RpTextureHandle* handle)
{
    TextureEntry* parent = static_cast<TextureEntry*>(record);
    if (parent == nullptr)
        return GR_GENERIC;
    TextureEntry* child = nullptr;
    for (std::map<unsigned long, TextureEntry*>::const_iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end(); ++it)
    {
        if (it->second->GPUHandle == handle)
        {
            child = it->second;
            break;
        }
    }
    const unsigned int childIndex = (unsigned int)index;
    const unsigned int requiredCount = childIndex + 1;
    if (child != nullptr)
    {
        if (childIndex < parent->Children.size())
            ReleaseEntryReference(parent->Children[childIndex], true);
        // The parent is retained, not the replacement child.
        if (parent != child)
            AddRefEntryRecursive(parent);
        if (parent->Children.size() < requiredCount)
            parent->Children.resize(requiredCount, nullptr);
        parent->Children[childIndex] = child;
    }
    else
    {
        char anonymousName[64];
        // Anonymous names use the signed decimal value of the handle.
        std::sprintf(anonymousName, "anon%i", (int)reinterpret_cast<intptr_t>(handle));
        if (!CreateTextureRecord(handle, anonymousName, &child, false))
            return GR_GENERIC;
        // The new record is stored in its own child list; record is left alone.
        if (child->Children.size() < requiredCount)
            child->Children.resize(requiredCount, nullptr);
        child->Children[childIndex] = child;
    }
    return GR_OK;
}

// The source is retained before the check that it is indexed by name and stays retained
// when it is not.
// Retail: 0x06ec3290
Genresult DACOM_API CTextureLibrary::ResolveTextureRecord(int id, void** out)
{
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    TextureEntry* source = playback->Source;
    AddRefEntryRecursive(source);
    for (std::map<unsigned long, TextureEntry*>::const_iterator it = m_CanonicalRecords.begin();
         it != m_CanonicalRecords.end(); ++it)
    {
        if (it->second == source)
        {
            *out = source;
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

// Retail: 0x06ec2260
Genresult DACOM_API CTextureLibrary::EnumGroup(int index, int* outID)
{
    if ((unsigned int)index >= (unsigned int)m_GroupRecords.size() + 1)
        return GR_GENERIC;
    if (index == 0)
    {
        *outID = 0;
        return GR_OK;
    }
    std::map<int, TextureGroup>::iterator it = m_GroupRecords.begin();
    for (int ordinal = 1; ordinal < index; ++ordinal)
        ++it;
    *outID = it->first;
    return GR_OK;
}
