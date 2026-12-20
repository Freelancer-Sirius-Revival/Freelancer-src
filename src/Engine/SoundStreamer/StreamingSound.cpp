// One stream of the streaming sound component (StreamingSound): opening a WAV or MP3 file through
// the file system, ACM decoding, and keeping its DirectSound buffer filled through the states
// idle, ready, priming, playing, draining and ended. Declared in SoundStreamerInternal.h.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\NewStream.cpp.

#include "SoundStreamerInternal.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/TextOrEmpty.h"

#include <cstring>
#include <mmsystem.h>

// Constants local to this file.
namespace
{
    // m_FactSamples without a 'fact' chunk: the output is not limited.
    constexpr unsigned long NO_FACT_SAMPLES = 0xFFFFFFFF;

    // m_EncoderDelayBytes before the first conversion from the start of the data computes it.
    constexpr long ENCODER_DELAY_UNSET = -1;

    // m_DrainEndCursor while the decode heap still holds PCM: Pump sets it when the heap is
    // empty.
    constexpr unsigned long DRAIN_END_NOT_ARMED = 0xFFFFFFFF;

    // AcmConvertBlock's destination size that asks for source without a limit.
    constexpr unsigned long UNLIMITED_BYTES = 0xFFFFFFFF;

    // The silence written after the end of the data: a quarter second (bytes per second / 4).
    constexpr unsigned long TAIL_SILENCE_DIVISOR = 4;

    // PrefillAndPlay requests at most this many seconds of PCM, and starts the buffer once
    // this many seconds are buffered.
    constexpr float PREFILL_MAX_SECONDS = 1.0f;
    constexpr float START_BUFFERED_SECONDS = 0.25f;

    // The PCM bytes of one source block when acmStreamSize cannot tell.
    constexpr DWORD DEFAULT_PCM_BLOCK_BYTES = 0x1000;

    // The decode heap holds this many PCM blocks.
    constexpr unsigned long DECODE_HEAP_BLOCKS = 3;
} // namespace

// Helpers local to this file.
namespace
{
    // No pointer tests.
    void CopyBytes(void* dest, const void* src, unsigned long count)
    {
        memcpy(dest, src, count);
    }

    // Only when the count is non-zero; no pointer test.
    void ZeroBytes(void* dest, unsigned long count)
    {
        if (count == 0)
            return;
        memset(dest, 0, count);
    }

    // No zero test on the block size.
    unsigned long AlignDown(unsigned long value, unsigned long align)
    {
        return (value / align) * align;
    }

    unsigned long AlignUp(unsigned long value, unsigned long align)
    {
        if (align == 0)
            return 0;
        return ((value + align - 1) / align) * align;
    }

    // Flags added to every stream buffer (SoundStreamerSetGlobalFocus).
    unsigned long s_ExtraBufferFlags = 0;
} // namespace

void __cdecl SoundStreamerSetGlobalFocus(bool globalFocus)
{
    s_ExtraBufferFlags = globalFocus ? DSBCAPS_GLOBALFOCUS : 0;
}

