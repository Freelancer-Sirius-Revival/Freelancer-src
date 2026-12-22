// The texture library. It reads DDS and TGA files with their mip levels, cube maps and animated
// textures.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp and DX8TexLoader_inl.h.

#include "TextureLibrary.h"
#include "DACOM/ProfileValue.h"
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
    // The group of a file without textures.
    constexpr int NO_TEXTURE_GROUP = -1;
    constexpr int UNKNOWN_PLAYBACK = -1;

    // Places in the header of a TGA file. The image id, the palette and the pixels follow the
    // header.
    constexpr unsigned long TGA_HEADER_SIZE = 18;
    constexpr unsigned long TGA_ID_LENGTH = 0;
    constexpr unsigned long TGA_COLOR_MAP_TYPE = 1;   // 1 with a palette
    constexpr unsigned long TGA_IMAGE_TYPE = 2;       // TGAImageType and the run-length bit
    constexpr unsigned long TGA_COLOR_MAP_FIRST = 3;  // 16 bits
    constexpr unsigned long TGA_COLOR_MAP_LENGTH = 5; // 16 bits
    constexpr unsigned long TGA_COLOR_MAP_BITS = 7;   // bits of a palette entry
    constexpr unsigned long TGA_WIDTH = 12;           // 16 bits
    constexpr unsigned long TGA_HEIGHT = 14;          // 16 bits
    constexpr unsigned long TGA_PIXEL_BITS = 16;      // bits of a pixel
    constexpr unsigned long TGA_DESCRIPTOR = 17;
    constexpr unsigned char TGA_IMAGE_TYPE_MASK = 0x7;
    constexpr unsigned char TGA_IMAGE_TYPE_RLE = 0x8;
    constexpr unsigned int TGA_PALETTE_ENTRIES = 256;

    // Bits of a pixel, and of its red, green, blue and alpha part. The sixth number is also
    // compared with the alpha bits.
    constexpr int FORMAT_MAP_FIELDS = 6;
    constexpr unsigned long P8_FORMAT_MAP_BITS = 8;

    // For an animated texture without the file "FPS".
    constexpr float DEFAULT_FRAMES_PER_SECOND = 24.0f;
    constexpr float MIN_PLAYBACK_RATE = 1e-5f;
    // Keeps the end of an animation inside the last frame.
    constexpr double PLAYBACK_DURATION_EPSILON = 1e-6;
    constexpr double MILLISECONDS_PER_SECOND = 1000.0;
    constexpr float SECONDS_PER_MILLISECOND = 0.001f;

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
    static const unsigned long SHADING_DDSD_PITCH = 0x8;

    // The start of a DDS file. The mip levels follow it.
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

    static const unsigned long DXT_BLOCK_WIDTH = 4;

    // A row of [TextureFormatMaps].
    struct TextureFormatMap
    {
        unsigned long Value[FORMAT_MAP_FIELDS];
        unsigned long Mask[FORMAT_MAP_FIELDS];
        unsigned long FourCc;
    };

    std::vector<TextureFormatMap> s_FormatMaps;

    void FormatMapClear()
    {
        s_FormatMaps.clear();
    }

    // A negative number matches each value.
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
        char* start = cursor;
        SkipFormatMapCharacters(cursor, whitespace);
        SkipFormatMapCharacters(cursor, "1234567890*");
        *cursor = '\0';
        if (advance)
            ++cursor;
        return std::strchr(start, '*') == nullptr ? MsvcrtAtoi(start) : -1;
    }

    // A line has six numbers and four letters. "clear" at the start deletes the earlier rows.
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
        char line[1024];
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
        // Without 32-bit RGB, for which the result is also 0.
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

    enum TGAImageType
    {
        TGA_COLOR_MAPPED = 1,
        TGA_GRAYSCALE = 3,
    };
    static const unsigned char TGA_ORIGIN_TOP = 0x20;       // the first row is the top one
    static const unsigned char TGA_ORIGIN_RIGHT = 0x10;     // a row starts at the right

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
        // Files with run-length coding are not refused, but their pixels are not unpacked and look
        // wrong.
        const unsigned char bits = blob[TGA_PIXEL_BITS];
        return blob[TGA_COLOR_MAP_TYPE] <= 1 && (blob[TGA_IMAGE_TYPE] & (unsigned char)~TGA_IMAGE_TYPE_RLE) <= TGA_GRAYSCALE &&
            (bits == 8 || bits == 15 || bits == 16 || bits == 24 || bits == 32);
    }

    // Retail: 0x06ebf2b0
    bool DecodeTGATexture(const unsigned char* blob, unsigned long* outFormat,
                          unsigned char* palette, unsigned char** outPixels)
    {
        // The caller owns *outPixels.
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
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = originTop ? row : height - row - 1;
                for (int column = 0; column < width; ++column)
                    pixels[destinationRow * pitch + width - column - 1] = source[row * pitch + column];
            }
        }
        else
        {
            // The bytes are turned round, not the pixels.
            for (int row = 0; row < height; ++row)
            {
                const int destinationRow = originTop ? row : height - row - 1;
                for (unsigned long byte = 0; byte < pitch; ++byte)
                    pixels[destinationRow * pitch + pitch - byte - 1] = source[row * pitch + byte];
            }
        }
        return true;
    }

    // Whether the file has all data that DecodeTGATexture reads. A file with run-length coding is
    // usually too short.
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
        return (unsigned int)(long long)value;
    }
} // namespace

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

