// WavLib, the WAV reader of soundmanager.dll: finds the chunks of a mapped RIFF/WAVE file and
// decodes compressed sound as a whole through the audio compression manager (ACM).
//
// Retail: SoundManager.dll, Src\WavLib\wavlib.cpp.

#include "SoundManagerInternal.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"

#include <algorithm>
#include <cstring>
#include <vector>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>
#include <stdint.h>

#pragma comment(lib, "msacm32.lib")

// Types and helpers local to this file.
namespace
{
    // Off: WavLibLoad loads nothing.
    bool s_LoadWaves = true;

    // Room for output beyond the estimate of acmStreamSize.
    constexpr DWORD ACM_DECODE_SLACK_BYTES = 0x2000;
    // There is no 'fact' or 'trim' chunk.
    constexpr unsigned long NO_SAMPLE_COUNT = 0xFFFFFFFF;

    void FdumpWavLib(unsigned int flags, int line, const char* message)
    {
        FdumpAt((int)flags, __FILE__, line, message);
    }

    void ReportCutFile(IFileSystem* fileSystem)
    {
        char path[MAX_PATH] = {};
        fileSystem->GetFileSysPath(path, sizeof(path) - 1);
        char message[FDUMP_TEXT_SIZE];
        FdumpWavLib(FDUMP_WARNING, __LINE__,
                    FormatFdumpText(message, "WavLib: '%s' ends before the end of its data chunk\n", path));
    }

    HACMDRIVER s_WavLibDriver = nullptr;

    // Opens the ACM driver with this name; fails when it is not installed.
    // Retail: 0x06ee8d00
    HACMDRIVER WavLibOpenAcmDriver(const char* longName)
    {
        AcmDriverSearch search;
        search.LongName = longName;
        search.DriverID = nullptr;
        if (acmDriverEnum(AcmDriverSearchCallback, reinterpret_cast<DWORD_PTR>(&search), 0) != 0)
            return nullptr;
        HACMDRIVER driver = nullptr;
        if (acmDriverOpen(&driver, search.DriverID, 0) != 0)
            return nullptr;
        return driver;
    }

    // Without that driver ACM chooses the decoder.
    // Retail: 0x06ee8660
    void WavLibInitAcmDriver()
    {
        s_WavLibDriver = WavLibOpenAcmDriver("Fraunhofer IIS MPEG Layer-3 Codec (advanced)");
    }

    // An open mapping; the destructor closes it.
    struct WavLibMap
    {
        IFileSystem* FileSystem;
        unsigned int Handle;
        const unsigned char* View;
        unsigned long Size;
        unsigned long Cursor;

        // Retail: 0x06ee8c00
        ~WavLibMap()
        {
            if (Handle != NO_FILE_HANDLE && FileSystem != nullptr)
            {
                FileSystem->CloseFile((unsigned long)Handle);
                Handle = NO_FILE_HANDLE;
            }
        }

        // Retail: 0x06ee8c30
        const unsigned char* Range(unsigned long offset, unsigned long length) const
        {
            if (Handle == NO_FILE_HANDLE)
                return nullptr;
            if (offset + length > Size)
                return nullptr;
            return View + offset;
        }
    };

    // Gives decoded PCM to the sink, without the first trimSamples samples and with at most
    // factSamples. A value that is not positive has no effect.
    bool ConsumeDecodedPcm(const WAVEFORMATEX& format, const unsigned char* pcm, unsigned long byteCount,
                           int trimSamples, int factSamples, CWavSink* sink)
    {
        const int frameBytes = ((int)format.wBitsPerSample * (int)format.nChannels) / 8;
        if (trimSamples > 0)
        {
            const unsigned long skip = (unsigned long)(frameBytes * trimSamples);
            if (skip < byteCount)
            {
                pcm += skip;
                byteCount -= skip;
            }
        }
        if (factSamples > 0)
            byteCount = std::min<unsigned long>(byteCount, (unsigned long)(frameBytes * factSamples));

        unsigned short fmt8[FMT8_WORDS];
        fmt8[FMT8_CHANNELS] = format.nChannels;
        fmt8[FMT8_BYTES_PER_SAMPLE] = (unsigned short)(format.wBitsPerSample >> 3);
        fmt8[FMT8_SAMPLES_PER_SEC] = (unsigned short)format.nSamplesPerSec;
        fmt8[FMT8_BLOCK_ALIGN] = (unsigned short)(fmt8[FMT8_BYTES_PER_SAMPLE] * fmt8[FMT8_CHANNELS]);
        return sink->Consume(fmt8, pcm, byteCount) != 0;
    }