// Request playback. Pump starts the buffer once it has enough PCM.
// Retail: 0x06ef1d10
void StreamingSound::Start()
{
    if (m_WantPlay == 0)
        m_WantPlay = 1;
    if (m_State == STREAM_READY || m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_State = STREAM_PRIMING;
}

long StreamingSound::FocusOffset = 0;

void StreamingSound::ApplyBufferVolume()
{
    if (m_Buffer == nullptr)
        return;
    long const volume = m_Volume + FocusOffset;
    m_Buffer->SetVolume(volume < DSBVOLUME_MIN ? DSBVOLUME_MIN : volume);
}

// The value is stored before the buffer test.
// Retail: 0x06ef1d50
void StreamingSound::SetVolume(long value)
{
    m_Volume = value;
    ApplyBufferVolume();
}

// As SetVolume, for the pan.
// Retail: 0x06ef1da0
void StreamingSound::SetPan(long value)
{
    m_Pan = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetPan(value);
}

// The buffer's value when it answers, else the cached m_Volume.
// Retail: 0x06ef1d70
long StreamingSound::QueryBufferVolume()
{
    if (m_Buffer != nullptr)
    {
        long queried = 0;
        if (m_Buffer->GetVolume(&queried) >= 0)
            return queried;
    }
    return m_Volume;
}

// Retail: 0x06ef1dc0
long StreamingSound::QueryBufferPan()
{
    if (m_Buffer != nullptr)
    {
        long queried = 0;
        if (m_Buffer->GetPan(&queried) >= 0)
            return queried;
    }
    return m_Pan;
}

// The stream handle constructor. calloc gives m_DecodeCap, m_DecodeRead, m_DecodeFilled and
// m_FmtPad 0; none of them is read before LoadWav or the decoder writes it.
// Retail: 0x06ef1200
void StreamingSound::Construct(const char* name, IDAComponent* fs)
{
    const size_t nameLen = strlen(name);
    m_Path = static_cast<char*>(malloc(nameLen + 1));
    memcpy(m_Path, name, nameLen + 1);
    m_PathLen = (unsigned long)nameLen;
    m_PathCap = (unsigned long)(nameLen + 1);
    m_FileSystem = fs;
    if (fs != nullptr)
        fs->AddRef();
    m_FileHandle = NO_FILE_HANDLE;
    m_MapHandle = NO_FILE_HANDLE;
    m_FactSamples = NO_FACT_SAMPLES;
    m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
}

unsigned long StreamingSound::PcmFrameBytes()
{
    const unsigned long bits = (unsigned long)m_PcmFormat.wBitsPerSample;
    const unsigned long channels = (unsigned long)m_PcmFormat.nChannels;
    const long product = (long)(bits * channels);
    return (unsigned long)((product + (product >> 31 & 7)) >> 3);
}

unsigned char StreamingSound::DecodeHeapExhausted()
{
    if (m_DecodeHeap == nullptr)
        return 1;
    if (m_DecodeRead < m_DecodeFilled)
        return 0;
    return 1;
}

// Retail: 0x06ef28c0
unsigned char* StreamingSound::PeekMapped(unsigned long offset, unsigned long size)
{
    // Unsigned range check; no view test.
    if (m_MapHandle == NO_FILE_HANDLE)
        return nullptr;
    if (offset + size > m_MappedSize)
        return nullptr;
    return m_MappedView + offset;
}

// Retail: 0x06ef2850
unsigned char StreamingSound::MapFileView()
{
    if (m_FileSystem == nullptr)
        return 0;
    IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
    const unsigned long map =
        (unsigned long)fs->CreateMapping(m_FileHandle, 0, PAGE_READONLY, 0, 0, 0);
    m_MapHandle = map;
    if (map == NO_FILE_HANDLE)
        return 0;
    const unsigned long view = (unsigned long)fs->MapFileView(map, FILE_MAP_READ, 0, 0, 0);
    m_MappedView = reinterpret_cast<unsigned char*>(view);
    m_MappedSize = fs->GetSize(m_FileHandle, 0);
    m_ReadCursor = 0;
    return m_MappedView != nullptr ? 1 : 0;
}

// An empty path selects the file system's own file through handle zero.
void StreamingSound::OpenNestedWavFile()
{
    if (m_Path == nullptr || m_Path[0] == 0)
    {
        m_FileHandle = 0;
        return;
    }
    FileSystemDesc desc;
    desc.Init(m_Path, "FileSystem");
    m_FileHandle = static_cast<IFileSystem*>(m_FileSystem)
                             ->OpenByDesc(&desc);
}

// The buffer's play cursor; 0 when the stream is not playing or has no buffer.
// Retail: 0x06ef1040
unsigned long StreamingSound::GetPlayCursor()
{
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING && m_State != STREAM_DRAINING)
        return 0;
    if (m_Buffer == nullptr)
        return 0;
    DWORD play = 0;
    const HRESULT hr = m_Buffer->GetCurrentPosition(&play, nullptr);
    if (hr < 0)
        return 0;
    return play;
}

// Retail: 0x06ef1080
unsigned long StreamingSound::GetBufferedBytes()
{
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write >= play)
        return write - play;
    return (m_BufferBytes - play) + write;
}

// Split the writable bytes at the end of the circular buffer. Equal cursors mean empty.
// Retail: 0x06ef10b0
unsigned long StreamingSound::ComputeLockFree(unsigned long* lock1, unsigned long* lock2)
{
    *lock1 = 0;
    *lock2 = 0;
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING)
        return 0;
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write < play)
    {
        *lock1 = play - write;
        return *lock1;
    }
    if (write < m_BufferBytes)
    {
        *lock1 = m_BufferBytes - write;
        *lock2 = play;
        return *lock1 + *lock2;
    }
    *lock1 = play;
    return *lock1;
}

// Retail: 0x06ef23c0
unsigned char StreamingSound::LockBufferRegion(unsigned long want)
{
    // want == 0 or a failed Lock (no buffer test) clears only the two pointers; the byte
    // counts are left as they are.
    if (m_WriteCursor >= m_BufferBytes)
        m_WriteCursor = 0;
    if (want != 0)
    {
        const HRESULT hr = m_Buffer->Lock(m_WriteCursor, want, &m_LockPtr1,
                                                &m_LockBytes1, &m_LockPtr2,
                                                &m_LockBytes2, 0);
        if (hr >= 0)
            return 1;
    }
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    return 0;
}