// Retail: 0x06ebe940
Genresult TexturePlayback::SetFrame(unsigned int index)
{
    if (Source->Frames.data() == nullptr || index >= Source->Frames.size())
        return GR_GENERIC;
    CurrentFrame = index;
    return GR_OK;
}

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

// Retail: 0x06ebe660
void TexturePlayback::Advance(float milliseconds)
{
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
            seconds = (float)(-remainder);
        else
            seconds = (float)(*duration - remainder);
        *direction = -*direction;
        break;
    }
    default:
        break;
    }
    SetElapsed(seconds);
}

// Retail: 0x06ec6880
IDAComponent* CTextureLibrary::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_ITextureLibraryA) == 0 || std::strcmp(iid, IID_ITextureLibrary2) == 0)
        return static_cast<ITextureLibrary2*>(this);
    if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        return static_cast<IAggregateComponent*>(this);
    return nullptr;
}

// Retail: 0x06ec06f0
Genresult DACOM_API CTextureLibrary::Initialize()
{
    m_SquareTexturesOnly = 0;
    m_MaxTextureWidth = 0;
    m_MaxTextureHeight = 0;
    const Genresult pipelineResult = m_AggregateOwner->QueryInterface(
        IID_IRenderPipeline8B, (void**)&m_Pipeline);
    if (pipelineResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__, __LINE__,
              "TextureLibrary: init: unable to acquire IID_IRenderPipeline");
        return GR_GENERIC;
    }
    m_Pipeline->Release(); // borrowed for the aggregate lifetime.

    InitializeFormatMaps();

    SetGenericSlot(TEXTURE_SLOT_LOD_LOAD, ReadProfileUnsigned("TextureLibrary", "TEXTURE_LOD_LOAD", 1));
    SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT,
                   ReadProfileUnsigned("TextureLibrary", "TEXTURE_LOD_LOAD_MIN", 0));
    return GR_OK;
}

CTextureLibrary::CTextureLibrary()
    : m_AggregateOwner(nullptr), m_Pipeline(nullptr), m_CapabilitiesCached(false), m_SquareTexturesOnly(1), m_MaxTextureWidth(256), m_MaxTextureHeight(256), m_NextPlaybackID(1), m_NextGroupID(1)
{
    std::memset(m_GenericSlots, 0, sizeof(m_GenericSlots));
}

// Retail: 0x06ec0b80
Genresult CTextureLibrary::RefreshDeviceAbilities()
{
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
    // The textures of the frames belong to other entries.
    if (entry->GPUHandle != nullptr)
        PipeDestroyTexture(m_Pipeline, entry->GPUHandle);
    delete entry;
}

// The children of an animated texture lose a reference too.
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
    // An entry with the same CRC stays.
    entry->CRC = DACOM_CRC::GetCRC32(entry->GetName());
    m_CanonicalRecords.insert(std::make_pair(entry->CRC, entry));
}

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
    // The textures are not released here.
    FormatMapClear();
}

