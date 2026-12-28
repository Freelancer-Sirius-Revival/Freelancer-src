// The texture library: the textures by name, their groups and animations, and the choice of a pixel
// format. TextureFiles.cpp reads the files.
//
// Retail: Shading.dll, Src\Shading\TextureLibrary\TextureLibrary.cpp and DX8TexLoader_inl.h.

#include "TextureLibrary.h"
#include "DACOM/ProfileValue.h"
#include "Decomp/MsvcrtCompat.h"
#include "Decomp/TextBuffer.h"
#include "Render/Slots.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "SDK/D3D8Min.h"

// Constants local to this file.
namespace
{
    constexpr int UNKNOWN_PLAYBACK = -1;

    // Bits of a pixel, and of its red, green, blue and alpha part. The sixth number is also
    // compared with the alpha bits.
    constexpr int FORMAT_MAP_FIELDS = 6;
    constexpr unsigned long P8_FORMAT_MAP_BITS = 8;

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
        char const* start = cursor;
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
        if (clamped <= zero)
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
    TextureEntry const* source = static_cast<TextureEntry*>(tex);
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
Genresult DACOM_API CTextureLibrary::GetGroupPixelFormat(void* record, void* unused, int* outFormat)
{
    (void)unused;
    TextureEntry const* entry = static_cast<TextureEntry*>(record);
    if (entry != nullptr && !entry->Frames.empty())
    {
        RpTextureHandle const* const handle = entry->Children[0]->GPUHandle;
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
    TextureGroup const* group = FindGroup(id);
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
    TextureEntry const* entry = static_cast<TextureEntry*>(node);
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
    TextureEntry const* entry = static_cast<TextureEntry*>(record);
    if (entry == nullptr)
        return GR_GENERIC;
    *out = entry->TileRate;
    return GR_OK;
}

// Retail: 0x06ec3000
Genresult DACOM_API CTextureLibrary::GetFrameCount(void* record, int* out)
{
    *out = 0;
    TextureEntry const* entry = static_cast<TextureEntry*>(record);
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
    TexturePlayback const* entry = FindPlayback(id);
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
    TexturePlayback const* entry = FindPlayback(id);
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
    TexturePlayback const* entry = FindPlayback(id);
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
    TexturePlayback const* entry = FindPlayback(id);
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
    TextureGroup const* group = FindGroup(id);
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
    TextureGroup const* group = FindGroup(id);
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

Genresult DACOM_API CTextureLibrary::RemoveSubTexture(int groupID, void const* record)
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
        FormatToBuffer(anonymousName, "anon%i", (int)reinterpret_cast<intptr_t>(handle));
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
    TexturePlayback const* playback = FindPlayback(id);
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