// Discard leading delay across blocks and limit output to the WAV fact sample count.
// At the limit, mark all remaining source bytes consumed.
// Retail: 0x06ef22d0
unsigned long StreamingSound::TrimEncoderDelay(unsigned char* dest, unsigned long count)
{
    long delay = m_EncoderDelayBytes;
    if (delay > 0)
    {
        if (delay < (long)count)
        {
            const unsigned long skip = (unsigned long)delay;
            memmove(dest, dest + skip, count - skip);
            m_EncoderDelayBytes = 0;
            count -= skip;
        }
        else
        {
            m_EncoderDelayBytes = delay - (long)count;
            count = 0;
        }
    }
    if (m_FactSamples != NO_FACT_SAMPLES)
    {
        const unsigned long limit = PcmFrameBytes() * m_FactSamples;
        if ((long)(m_EmittedPcm + count) >= (long)limit)
        {
            count = limit - m_EmittedPcm;
            m_AcmHeader.cbSrcLengthUsed = m_DataSize - m_DataCursor;
            if (m_Loop != 0)
                ReopenAcmStream();
            m_DecodeRead = 0;
            m_DecodeFilled = 0;
            m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
        }
    }
    m_EmittedPcm += count;
    return count;
}

// Advance by the PCM bytes left after trimming. The second region starts at byte zero.
// Retail: 0x06ef2440
unsigned long StreamingSound::UnlockAdvance(unsigned long used1, unsigned long used2)
{
    if (m_LockPtr1 == nullptr)
        return 0;
    unsigned long trimmed1 = 0;
    unsigned long trimmed2 = 0;
    if (used1 != 0)
        trimmed1 = TrimEncoderDelay(static_cast<unsigned char*>(m_LockPtr1), used1);
    if (used2 != 0)
    {
        if (m_EncoderDelayBytes != ENCODER_DELAY_UNSET)
            trimmed2 = TrimEncoderDelay(static_cast<unsigned char*>(m_LockPtr2), used2);
    }
    // No buffer test.
    m_Buffer->Unlock(m_LockPtr1, trimmed1, m_LockPtr2, trimmed2);
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    if (trimmed2 == 0)
    {
        m_WriteCursor += trimmed1;
        return trimmed1;
    }
    m_WriteCursor = trimmed2;
    return trimmed1 + trimmed2;
}

// Point the ACM header at the next source bytes, rewinding at the end of the data chunk.
// Retail: 0x06ef1fb0
void StreamingSound::PrepareAcmSource(unsigned long want)
{
    if (want < m_SourceBlockBytes)
        want = m_SourceBlockBytes;
    if (m_DataCursor >= m_DataSize)
    {
        m_DataCursor = 0;
        m_EmittedPcm = 0;
        m_DecodeRead = 0;
        m_DecodeFilled = 0;
    }
    unsigned long remain = m_DataSize - m_DataCursor;
    if (remain < want)
        want = remain;
    if (want == 0)
        return;
    m_AcmHeader.pbSrc = m_DataPtr + m_DataCursor;
    m_AcmHeader.cbSrcLength = want;
    m_AcmHeader.cbSrcLengthUsed = 0;
}

// Reserve a final source block for a separate conversion when the request reaches EOF.
// Only conversions that start at the beginning of the data use the start flag.
// Retail: 0x06ef2190
unsigned char StreamingSound::AcmConvertBlock(void* dest, unsigned long destBytes)
{
    m_AcmHeader.cbSrcLengthUsed = 0;
    m_AcmHeader.cbDstLengthUsed = 0;
    if (m_AcmStream == nullptr)
        return 0;
    // UNLIMITED_BYTES passes through; both divisions are unguarded.
    unsigned long srcWant = 0;
    if (destBytes == UNLIMITED_BYTES)
        srcWant = UNLIMITED_BYTES;
    else
    {
        srcWant = m_AlignedSize * destBytes / m_BytesPerSec;
        srcWant = AlignDown(srcWant, m_SourceBlockBytes);
    }
    PrepareAcmSource(srcWant);
    if (m_AcmHeader.pbSrc == nullptr || m_AcmHeader.cbSrcLength == 0)
        return 0;
    WAVEFORMATEX* fmt = m_FmtBlob;
    if (fmt->wFormatTag == WAVE_FORMAT_MPEGLAYER3 &&
        m_AcmHeader.pbSrc == m_DataPtr && m_EncoderDelayBytes == ENCODER_DELAY_UNSET)
        m_EncoderDelayBytes = (long)(PcmFrameBytes() * m_TrimSamples);
    m_AcmHeader.cbDstLength = destBytes;
    m_AcmHeader.pbDst = static_cast<LPBYTE>(dest);
    unsigned long flags = ACM_STREAMCONVERTF_BLOCKALIGN | ACM_STREAMCONVERTF_END;
    if (m_AcmHeader.pbSrc == m_DataPtr)
        flags = ACM_STREAMCONVERTF_BLOCKALIGN | ACM_STREAMCONVERTF_START;
    const unsigned long srcEnd = m_DataCursor + m_AcmHeader.cbSrcLength;
    if (srcEnd >= m_DataSize && m_AcmHeader.cbSrcLength > m_SourceBlockBytes)
    {
        unsigned long reduced = m_AcmHeader.cbSrcLength - m_SourceBlockBytes;
        if (reduced < m_SourceBlockBytes)
            reduced = m_SourceBlockBytes;
        m_AcmHeader.cbSrcLength = reduced;
    }
    acmStreamPrepareHeader(m_AcmStream, &m_AcmHeader, 0);
    const MMRESULT convertHr =
        acmStreamConvert(m_AcmStream, &m_AcmHeader, flags);
    const MMRESULT unprepHr =
        acmStreamUnprepareHeader(m_AcmStream, &m_AcmHeader, 0);
    if (convertHr == 0 && unprepHr == 0)
        return 1;
    return 0;
}