// Retail: 0x06ec0bc0
Genresult CTextureLibrary::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    m_AggregateOwner = desc->Outer;
    return GR_OK;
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

// An animated texture: the textures <name>_0, <name>_1, ... and for each frame the number of the
// texture and the part of it to draw.
Genresult CTextureLibrary::LoadLegacyTextureRecord(IFileSystem* rootFileSystem,
                                                  IFileSystem* textureFileSystem,
                                                  const char* name, TextureEntry** out,
                                                  bool retain)
{
    unsigned long textureCount = 0;
    if (!ReadTextureProperty(textureFileSystem, "Texture count", &textureCount, sizeof(textureCount)))
        return GR_NOT_FOUND;
    std::vector<TextureEntry*> children;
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
    // The textures of the frames keep their references after an error.
    if (!ReadTextureProperty(textureFileSystem, "Frame count", &frameCount, sizeof(frameCount)))
        return GR_GENERIC;
    FileSystemDesc rectDesc = MakeTextureDescriptor("Frame rects");
    const int rectHandle = textureFileSystem->OpenByDesc(&rectDesc);
    if (rectHandle == NO_FILE_HANDLE)
        return GR_GENERIC;
    if (frameCount == 0 ||
        textureFileSystem->GetSize((unsigned long)rectHandle, 0) / sizeof(StoredTextureFrame) < frameCount)
    {
        textureFileSystem->CloseFile((unsigned long)rectHandle);
        return GR_GENERIC;
    }
    StoredTextureFrame defaultFrame = {};
    defaultFrame.UV[2] = 1.0f;
    defaultFrame.UV[3] = 1.0f;
    std::vector<StoredTextureFrame> frames(frameCount, defaultFrame);
    const unsigned long frameBytes = frameCount * sizeof(StoredTextureFrame);
    unsigned long bytesRead = 0;
    const int readResult = textureFileSystem->Read((unsigned long)rectHandle,
                                                  frames.data(), frameBytes, &bytesRead, 0);
    textureFileSystem->CloseFile((unsigned long)rectHandle);
    if (readResult == 0 || bytesRead != frameBytes)
        return GR_GENERIC;
    for (const StoredTextureFrame& frame : frames)
    {
        if (frame.ChildIndex >= textureCount)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:texture '%s': a frame uses texture %u of %u\n",
                    __FILE__, __LINE__, name, frame.ChildIndex, textureCount);
            return GR_GENERIC;
        }
    }
    TextureEntry* entry = new TextureEntry();
    entry->SetName(name);
    *out = entry;
    entry->Frames.resize(frameCount, defaultFrame);
    for (unsigned long index = 0; index < frameCount; ++index)
    {
        const StoredTextureFrame* source = &frames[index];
        StoredTextureFrame* destination = &entry->Frames[index];
        destination->ChildIndex = source->ChildIndex;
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

    // The size of the next mip level.
    unsigned long HalfTextureSize(unsigned long size)
    {
        return size > 1 ? size / 2 : 1;
    }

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
            Pixels += Bytes;
            Bytes >>= 2;
            if (Bytes < MinimumBlock)
                Bytes = MinimumBlock;
            Width = HalfTextureSize(Width);
            Height = HalfTextureSize(Height);
        }
    };

    unsigned long DDSBlockCount(unsigned long size)
    {
        return (size + DXT_BLOCK_WIDTH - 1) / DXT_BLOCK_WIDTH;
    }

    // In bytes, for a row of pixels or of 4 x 4 blocks.
    unsigned long DDSLevelPitch(const TextureDDSCursor& cursor, bool pitchFlag, unsigned long bitsPerPixel)
    {
        return pitchFlag ? bitsPerPixel / 8 * cursor.Width : cursor.Bytes / DDSBlockCount(cursor.Width);
    }

    // Returns how many of the levels from cursor on lie completely in the next available bytes.
    unsigned long CountDDSLevelsInFile(TextureDDSCursor cursor, unsigned long available, bool pitchFlag,
                                       unsigned long bitsPerPixel, unsigned long levels)
    {
        unsigned long long offset = 0;
        for (unsigned long level = 0; level < levels; ++level)
        {
            const unsigned long rows = pitchFlag ? cursor.Height : DDSBlockCount(cursor.Height);
            const unsigned long pitch = DDSLevelPitch(cursor, pitchFlag, bitsPerPixel);
            const unsigned long rowBytes =
                pitchFlag ? pitch : DDSBlockCount(cursor.Width) * cursor.MinimumBlock;
            const unsigned long long bytes = (unsigned long long)pitch * (rows - 1) + rowBytes;
            if (rows == 0 || offset + bytes > available)
                return level;
            offset += cursor.Bytes;
            cursor.Advance();
        }
        return levels;
    }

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

