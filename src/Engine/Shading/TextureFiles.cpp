// Reads the files of the texture library: DDS and TGA files with their mip levels, cube maps and
// animated textures.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp and DX8TexLoader_inl.h.

#include "TextureLibrary.h"
#include "Decomp/BitCast.h"
#include "Decomp/TextBuffer.h"
#include "ReadFile/UtfNode.h"
#include "Render/Slots.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include "SDK/D3D8Min.h"

// Constants local to this file.
namespace
{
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

    // For an animated texture without the file "FPS".
    constexpr float DEFAULT_FRAMES_PER_SECOND = 24.0f;
} // namespace

// Types and helpers local to this file.
namespace
{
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
    // The header must be supported. palette is written only for an image with a palette.
    std::unique_ptr<unsigned char[]> DecodeTGATexture(const unsigned char* blob, unsigned long* outFormat,
                                                      unsigned char* palette)
    {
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
        std::unique_ptr<unsigned char[]> image(new unsigned char[height * pitch]);
        unsigned char* const pixels = image.get();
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
        return image;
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
} // namespace

// Helpers local to this file.
namespace
{
    FileSystemDesc MakeTextureDescriptor(const char* name)
    {
        FileSystemDesc desc;
        desc.Init(name, "FileSystem");
        return desc;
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
    if (!ReadUtfValue(textureFileSystem, "Texture count", &textureCount))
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
    ReadUtfValue(textureFileSystem, "FPS", &framesPerSecond);
    unsigned long frameCount = 0;
    // The textures of the frames keep their references after an error.
    if (!ReadUtfValue(textureFileSystem, "Frame count", &frameCount))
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
        FormatToBuffer(message, format, name, mip);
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
        std::vsnprintf(message, sizeof(message), format, arguments);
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
    const std::unique_ptr<unsigned char[]> pixels = DecodeTGATexture(blob, &uploadFormat, palette);
    const int width = (short)ReadU16(blob, TGA_WIDTH);
    const int height = (short)ReadU16(blob, TGA_HEIGHT);
    const unsigned long pitch = ((PixelFormatGetDesc(uploadFormat)->Bpp + 7) >> 3) * width;
    unsigned int format = uploadFormat;
    const Genresult result = m_Pipeline->SetTextureLevelData(handle, level, width, height, pitch,
        &format, pixels.get(), nullptr, uploadFormat == TEXTURE_FORMAT_P8 ? palette : nullptr);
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
        FormatToBuffer(message, "load texture: file contains an old or unknown format, ignoring\n%s", childName);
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
                    FormatToBuffer(message, "failed to load '%s'", findData.cFileName);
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