// Retail: 0x06ef2020
void StreamingSound::ReopenAcmStream()
{
    if (m_AcmStream == nullptr)
        return;
    acmStreamClose(m_AcmStream, 0);
    m_AcmStream = nullptr;
    WAVEFORMATEX* src = m_FmtBlob;
    WAVEFORMATEX* dst = &m_PcmFormat;
    if (acmStreamOpen(&m_AcmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
        Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: unable to re-open stream");
}

// Wait for room to pad the tail with silence without advancing the end of the audio.
// Retail: 0x06ef1ee0
void StreamingSound::SilenceLocked()
{
    if (m_SilenceBytes == 0)
        return;
    const unsigned long buffered = GetBufferedBytes();
    if (m_BufferBytes - buffered < m_SilenceBytes)
        return;
    if (LockBufferRegion(m_SilenceBytes) == 0)
    {
        m_SilenceBytes = 0;
        return;
    }
    ZeroBytes(m_LockPtr1, m_LockBytes1);
    ZeroBytes(m_LockPtr2, m_LockBytes2);
    // No buffer test.
    m_Buffer->Unlock(m_LockPtr1, m_LockBytes1, m_LockPtr2,
                           m_LockBytes2);
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    m_SilenceBytes = 0;
}

// At EOF, let the remaining decoded PCM reach the buffer before rewinding or draining.
// Retail: 0x06ef2090
void StreamingSound::AdvanceSourceOrDrain(unsigned long used)
{
    m_DataCursor += used;
    if (m_DataCursor < m_DataSize)
        return;
    if (m_Loop != 0)
    {
        ReopenAcmStream();
        if (DecodeHeapExhausted() == 0)
            return;
        if (m_EncoderDelayBytes != ENCODER_DELAY_UNSET)
            m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
        m_DataCursor = 0;
        m_EmittedPcm = 0;
        return;
    }
    if (DecodeHeapExhausted() == 0)
    {
        m_DrainEndCursor = DRAIN_END_NOT_ARMED;
        return;
    }
    m_State = STREAM_DRAINING;
    m_DrainStartCursor = GetPlayCursor();
    m_DrainEndCursor = m_WriteCursor;
    m_SilenceBytes = m_BytesPerSec / TAIL_SILENCE_DIVISOR;
    SilenceLocked();
    m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
}

// Replace the two lock lengths with the byte counts actually copied.
unsigned long StreamingSound::CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2)
{
    unsigned long copied1 = 0;
    if (m_DecodeHeap != nullptr)
    {
        unsigned long avail = m_DecodeFilled - m_DecodeRead;
        unsigned long take = lock1;
        if (avail < take)
            take = avail;
        if (take != 0)
        {
            CopyBytes(m_LockPtr1, m_DecodeHeap + m_DecodeRead, take);
            m_DecodeRead += take;
            copied1 = take;
        }
    }
    unsigned long copied2 = 0;
    if (m_DecodeHeap != nullptr)
    {
        unsigned long avail = m_DecodeFilled - m_DecodeRead;
        unsigned long take = lock2;
        if (avail < take)
            take = avail;
        if (take != 0)
        {
            CopyBytes(m_LockPtr2, m_DecodeHeap + m_DecodeRead, take);
            m_DecodeRead += take;
            copied2 = take;
        }
    }
    m_LockBytes1 = copied1;
    m_LockBytes2 = copied2;
    return copied1 + copied2;
}

// Retail: 0x06ef1df0
unsigned long StreamingSound::FillPcmLocked(unsigned long want)
{
    unsigned long copied = 0;
    if (want == 0)
        return 0;
    while (copied < want)
    {
        unsigned long lock1 = 0;
        unsigned long lock2 = 0;
        unsigned long freeBytes = ComputeLockFree(&lock1, &lock2);
        unsigned long take = want - copied;
        if (freeBytes < take)
            take = freeBytes;
        const unsigned long remain = m_DataSize - m_DataCursor;
        if (remain < take)
            take = remain;
        if (take == 0)
            return copied;
        if (LockBufferRegion(take) == 0)
            return copied;
        unsigned char* src = m_DataPtr + m_DataCursor;
        CopyBytes(m_LockPtr1, src, m_LockBytes1);
        if (m_LockBytes2 != 0)
            CopyBytes(m_LockPtr2, src + m_LockBytes1, m_LockBytes2);
        const unsigned long used =
            UnlockAdvance(m_LockBytes1, m_LockBytes2);
        AdvanceSourceOrDrain(used);
        copied += used;
    }
    return copied;
}

// Use leftover PCM first. Keep any excess from the next conversion for the next fill.
// Retail: 0x06ef24f0
void StreamingSound::FillAcmBlock(unsigned long want)
{
    if (m_AcmStream == nullptr || want == 0)
        return;
    if (m_WriteCursor >= m_BufferBytes)
        m_WriteCursor = 0;
    if (m_DecodeHeap != nullptr && m_DecodeRead < m_DecodeFilled)
    {
        if (LockBufferRegion(want) == 0)
            return;
        CopyHeapIntoLocks(m_LockBytes1, m_LockBytes2);
        // The amount written (after the encoder-delay trim) comes off the request, not the
        // bytes copied out of the heap.
        const unsigned long written =
            UnlockAdvance(m_LockBytes1, m_LockBytes2);
        if (m_AcmHeader.cbSrcLengthUsed != 0)
        {
            AdvanceSourceOrDrain(m_AcmHeader.cbSrcLengthUsed);
            m_AcmHeader.cbSrcLengthUsed = 0;
        }
        if (m_DecodeHeap != nullptr && m_DecodeRead < m_DecodeFilled)
            return;
        want -= written;
    }
    if (want == 0)
        return;
    if (LockBufferRegion(want) == 0)
        return;
    // A lock smaller than the decode heap converts into the heap and copies out; otherwise
    // the convert goes straight into the first lock region. A failed convert only clears the
    // success byte.
    unsigned char ok = 1;
    if (m_LockBytes1 < m_DecodeCap)
    {
        if (AcmConvertBlock(m_DecodeHeap, m_DecodeCap) == 0)
            ok = 0;
        const unsigned long produced = m_AcmHeader.cbDstLengthUsed;
        if (produced != 0)
        {
            m_DecodeRead = 0;
            m_DecodeFilled = produced;
            CopyHeapIntoLocks(m_LockBytes1, m_LockBytes2);
            m_AcmHeader.cbDstLengthUsed = m_LockBytes1 + m_LockBytes2;
        }
        else
        {
            m_LockBytes1 = 0;
            m_LockBytes2 = 0;
        }
    }
    else
    {
        if (AcmConvertBlock(m_LockPtr1, m_LockBytes1) == 0)
            ok = 0;
        m_LockBytes1 = m_AcmHeader.cbDstLengthUsed;
        m_LockBytes2 = 0;
    }
    UnlockAdvance(m_LockBytes1, m_LockBytes2);
    if (ok == 0)
        return;

    if (m_AcmHeader.cbSrcLengthUsed != 0)
    {
        AdvanceSourceOrDrain(m_AcmHeader.cbSrcLengthUsed);
        m_AcmHeader.cbSrcLength = 0;
        m_AcmHeader.cbSrcLengthUsed = 0;
    }
    m_AcmHeader.cbDstLength = 0;
    m_AcmHeader.cbDstLengthUsed = 0;
}

// Wait for space for the entire decoded block, including bytes already copied.
// Retail: 0x06ef27a0
void StreamingSound::Fill(unsigned long want)
{
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING)
        return;
    unsigned long lock1 = 0;
    unsigned long lock2 = 0;
    const unsigned long freeBytes = ComputeLockFree(&lock1, &lock2);
    if (freeBytes < m_DecodeFilled)
        return;
    if (freeBytes < want)
        want = freeBytes;
    if (want == 0)
        return;
    if (m_AcmStream != nullptr)
        FillAcmBlock(want);
    else
        FillPcmLocked(want);
}