// Returns how many mip levels are left out because of the size limit, and the size of the first one
// that is used.
// Retail: 0x06ec1110
unsigned long CTextureLibrary::SelectTextureMipLevels(unsigned long* width, unsigned long* height)
{
    unsigned long count = 0;
    const unsigned long limit = m_GenericSlots[TEXTURE_SLOT_LOD_SIZE_LIMIT];
    if (limit == 0)
        return count;

    while (*width > limit || *height > limit)
    {
        *width = HalfTextureSize(*width);
        *height = HalfTextureSize(*height);
        ++count;
    }
    return count;
}

// Retail: 0x06ec0d50
Genresult CTextureLibrary::SelectTextureDimensions(unsigned long width, unsigned long height,
                                                  unsigned long* outWidth, unsigned long* outHeight)
{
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
    if (info.Width == 0 || info.Height == 0)
    {
        TextureDDSWarning(__LINE__, "load_dds_mips: %s: the texture has no width or no height!", name);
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
    TextureDDSCursor cursor = {map.View + sizeof(DDSFileHeader),
        pitchFlag ? header->PitchOrLinearSize * header->Height : header->PitchOrLinearSize,
        minimumBlock, header->Width, header->Height};
    const unsigned long levelsInFile =
        CountDDSLevelsInFile(cursor, map.Size - sizeof(DDSFileHeader), pitchFlag,
                             header->PixelFormat.RGBBitCount, skip + levels);
    if (levelsInFile < skip + levels)
    {
        TextureDDSWarning(__LINE__, "load_dds_mips: %s: the file ends in mip level %d\n", name,
                          (int)levelsInFile);
        if (levelsInFile <= skip)
            return GR_GENERIC;
        levels = levelsInFile - skip;
    }
    for (unsigned long index = 0; index < skip; ++index)
        cursor.Advance();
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
    unsigned int uploadFormat = sourceFormat;
    for (unsigned long level = 0; level < levels; ++level)
    {
        const unsigned long pitch = DDSLevelPitch(cursor, pitchFlag, header->PixelFormat.RGBBitCount);
        if (m_Pipeline->SetTextureLevelData(handle, level, cursor.Width, cursor.Height, pitch,
                                          &uploadFormat, cursor.Pixels, nullptr, nullptr) < 0)
        {
            TextureDDSWarning(__LINE__, "load_dds_mips: %s: dx couldnt load mip %d !", name,
                              (int)(skip + level));
            return GR_GENERIC;
        }
        cursor.Advance();
    }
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

    // The files MIP0 to MIP9.
    const int TGA_MIP_RECORD_COUNT = 10;

    TextureTGAMap* TGAMappedResources()
    {
        static TextureTGAMap records[TGA_MIP_RECORD_COUNT];
        return records;
    }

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

    // outCount is the number of files that can be used. False without files or with too many.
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
                fileSystem->FindClose(findHandle);
                CloseMappedTGARecords(maps);
                return false;
            }
            const int index = (signed char)findData.cFileName[3] - '0';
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

// A missing or unsupported file leaves the level unchanged.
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
    unsigned char palette[TGA_PALETTE_ENTRIES * (0xff >> 3)];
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
    // MIP0 gives the format and the size of the texture.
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

// Tries DDS, TGA, cube map and animated texture until one does not return GR_NOT_FOUND.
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

// The textures get playback ids also without outGroupID.
// Retail: 0x06ec1c40
Genresult DACOM_API CTextureLibrary::LoadTextureGroup(IFileSystem* fileSystem, int* outGroupID)
{
    IFileSystem* source = fileSystem;
    if (source == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__, "IFileSystem argument is NULL in load_library");
        return GR_GENERIC;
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

// The children of an animated texture get a reference too.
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

// Retail: 0x06ec3310
Genresult DACOM_API CTextureLibrary::GetFrame(int id, int frame, TextureFrame* out)
{
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    playback->ReadFrame((unsigned int)frame, out);
    return GR_OK;
}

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

// Retail: 0x06ec2810
Genresult DACOM_API CTextureLibrary::FindTextureByCRC(const NameKey* query, void** outTex)
{
    const unsigned long crc = query->CRC;
    TextureEntry* entry = FindEntryByCRC(crc);
    if (entry == nullptr)
        return GR_GENERIC;
    if (outTex != nullptr)
    {
        AddRefEntryRecursive(entry);
        *outTex = entry;
    }
    return GR_OK;
}

// DXT formats stay. For other formats the first matching row of [TextureFormatMaps] decides.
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
    return GR_GENERIC;
}

// Retail: 0x06ec0d10
Genresult DACOM_API CTextureLibrary::SetGenericSlot(int index, unsigned long value)
{
    m_GenericSlots[index] = value;
    return GR_OK;
}

// Retail: 0x06ec0d30
Genresult DACOM_API CTextureLibrary::GetGenericSlot(int index, unsigned long* out)
{
    *out = m_GenericSlots[index];
    return GR_OK;
}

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

// A texture with several frames is advanced by TickAllPlayback.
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
    if (record == nullptr)
        return GR_GENERIC;
    ReleaseEntryReference(static_cast<TextureEntry*>(record));
    return GR_OK;
}