    // Decodes the source of header, which has the size of the source and the estimated size of the
    // output, into decoded. False when the decoder fails or stops before the end of the source.
    bool ConvertAcmStream(HACMSTREAM acm, ACMSTREAMHEADER& header, std::vector<unsigned char>& decoded)
    {
        header.cbDstLength += ACM_DECODE_SLACK_BYTES;
        decoded.resize(header.cbDstLength);
        header.pbDst = decoded.data();
        if (acmStreamPrepareHeader(acm, &header, 0) != 0)
            return false;

        const bool converted = acmStreamConvert(acm, &header, ACM_STREAMCONVERTF_END) == 0;
        const bool complete = header.cbSrcLength == header.cbSrcLengthUsed;
        const unsigned long decodedBytes = header.cbDstLengthUsed;
        acmStreamUnprepareHeader(acm, &header, 0);
        if (!converted || decodedBytes == 0)
        {
            FdumpWavLib(FDUMP_ERROR, __LINE__, "WavLib: failed to decompress sound.\n");
            return false;
        }
        if (!complete)
        {
            FdumpWavLib(FDUMP_ERROR, __LINE__, "WavLib: did not decode entire sound.\n");
            return false;
        }
        if (decodedBytes == decoded.size())
            FdumpWavLib(FDUMP_WARNING, __LINE__, "WavLib: possible incomplete ACM decode.\n");
        decoded.resize(decodedBytes);
        return true;
    }