// Retail: 0x06ef1990
void StreamingSound::Stop()
{
    m_WantPlay = 0;
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        if (m_Buffer != nullptr)
            m_Buffer->Stop();
        m_State = STREAM_STOPPED;
    }
}

// Request at most one second of PCM. After filling, a quarter second is enough to start.
// Keep the float rounding points in both time checks (see docs/re/audio.md).
// Retail: 0x06ef19d0
void StreamingSound::PrefillAndPlay()
{
    m_State = STREAM_PRIMING;
    m_WantPlay = 1;
    // m_BufferSeconds clamped to 1.0, compared as a double.
    float thresh = m_BufferSeconds;
    if (thresh > (double)PREFILL_MAX_SECONDS)
        thresh = PREFILL_MAX_SECONDS;
    unsigned long buffered = GetBufferedBytes();
    // The rate is rounded to float first. No zero-rate guard: buffered/0 is inf or NaN, and
    // both go on to Play.
    const float byteRate = (float)(unsigned long long)m_BytesPerSec;
    const double seconds =
        (double)(unsigned long long)buffered / (double)byteRate;
    if (seconds < (double)thresh)
    {
        const unsigned long block = m_PcmFormat.nBlockAlign;
        unsigned long want = 0;
        if (block != 0)
        {
            // The product of two floats is exact in double.
            const unsigned long raw = (unsigned long)(
                (long long)((double)byteRate * (double)thresh));
            want = ((raw + block - 1) / block) * block;
        }
        Fill(want);
        // Clamped to 0.25 and kept on the FPU.
        float waitThresh = m_BufferSeconds;
        if (waitThresh > (double)START_BUFFERED_SECONDS)
            waitThresh = START_BUFFERED_SECONDS;
        buffered = GetBufferedBytes();
        // This division is by the signed rate. Equal or unordered plays.
        const double seconds2 = (double)(unsigned long long)buffered /
                                (double)(long)m_BytesPerSec;
        if ((double)waitThresh > seconds2)
            return;
    }
    if (m_Buffer == nullptr)
    {
        m_State = STREAM_IDLE;
        Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: invalid sound buffer");
        return;
    }
    const HRESULT hr = m_Buffer->Play(0, 0, DSBPLAY_LOOPING);
    if (hr != 0)
    {
        m_State = STREAM_IDLE;
        Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: failed to play");
        return;
    }
    if (m_State == STREAM_PRIMING)
        m_State = STREAM_PLAYING;
}