// Retail: 0x06ec3140
Genresult DACOM_API CTextureLibrary::AddRefByID(int id)
{
    TexturePlayback* playback = FindPlayback(id);
    if (playback == nullptr)
        return GR_GENERIC;
    ++playback->RefCount;
    return GR_OK;
}

// Returns UNKNOWN_PLAYBACK for an unknown id, otherwise the number of references left.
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
    return ReleasePlaybackReference(id) == UNKNOWN_PLAYBACK ? GR_GENERIC : GR_OK;
}

// Retail: 0x06ec2890
Genresult DACOM_API CTextureLibrary::CopyName(void* node, char* buf, unsigned long size)
{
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
    if (entry->Frames.data() == nullptr)
        return GR_GENERIC;
    *out = (int)entry->Frames.size();
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::SetElapsedTime(int id, float seconds)
{
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    entry->SetElapsed(seconds);
    return GR_OK;
}

Genresult DACOM_API CTextureLibrary::GetElapsedTime(int id, float* out)
{
    if (id == NO_TEXTURE_PLAYBACK)
        return GR_GENERIC;
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = (float)entry->ElapsedTime;
    return GR_OK;
}

// Succeeds also when the texture has no such frame.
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
    TexturePlayback* entry = FindPlayback(id);
    if (entry == nullptr)
        return GR_GENERIC;
    const float milliseconds = (float)((double)deltaSeconds * MILLISECONDS_PER_SECOND);
    entry->Advance(milliseconds);
    return GR_OK;
}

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
    return GR_OK;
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

// The entry stays in the map also under its old name.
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
        if (parent != child)
            AddRefEntryRecursive(parent);
        if (parent->Children.size() < requiredCount)
            parent->Children.resize(requiredCount, nullptr);
        parent->Children[childIndex] = child;
    }
    else
    {
        char anonymousName[64];
        std::sprintf(anonymousName, "anon%i", (int)reinterpret_cast<intptr_t>(handle));
        if (!CreateTextureRecord(handle, anonymousName, &child, false))
            return GR_GENERIC;
        if (child->Children.size() < requiredCount)
            child->Children.resize(requiredCount, nullptr);
        child->Children[childIndex] = child;
    }
    return GR_OK;
}

// The reference stays also when the texture is no longer in the library and the call fails.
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
