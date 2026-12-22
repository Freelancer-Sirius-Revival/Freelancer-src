// WavLib, the WAV reader of soundmanager.dll: finds the chunks of a mapped RIFF/WAVE file and
// decodes compressed sound as a whole through the audio compression manager (ACM).
//
// Retail: SoundManager.dll, Src\WavLib\wavlib.cpp.

#include "SoundManagerInternal.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"

#include <cstdlib>
#include <cstring>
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

    // Decodes the whole sound and gives the PCM to the sink, without the first trimSamples samples
    // and with at most factSamples. A value that is not positive has no effect.
    // Retail: 0x06ee86c0
    bool WavLibAcmDecode(const WAVEFORMATEX* src, const unsigned char* data, unsigned long dataSize,
                                  unsigned long trimSamples, unsigned long factSamples, CWavSink* sink)
    {
        if (s_WavLibDriver == nullptr)
            WavLibInitAcmDriver();
        ACMSTREAMHEADER header;
        memset(&header, 0, sizeof(header));
        WAVEFORMATEX dst;
        dst.wFormatTag = WAVE_FORMAT_PCM;
        bool ok = false;
        HACMSTREAM acm = nullptr;
        if (acmFormatSuggest(s_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, sizeof(dst),
                             ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
            return false;
        if (acmStreamOpen(&acm, s_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, nullptr, 0, 0,
                          ACM_STREAMOPENF_NONREALTIME) != 0)
            return false;
        header.cbStruct = sizeof(header);
        header.cbSrcLength = dataSize;
        if (dataSize < src->nBlockAlign)
            header.cbSrcLength = src->nBlockAlign;
        header.cbSrcLengthUsed = 0;
        header.cbDstLength = 0;
        if (acmStreamSize(acm, header.cbSrcLength, &header.cbDstLength, ACM_STREAMSIZEF_SOURCE) == 0)
        {
            header.cbDstLength += ACM_DECODE_SLACK_BYTES;
            header.cbDstLengthUsed = 0;
            header.pbSrc = const_cast<unsigned char*>(data);
            header.pbDst = static_cast<unsigned char*>(malloc(header.cbDstLength));
            if (header.pbDst != nullptr && acmStreamPrepareHeader(acm, &header, 0) == 0)
            {
                if (acmStreamConvert(acm, &header, ACM_STREAMCONVERTF_END) != 0 ||
                    header.cbDstLengthUsed == 0)
                    FdumpWavLib(FDUMP_ERROR, __LINE__, "WavLib: failed to decompress sound.\n");
                else if (header.cbSrcLength != header.cbSrcLengthUsed)
                    FdumpWavLib(FDUMP_ERROR, __LINE__, "WavLib: did not decode entire sound.\n");
                else
                {
                    unsigned long used = header.cbDstLengthUsed;
                    if (used == header.cbDstLength)
                        FdumpWavLib(FDUMP_WARNING, __LINE__, "WavLib: possible incomplete ACM decode.\n");
                    const int frameBytes =
                        ((int)dst.wBitsPerSample * (int)dst.nChannels) / 8;
                    const unsigned char* pcm = header.pbDst;
                    const int trim = (int)trimSamples;
                    if (trim > 0)
                    {
                        const unsigned long skip = (unsigned long)(frameBytes * trim);
                        if (skip < used)
                        {
                            pcm += skip;
                            used -= skip;
                        }
                    }
                    const int fact = (int)factSamples;
                    if (fact > 0)
                    {
                        const unsigned long cap = (unsigned long)(frameBytes * fact);
                        if (used > cap)
                            used = cap;
                    }
                    unsigned short fmt8[FMT8_WORDS];
                    fmt8[FMT8_CHANNELS] = dst.nChannels;
                    fmt8[FMT8_BYTES_PER_SAMPLE] = (unsigned short)(dst.wBitsPerSample >> 3);
                    fmt8[FMT8_SAMPLES_PER_SEC] = (unsigned short)dst.nSamplesPerSec;
                    fmt8[FMT8_BLOCK_ALIGN] = (unsigned short)(fmt8[FMT8_BYTES_PER_SAMPLE] * fmt8[FMT8_CHANNELS]);
                    ok = sink->Consume(fmt8, pcm, used);
                }
            }
        }
        if (acm == nullptr)
            return ok;

        if (header.cbStruct != 0)
            acmStreamUnprepareHeader(acm, &header, 0);
        if (header.pbDst != nullptr)
        {
            free(header.pbDst);
            header.pbDst = nullptr;
        }
        acmStreamClose(acm, 0);
        return ok;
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
    for (;;)
    {
        const RIFFCHUNK* chunk = reinterpret_cast<const RIFFCHUNK*>(map.Range(map.Cursor, sizeof(RIFFCHUNK)));
        if (chunk == nullptr)
            break;
        map.Cursor += sizeof(RIFFCHUNK);
        const unsigned long id = chunk->fcc;
        if (id == mmioFOURCC('f', 'a', 'c', 't'))
            factChunk = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == mmioFOURCC('t', 'r', 'i', 'm'))
            trimChunk = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == mmioFOURCC('f', 'm', 't', ' '))
            fmtChunk = chunk;
        else if (id == mmioFOURCC('d', 'a', 't', 'a'))
            dataChunk = chunk;
        // Chunks are not padded to an even size here.
        long next = (long)(chunk->cb + map.Cursor);
        if (next < 0)
            next = 0;
        if (next > (long)map.Size)
            next = (long)map.Size;
        map.Cursor = (unsigned long)next;
    }
    if (fmtChunk == nullptr || dataChunk == nullptr)
        return 0;
    const WAVEFORMATEX* format = reinterpret_cast<const WAVEFORMATEX*>(fmtChunk + 1);
    const unsigned short tag = format->wFormatTag;
    if (fmtChunk->cb < (tag == WAVE_FORMAT_PCM ? sizeof(WAVEFORMAT) : sizeof(WAVEFORMATEX)))
        return 0;
    unsigned long factSamples = NO_SAMPLE_COUNT;
    if (factChunk != nullptr && factChunk->Header.cb >= sizeof(factChunk->Value))
        factSamples = factChunk->Value;
    unsigned long trimSamples = NO_SAMPLE_COUNT;
    if (trimChunk != nullptr && trimChunk->Header.cb == sizeof(trimChunk->Value))
        trimSamples = trimChunk->Value;
    const unsigned char* samples = reinterpret_cast<const unsigned char*>(dataChunk + 1);
    if (tag != WAVE_FORMAT_PCM)
        return WavLibAcmDecode(format, samples, dataChunk->cb, trimSamples, factSamples, sink) ? 1 : 0;
    unsigned short fmt8[FMT8_WORDS];
    fmt8[FMT8_CHANNELS] = format->nChannels;
    fmt8[FMT8_BYTES_PER_SAMPLE] = (unsigned short)(format->wBitsPerSample >> 3);
    fmt8[FMT8_SAMPLES_PER_SEC] = (unsigned short)format->nSamplesPerSec;
    fmt8[FMT8_BLOCK_ALIGN] = (unsigned short)(fmt8[FMT8_BYTES_PER_SAMPLE] * fmt8[FMT8_CHANNELS]);
    return sink->Consume(fmt8, samples, dataChunk->cb);
}