// Prime a requested stream or check whether playback has left the final audio region.
// Reapply volume and pan while the stream remains active.
// Retail: 0x06ef1b70
unsigned char StreamingSound::Pump()
{
    if (m_State == STREAM_PRIMING)
    {
        if (m_WantPlay != 0)
            PrefillAndPlay();
    }
    else if (m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_WantPlay = 0;
    else if (m_State == STREAM_DRAINING)
    {
        if (m_Buffer == nullptr)
        {
            Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: missing buffer?");
            m_State = STREAM_ENDED;
            return 0;
        }
        if (m_DrainEndCursor == DRAIN_END_NOT_ARMED && DecodeHeapExhausted() != 0)
            m_DrainEndCursor = m_WriteCursor;
        DWORD play = 0;
        const HRESULT hr = m_Buffer->GetCurrentPosition(&play, nullptr);
        unsigned char inside = 0;
        if (hr >= 0)
        {
            const unsigned long startMark = m_DrainStartCursor;
            const unsigned long endMark = m_DrainEndCursor;
            if (startMark > endMark)
            {
                if (play < endMark || play >= startMark)
                    inside = 1;
            }
            else if (play >= startMark && play < endMark)
                inside = 1;
        }
        else
            Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: failed to get play position");
        if (hr >= 0 && inside != 0)
        {
            if (m_SilenceBytes != 0)
                SilenceLocked();
        }
        else
        {
            Stop();
            m_State = STREAM_ENDED;
        }
    }
    // No buffer test.
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        ApplyBufferVolume();
        m_Buffer->SetPan(m_Pan);
        return 1;
    }
    return 0;
}