    // Decodes the whole sound and gives the PCM to the sink (see ConsumeDecodedPcm).
    // Retail: 0x06ee86c0
    bool WavLibAcmDecode(const WAVEFORMATEX* src, const unsigned char* data, unsigned long dataSize,
                                  unsigned long trimSamples, unsigned long factSamples, CWavSink* sink)
    {
        if (s_WavLibDriver == nullptr)
            WavLibInitAcmDriver();
        WAVEFORMATEX dst = {};
        dst.wFormatTag = WAVE_FORMAT_PCM;
        if (acmFormatSuggest(s_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, sizeof(dst),
                             ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
            return false;
        HACMSTREAM acm = nullptr;
        if (acmStreamOpen(&acm, s_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, nullptr, 0, 0,
                          ACM_STREAMOPENF_NONREALTIME) != 0)
            return false;

        ACMSTREAMHEADER header = {};
        header.cbStruct = sizeof(header);
        header.pbSrc = const_cast<unsigned char*>(data);
        header.cbSrcLength = std::max<unsigned long>(dataSize, (unsigned long)src->nBlockAlign);
        std::vector<unsigned char> decoded;
        const bool converted =
            acmStreamSize(acm, header.cbSrcLength, &header.cbDstLength, ACM_STREAMSIZEF_SOURCE) == 0 &&
            ConvertAcmStream(acm, header, decoded);
        acmStreamClose(acm, 0);
        return converted && ConsumeDecodedPcm(dst, decoded.data(), (unsigned long)decoded.size(),
                                              (int)trimSamples, (int)factSamples, sink);
    }
} // namespace

void __cdecl SoundManagerSetLoadWaves(bool load)
{
    s_LoadWaves = load;
}

// Reads the file and gives its format and samples to the sink, which must copy them. Returns the
// result of the sink, or 0 for a file that cannot be read.
// Retail: 0x06ee8960
unsigned char WavLibLoad(IFileSystem* fileSystem, CWavSink* sink)
{
    WavLibMap map;
    map.FileSystem = fileSystem;
    map.Handle = NO_FILE_HANDLE;
    map.View = nullptr;
    map.Size = 0;
    map.Cursor = 0;
    if (fileSystem == nullptr || !s_LoadWaves)
        return 0;
    map.Handle = (unsigned int)fileSystem->CreateMapping(0, 0, PAGE_READONLY, 0, 0, 0);
    if (map.Handle == NO_FILE_HANDLE)
        return 0;
    map.View = static_cast<const unsigned char*>(
        fileSystem->MapFileView((unsigned long)map.Handle, FILE_MAP_READ, 0, 0, 0));
    map.Size = fileSystem->GetSize(0, 0);
    map.Cursor = 0;
    if (map.View == nullptr)
        return 0;
    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(map.Range(0, sizeof(RIFFLIST)));
    if (riff == nullptr)
        return 0;
    map.Cursor += sizeof(RIFFLIST);
    if (riff->fcc != mmioFOURCC('R', 'I', 'F', 'F') ||
        riff->fccListType != mmioFOURCC('W', 'A', 'V', 'E'))
        return 0;
    // Pointers to the chunk headers; of two chunks with the same name the later one counts.
    const RIFFCHUNK* fmtChunk = nullptr;
    const RiffDwordChunk* factChunk = nullptr;
    const RiffDwordChunk* trimChunk = nullptr;
    const RIFFCHUNK* dataChunk = nullptr;
    unsigned long formatBytes = 0;
    unsigned long dataBytes = 0;
    for (;;)
    {
        const RIFFCHUNK* chunk = reinterpret_cast<const RIFFCHUNK*>(map.Range(map.Cursor, sizeof(RIFFCHUNK)));
        if (chunk == nullptr)
            break;
        map.Cursor += sizeof(RIFFCHUNK);
        const unsigned long id = chunk->fcc;
        const unsigned long bytes = RiffChunkBytesInFile(chunk, map.Cursor, map.Size);
        const RiffDwordChunk* const dwordChunk =
            bytes >= sizeof(DWORD) ? reinterpret_cast<const RiffDwordChunk*>(chunk) : nullptr;
        if (id == mmioFOURCC('f', 'a', 'c', 't'))
            factChunk = dwordChunk;
        else if (id == mmioFOURCC('t', 'r', 'i', 'm'))
            trimChunk = dwordChunk;
        else if (id == mmioFOURCC('f', 'm', 't', ' '))
        {
            fmtChunk = chunk;
            formatBytes = bytes;
        }
        else if (id == mmioFOURCC('d', 'a', 't', 'a'))
        {
            dataChunk = chunk;
            dataBytes = bytes;
        }
        // Chunks are not padded to an even size here.
        map.Cursor += bytes;
    }
    if (fmtChunk == nullptr || dataChunk == nullptr || formatBytes < sizeof(WAVEFORMAT))
        return 0;
    const WAVEFORMATEX* format = reinterpret_cast<const WAVEFORMATEX*>(fmtChunk + 1);
    const unsigned short tag = format->wFormatTag;
    if (formatBytes < (tag == WAVE_FORMAT_PCM ? sizeof(PCMWAVEFORMAT) : sizeof(WAVEFORMATEX)))
        return 0;
    const unsigned long formatOffset =
        (unsigned long)(reinterpret_cast<const unsigned char*>(format) - map.View);
    if (!IsWaveFormatInFile(format, map.Size - formatOffset))
        return 0;
    if (dataBytes < dataChunk->cb)
    {
        ReportCutFile(fileSystem);
        if (format->nBlockAlign != 0)
            dataBytes -= dataBytes % format->nBlockAlign;
        if (dataBytes == 0)
            return 0;
    }
    unsigned long factSamples = NO_SAMPLE_COUNT;
    if (factChunk != nullptr && factChunk->Header.cb >= sizeof(factChunk->Value))
        factSamples = factChunk->Value;
    unsigned long trimSamples = NO_SAMPLE_COUNT;
    if (trimChunk != nullptr && trimChunk->Header.cb == sizeof(trimChunk->Value))
        trimSamples = trimChunk->Value;
    const unsigned char* samples = reinterpret_cast<const unsigned char*>(dataChunk + 1);
    // The decoder reads at least one block.
    if (tag != WAVE_FORMAT_PCM && format->nBlockAlign > map.Size - (unsigned long)(samples - map.View))
        return 0;
    if (tag != WAVE_FORMAT_PCM)
        return WavLibAcmDecode(format, samples, dataBytes, trimSamples, factSamples, sink) ? 1 : 0;
    unsigned short fmt8[FMT8_WORDS];
    fmt8[FMT8_CHANNELS] = format->nChannels;
    fmt8[FMT8_BYTES_PER_SAMPLE] = (unsigned short)(format->wBitsPerSample >> 3);
    fmt8[FMT8_SAMPLES_PER_SEC] = (unsigned short)format->nSamplesPerSec;
    fmt8[FMT8_BLOCK_ALIGN] = (unsigned short)(fmt8[FMT8_BYTES_PER_SAMPLE] * fmt8[FMT8_CHANNELS]);
    if (fmt8[FMT8_BLOCK_ALIGN] == 0)
        return 0;
    return sink->Consume(fmt8, samples, dataBytes);
}