// Retail: 0x06ef1120
void StreamingSound::ReleaseResources()
{
    // The teardown and destructor sequence; the caller frees the block.
    m_BufferReady = 0;
    if (m_Buffer != nullptr)
    {
        m_Buffer->Stop();
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
    m_DataPtr = nullptr;
    m_FmtBlob = nullptr;
    if (m_FileSystem != nullptr)
    {
        IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
        if (m_MapHandle != NO_FILE_HANDLE)
        {
            fs->CloseFile(m_MapHandle);
            m_MapHandle = NO_FILE_HANDLE;
        }
        if (m_FileHandle != NO_FILE_HANDLE)
        {
            fs->CloseFile(m_FileHandle);
            m_FileHandle = NO_FILE_HANDLE;
        }
        m_FileSystem->Release();
        m_FileSystem = nullptr;
    }
    if (m_AcmStream != nullptr)
    {
        free(m_DecodeHeap);
        m_DecodeHeap = nullptr;
        m_AcmHeader.pbSrc = nullptr;
        m_AcmHeader.pbDst = nullptr;
        acmStreamClose(m_AcmStream, 0);
        m_AcmStream = nullptr;
    }
    m_State = STREAM_IDLE;
    // m_DecodeHeap is freed again when still set (no ACM stream but a decode heap).
    if (m_DecodeHeap != nullptr)
    {
        free(m_DecodeHeap);
        m_DecodeHeap = nullptr;
    }
    free(m_Path);
    m_Path = nullptr;
}

// Choose a PCM format and reserve temporary storage for three decoded blocks.
// Retail: 0x06ef13d0
bool StreamingSound::OpenAcmStream()
{
    // No handle check.
    if (m_DataPtr == nullptr)
        return false;
    WAVEFORMATEX* src = m_FmtBlob;
    WAVEFORMATEX* dst = &m_PcmFormat;
    dst->wFormatTag = WAVE_FORMAT_PCM;
    if (acmFormatSuggest(g_FraunhoferDriver, src, dst, sizeof(WAVEFORMATEX),
                         ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
        return false;
    if (acmStreamOpen(&m_AcmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
        return false;
    memset(&m_AcmHeader, 0, sizeof(m_AcmHeader));
    m_AcmHeader.cbStruct = sizeof(m_AcmHeader);
    const unsigned long avg = m_FmtBlob->nAvgBytesPerSec;
    // Low dword of the int64 truncation.
    const double scaled = (double)(unsigned long long)avg *
                          (double)m_BufferSeconds;
    const unsigned long srcGuess = (unsigned long)(long long)scaled;
    m_AcmHeader.cbSrcLength = srcGuess;
    if (acmStreamSize(m_AcmStream, srcGuess, &m_AcmHeader.cbDstLength,
                      ACM_STREAMSIZEF_SOURCE) != 0)
        return false;
    if (acmStreamSize(m_AcmStream, m_AcmHeader.cbDstLength, &m_AcmHeader.cbSrcLength,
                      ACM_STREAMSIZEF_DESTINATION) != 0)
        return false;
    DWORD block = 0;
    const unsigned short srcAlign = m_FmtBlob->nBlockAlign;
    if (acmStreamSize(m_AcmStream, srcAlign, &block, ACM_STREAMSIZEF_SOURCE) != 0)
        block = DEFAULT_PCM_BLOCK_BYTES;
    m_PcmBlockBytes = block;
    m_DecodeCap = block * DECODE_HEAP_BLOCKS;
    m_DecodeHeap = static_cast<unsigned char*>(malloc(m_DecodeCap));
    m_DecodeRead = 0;
    m_DecodeFilled = 0;
    DWORD sourceBytes = 0;
    if (acmStreamSize(m_AcmStream, m_PcmBlockBytes, &sourceBytes, ACM_STREAMSIZEF_DESTINATION) == 0)
        m_SourceBlockBytes = sourceBytes;
    else
        m_SourceBlockBytes = srcAlign;
    return true;
}

// Keep the WAV mapped for playback. The gain argument sets the buffer length in seconds.
// Retail: 0x06ef1560
bool StreamingSound::LoadWav(IDirectSound* directSound, float gain)
{
    // The scan ends at fmt, fact and data, so a later trim chunk is ignored.
    if (m_BufferReady != 0 || m_State != STREAM_IDLE)
        return false;
    if (directSound == nullptr)
        return false;
    // Less or equal fails; greater and NaN go on.
    m_BufferSeconds = gain;
    if (gain < 0.0f || gain == 0.0f)
        return false;
    if (m_FileSystem == nullptr)
        return false;

    OpenNestedWavFile();
    if (MapFileView() == 0)
        return false;

    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(PeekMapped(m_ReadCursor, sizeof(RIFFLIST)));
    if (riff == nullptr)
        return false;
    m_ReadCursor += sizeof(RIFFLIST);
    if (riff->fcc != mmioFOURCC('R', 'I', 'F', 'F'))
        return false;
    if (riff->fccListType != mmioFOURCC('W', 'A', 'V', 'E'))
        return false;

    RIFFCHUNK* fmtHdr = nullptr;
    RIFFCHUNK* dataHdr = nullptr;
    const RiffDwordChunk* factHdr = nullptr;
    const RiffDwordChunk* trimHdr = nullptr;
    for (;;)
    {
        RIFFCHUNK* chunk = reinterpret_cast<RIFFCHUNK*>(PeekMapped(m_ReadCursor, sizeof(RIFFCHUNK)));
        if (chunk == nullptr)
            break;
        m_ReadCursor += sizeof(RIFFCHUNK);
        const unsigned long id = chunk->fcc;
        const unsigned long size = chunk->cb;
        if (id == mmioFOURCC('t', 'r', 'i', 'm'))
            trimHdr = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == mmioFOURCC('f', 'm', 't', ' '))
            fmtHdr = chunk;
        else if (id == mmioFOURCC('d', 'a', 't', 'a'))
            dataHdr = chunk;
        else if (id == mmioFOURCC('f', 'a', 'c', 't'))
            factHdr = reinterpret_cast<const RiffDwordChunk*>(chunk);
        // Signed clamp to [0, mapped size].
        long next = (long)(m_ReadCursor + size);
        if (next < 0)
            next = 0;
        if (next > (long)m_MappedSize)
            next = (long)m_MappedSize;
        m_ReadCursor = (unsigned long)next;
        if (fmtHdr != nullptr && factHdr != nullptr && dataHdr != nullptr)
            break;
    }
    if (fmtHdr == nullptr || dataHdr == nullptr)
        return false;

    if (factHdr != nullptr && factHdr->Header.cb >= sizeof(factHdr->Value))
        m_FactSamples = factHdr->Value;
    else
        m_FactSamples = NO_FACT_SAMPLES;

    m_FmtBlob = reinterpret_cast<WAVEFORMATEX*>(fmtHdr + 1);
    const unsigned short tag = m_FmtBlob->wFormatTag;
    const unsigned long fmtSize = fmtHdr->cb;
    if (tag == WAVE_FORMAT_PCM)
    {
        if (fmtSize < sizeof(PCMWAVEFORMAT))
            return false;
    }
    else if (fmtSize < sizeof(WAVEFORMATEX))
        return false;

    if (trimHdr != nullptr && trimHdr->Header.cb == sizeof(trimHdr->Value))
        m_TrimSamples = trimHdr->Value;
    else
        m_TrimSamples = 0;

    m_DataPtr = reinterpret_cast<unsigned char*>(dataHdr + 1);
    m_DataSize = dataHdr->cb;
    const unsigned short blockAlign = m_FmtBlob->nBlockAlign;
    const unsigned long avg = m_FmtBlob->nAvgBytesPerSec;
    m_AlignedSize = AlignUp(avg, blockAlign);

    unsigned long requestBytes = 0;
    char msg[0x2000];
    if (tag == WAVE_FORMAT_PCM)
    {
        // Low dword of the int64 truncation.
        CopyBytes(&m_PcmFormat, m_FmtBlob, sizeof(WAVEFORMATEX));
        m_BytesPerSec = m_PcmFormat.nAvgBytesPerSec;
        const double scaled = (double)(unsigned long long)m_PcmFormat.nAvgBytesPerSec *
                              (double)m_BufferSeconds;
        requestBytes = (unsigned long)(long long)scaled;
    }
    else
    {
        if (!OpenAcmStream())
        {
            const char* name = TextOrEmpty(m_Path);
            Fdump(FDUMP_ERROR, __FILE__, __LINE__,
                  FormatFdumpText(msg,
                                        "StreamingSound: Error initializing ACM for WAV file  '%s'\n",
                                        name));
            return false;
        }
        m_BytesPerSec = m_PcmFormat.nAvgBytesPerSec;
        requestBytes = m_AcmHeader.cbDstLength;
    }

    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }

    DSBUFFERDESC desc = {};
    desc.dwSize = sizeof(DSBUFFERDESC1);
    desc.dwFlags =
        DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | s_ExtraBufferFlags;
    desc.dwBufferBytes = requestBytes;
    desc.lpwfxFormat = &m_PcmFormat;
    const HRESULT createHr = directSound->CreateSoundBuffer(&desc, &m_Buffer, nullptr);
    if (createHr < 0)
    {
        const char* name = TextOrEmpty(m_Path);
        Fdump(FDUMP_ERROR, __FILE__, __LINE__,
              FormatFdumpText(msg, "StreamingSound: '%s': createsoundbuffer failed, error=#%08X",
                                    name, (unsigned int)createHr));
        return false;
    }
    // No buffer checks.
    m_Buffer->GetFormat(&m_PcmFormat, sizeof(WAVEFORMATEX), nullptr);
    m_BufferBytes = desc.dwBufferBytes;
    m_WriteCursor = 0;
    m_EmittedPcm = 0;
    m_DecodeRead = 0;
    m_DecodeFilled = 0;
    ApplyBufferVolume();
    m_Buffer->SetPan(m_Pan);
    m_State = STREAM_READY;
    m_BufferReady = 1;
    return true;
}
