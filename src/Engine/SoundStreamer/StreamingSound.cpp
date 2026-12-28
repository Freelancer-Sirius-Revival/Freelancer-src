// StreamingSound: plays one WAV file, whose data can be MP3. It decodes the file part by part into
// a DirectSound buffer that is used as a ring.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\NewStream.cpp.

#include "SoundStreamerInternal.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"

#include <climits>
#include <cstring>
#include <mmsystem.h>

// Constants local to this file.
namespace
{
    // There is no 'fact' chunk: the length is not limited.
    constexpr unsigned long NO_FACT_SAMPLES = 0xFFFFFFFF;

    // The delay is calculated at the next conversion from the start of the data.
    constexpr long ENCODER_DELAY_UNSET = -1;

    // The end is not known yet, because the decode heap still holds PCM.
    constexpr unsigned long DRAIN_END_NOT_ARMED = 0xFFFFFFFF;

    constexpr unsigned long UNLIMITED_BYTES = 0xFFFFFFFF;

    // Silence after the end of the sound: a quarter of a second.
    constexpr unsigned long TAIL_SILENCE_DIVISOR = 4;

    // At most this much sound is requested at once, and this much must be buffered before the
    // start.
    constexpr float PREFILL_MAX_SECONDS = 1.0f;
    constexpr float START_BUFFERED_SECONDS = 0.25f;

    // Used when acmStreamSize fails.
    constexpr DWORD DEFAULT_PCM_BLOCK_BYTES = 0x1000;

    // In PCM blocks.
    constexpr unsigned long DECODE_HEAP_BLOCKS = 3;
} // namespace

// Helpers local to this file.
namespace
{
    void CopyBytes(void* dest, const void* src, unsigned long count)
    {
        memcpy(dest, src, count);
    }

    void ZeroBytes(void* dest, unsigned long count)
    {
        if (count == 0)
            return;
        memset(dest, 0, count);
    }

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

    unsigned long s_ExtraBufferFlags = 0;
} // namespace

void __cdecl SoundStreamerSetGlobalFocus(bool globalFocus)
{
    s_ExtraBufferFlags = globalFocus ? DSBCAPS_GLOBALFOCUS : 0;
}

// Pump starts the buffer when it holds enough sound.
// Retail: 0x06ef1d10
void StreamingSound::Start()
{
    m_WantPlay = true;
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

// Retail: 0x06ef1d50
void StreamingSound::SetVolume(long value)
{
    m_Volume = value;
    ApplyBufferVolume();
}

// Retail: 0x06ef1da0
void StreamingSound::SetPan(long value)
{
    m_Pan = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetPan(value);
}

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

// Holds a reference to fileSystem.
// Retail: 0x06ef1200
StreamingSound::StreamingSound(const char* path, IDAComponent* fileSystem)
    : m_Path(path), m_FileSystem(fileSystem), m_FactSamples(NO_FACT_SAMPLES),
      m_EncoderDelayBytes(ENCODER_DELAY_UNSET)
{
    if (m_FileSystem != nullptr)
        m_FileSystem->AddRef();
}

unsigned long StreamingSound::PcmFrameBytes()
{
    const unsigned long bits = (unsigned long)m_PcmFormat.wBitsPerSample;
    const unsigned long channels = (unsigned long)m_PcmFormat.nChannels;
    const long product = (long)(bits * channels);
    return (unsigned long)(product / CHAR_BIT);
}

bool StreamingSound::DecodeHeapExhausted()
{
    if (m_DecodeHeap == nullptr)
        return true;
    if (m_DecodeRead < m_DecodeFilled)
        return false;
    return true;
}

// Retail: 0x06ef28c0
unsigned char* StreamingSound::PeekMapped(unsigned long offset, unsigned long size)
{
    if (m_MapHandle == NO_FILE_HANDLE)
        return nullptr;
    if (offset + size > m_MappedSize)
        return nullptr;
    return m_MappedView + offset;
}

// Retail: 0x06ef2850
bool StreamingSound::MapFileView()
{
    if (m_FileSystem == nullptr)
        return false;
    IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
    const unsigned long map =
        (unsigned long)fs->CreateMapping(m_FileHandle, 0, PAGE_READONLY, 0, 0, 0);
    m_MapHandle = map;
    if (map == NO_FILE_HANDLE)
        return false;
    m_MappedView = static_cast<unsigned char*>(fs->MapFileView(map, FILE_MAP_READ, 0, 0, 0));
    m_MappedSize = fs->GetSize(m_FileHandle, 0);
    return m_MappedView != nullptr;
}

// Without a path, fileSystem itself is the file (handle 0).
void StreamingSound::OpenNestedWavFile()
{
    if (m_Path.empty())
    {
        m_FileHandle = 0;
        return;
    }
    FileSystemDesc desc;
    desc.Init(m_Path.c_str(), "FileSystem");
    m_FileHandle = static_cast<IFileSystem*>(m_FileSystem)
                             ->OpenByDesc(&desc);
}

// Retail: 0x06ef1040
unsigned long StreamingSound::GetPlayCursor() const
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
unsigned long StreamingSound::GetBufferedBytes() const
{
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write >= play)
        return write - play;
    return (m_BufferBytes - play) + write;
}

// Returns the free bytes: lock1 from the write position on, lock2 at the start of the buffer. Equal
// positions mean that the buffer is empty.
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
bool StreamingSound::LockBufferRegion(unsigned long want)
{
    // Without success the lock pointers are null, but the byte counts keep their old values.
    if (m_WriteCursor >= m_BufferBytes)
        m_WriteCursor = 0;
    if (want != 0)
    {
        const HRESULT hr = m_Buffer->Lock(m_WriteCursor, want, &m_LockPtr1,
                                                &m_LockBytes1, &m_LockPtr2,
                                                &m_LockBytes2, 0);
        if (hr >= 0)
            return true;
    }
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    return false;
}

// Cuts the encoder delay from the start of the sound and ends it at the length in the 'fact'
// chunk. At that length the rest of the source counts as used.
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
            if (m_Loop)
                ReopenAcmStream();
            m_DecodeRead = 0;
            m_DecodeFilled = 0;
            m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
        }
    }
    m_EmittedPcm += count;
    return count;
}

// Returns the number of bytes written, without the encoder delay.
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

// Continues from the start of the data at its end.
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

// At the end of the data the last source block is left for a conversion of its own.
// Retail: 0x06ef2190
bool StreamingSound::AcmConvertBlock(void* dest, unsigned long destBytes)
{
    m_AcmHeader.cbSrcLengthUsed = 0;
    m_AcmHeader.cbDstLengthUsed = 0;
    if (m_AcmStream == nullptr)
        return false;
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
        return false;
    WAVEFORMATEX const* fmt = m_FmtBlob;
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
        return true;
    return false;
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

// Writes the silence once there is room for it. It does not count as sound.
// Retail: 0x06ef1ee0
void StreamingSound::SilenceLocked()
{
    if (m_SilenceBytes == 0)
        return;
    const unsigned long buffered = GetBufferedBytes();
    if (m_BufferBytes - buffered < m_SilenceBytes)
        return;
    if (!LockBufferRegion(m_SilenceBytes))
    {
        m_SilenceBytes = 0;
        return;
    }
    ZeroBytes(m_LockPtr1, m_LockBytes1);
    ZeroBytes(m_LockPtr2, m_LockBytes2);
    m_Buffer->Unlock(m_LockPtr1, m_LockBytes1, m_LockPtr2,
                           m_LockBytes2);
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    m_SilenceBytes = 0;
}

// At the end of the data the decoded PCM is played first; then the stream starts again or drains.
// Retail: 0x06ef2090
void StreamingSound::AdvanceSourceOrDrain(unsigned long used)
{
    m_DataCursor += used;
    if (m_DataCursor < m_DataSize)
        return;
    if (m_Loop)
    {
        ReopenAcmStream();
        if (!DecodeHeapExhausted())
            return;
        m_EncoderDelayBytes = ENCODER_DELAY_UNSET;
        m_DataCursor = 0;
        m_EmittedPcm = 0;
        return;
    }
    if (!DecodeHeapExhausted())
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

// Returns in m_LockBytes1 and m_LockBytes2 how much was copied.
unsigned long StreamingSound::CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2)
{
    unsigned long copied1 = 0;
    unsigned long copied2 = 0;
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
        avail = m_DecodeFilled - m_DecodeRead;
        take = lock2;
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
        if (!LockBufferRegion(take))
            return copied;
        unsigned char const* src = m_DataPtr + m_DataCursor;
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

// Plays the PCM left in the decode heap first, then converts more.
// Retail: 0x06ef24f0
void StreamingSound::FillAcmBlock(unsigned long want)
{
    if (m_DecodeHeap != nullptr && m_DecodeRead < m_DecodeFilled)
    {
        if (!LockBufferRegion(want))
            return;
        CopyHeapIntoLocks(m_LockBytes1, m_LockBytes2);
        // Without the encoder delay that UnlockAdvance cut.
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
    if (!LockBufferRegion(want))
        return;
    // When the lock is smaller than the decode heap, the sound is converted into the heap and
    // copied.
    unsigned char ok = 1;
    if (m_LockBytes1 < m_DecodeCap)
    {
        if (!AcmConvertBlock(m_DecodeHeap, m_DecodeCap))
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
        if (!AcmConvertBlock(m_LockPtr1, m_LockBytes1))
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

// Waits until a whole decoded block fits.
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
    m_WantPlay = false;
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        if (m_Buffer != nullptr)
            m_Buffer->Stop();
        m_State = STREAM_STOPPED;
    }
}

// Requests up to one second of sound and starts the buffer when a quarter second is in it.
// Retail: 0x06ef19d0
void StreamingSound::PrefillAndPlay()
{
    m_State = STREAM_PRIMING;
    m_WantPlay = true;
    float thresh = m_BufferSeconds;
    if (thresh > (double)PREFILL_MAX_SECONDS)
        thresh = PREFILL_MAX_SECONDS;
    unsigned long buffered = GetBufferedBytes();
    const float byteRate = (float)(unsigned long long)m_BytesPerSec;
    const double seconds =
        (double)(unsigned long long)buffered / (double)byteRate;
    if (seconds < (double)thresh)
    {
        const unsigned long block = m_PcmFormat.nBlockAlign;
        unsigned long want = 0;
        if (block != 0)
        {
            const unsigned long raw = (unsigned long)(
                (long long)((double)byteRate * (double)thresh));
            want = ((raw + block - 1) / block) * block;
        }
        Fill(want);
        float waitThresh = m_BufferSeconds;
        if (waitThresh > (double)START_BUFFERED_SECONDS)
            waitThresh = START_BUFFERED_SECONDS;
        buffered = GetBufferedBytes();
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

// Starts a stream that waits for enough sound and ends a stream that is drained. False when it does
// not play.
// Retail: 0x06ef1b70
bool StreamingSound::Pump()
{
    if (m_State == STREAM_PRIMING)
    {
        if (m_WantPlay)
            PrefillAndPlay();
    }
    else if (m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_WantPlay = false;
    else if (m_State == STREAM_DRAINING)
    {
        if (m_Buffer == nullptr)
        {
            Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: missing buffer?");
            m_State = STREAM_ENDED;
            return false;
        }
        if (m_DrainEndCursor == DRAIN_END_NOT_ARMED && DecodeHeapExhausted())
            m_DrainEndCursor = m_WriteCursor;
        DWORD play = 0;
        const HRESULT hr = m_Buffer->GetCurrentPosition(&play, nullptr);
        bool inside = false;
        if (hr >= 0)
        {
            const unsigned long startMark = m_DrainStartCursor;
            const unsigned long endMark = m_DrainEndCursor;
            if (startMark > endMark)
            {
                if (play < endMark || play >= startMark)
                    inside = true;
            }
            else if (play >= startMark && play < endMark)
                inside = true;
        }
        else
            Fdump(FDUMP_ERROR, __FILE__, __LINE__, "StreamingSound: failed to get play position");
        if (inside)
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
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        ApplyBufferVolume();
        m_Buffer->SetPan(m_Pan);
        return true;
    }
    return false;
}

// Retail: 0x06ef1120
StreamingSound::~StreamingSound()
{
    if (m_Buffer != nullptr)
    {
        m_Buffer->Stop();
        m_Buffer->Release();
    }
    if (m_FileSystem != nullptr)
    {
        IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
        if (m_MapHandle != NO_FILE_HANDLE)
            fs->CloseFile(m_MapHandle);
        if (m_FileHandle != NO_FILE_HANDLE)
            fs->CloseFile(m_FileHandle);
        m_FileSystem->Release();
    }
    free(m_DecodeHeap);
    if (m_AcmStream != nullptr)
        acmStreamClose(m_AcmStream, 0);
}

// Retail: 0x06ef13d0
bool StreamingSound::OpenAcmStream()
{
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

// The chunks of a WAV file. Fact and Trim can be null. The sizes count only the bytes that the file
// really has.
struct WavChunks
{
    RIFFCHUNK* Format = nullptr;
    RIFFCHUNK* Data = nullptr;
    const RiffDwordChunk* Fact = nullptr;
    const RiffDwordChunk* Trim = nullptr;
    unsigned long FormatSize = 0;
    unsigned long DataSize = 0;
};

// The scan ends at fmt, fact and data, so a later trim chunk is ignored. false for another file
// type and without a fmt or data chunk.
bool StreamingSound::FindWavChunks(WavChunks& out)
{
    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(PeekMapped(m_ReadCursor, sizeof(RIFFLIST)));
    if (riff == nullptr)
        return false;
    m_ReadCursor += sizeof(RIFFLIST);
    if (riff->fcc != mmioFOURCC('R', 'I', 'F', 'F'))
        return false;
    if (riff->fccListType != mmioFOURCC('W', 'A', 'V', 'E'))
        return false;

    for (;;)
    {
        RIFFCHUNK* chunk = reinterpret_cast<RIFFCHUNK*>(PeekMapped(m_ReadCursor, sizeof(RIFFCHUNK)));
        if (chunk == nullptr)
            break;
        m_ReadCursor += sizeof(RIFFCHUNK);
        const unsigned long id = chunk->fcc;
        const unsigned long size = RiffChunkBytesInFile(chunk, m_ReadCursor, m_MappedSize);
        const RiffDwordChunk* const dwordChunk =
            size >= sizeof(DWORD) ? reinterpret_cast<const RiffDwordChunk*>(chunk) : nullptr;
        if (id == mmioFOURCC('t', 'r', 'i', 'm'))
            out.Trim = dwordChunk;
        else if (id == mmioFOURCC('f', 'm', 't', ' '))
        {
            out.Format = chunk;
            out.FormatSize = size;
        }
        else if (id == mmioFOURCC('d', 'a', 't', 'a'))
        {
            out.Data = chunk;
            out.DataSize = size;
        }
        else if (id == mmioFOURCC('f', 'a', 'c', 't'))
            out.Fact = dwordChunk;
        m_ReadCursor = NextRiffChunk(m_MappedView, m_ReadCursor + size, size, m_MappedSize);
        if (out.Format != nullptr && out.Fact != nullptr && out.Data != nullptr)
            break;
    }
    return out.Format != nullptr && out.Data != nullptr;
}

// Takes the format and the data from the mapped file. false for an incomplete format and for a cut
// file without a whole block of data.
bool StreamingSound::SetSource(const WavChunks& chunks)
{
    if (chunks.FormatSize < sizeof(WAVEFORMAT))
        return false;

    if (chunks.Fact != nullptr && chunks.Fact->Header.cb >= sizeof(chunks.Fact->Value))
        m_FactSamples = chunks.Fact->Value;
    else
        m_FactSamples = NO_FACT_SAMPLES;

    m_FmtBlob = reinterpret_cast<WAVEFORMATEX*>(chunks.Format + 1);
    const unsigned short tag = m_FmtBlob->wFormatTag;
    if (tag == WAVE_FORMAT_PCM)
    {
        if (chunks.FormatSize < sizeof(PCMWAVEFORMAT))
            return false;
    }
    else if (chunks.FormatSize < sizeof(WAVEFORMATEX))
        return false;
    const unsigned long formatOffset =
        (unsigned long)(reinterpret_cast<unsigned char*>(m_FmtBlob) - m_MappedView);
    if (!IsWaveFormatInFile(m_FmtBlob, m_MappedSize - formatOffset))
        return false;

    if (chunks.Trim != nullptr && chunks.Trim->Header.cb == sizeof(chunks.Trim->Value))
        m_TrimSamples = chunks.Trim->Value;
    else
        m_TrimSamples = 0;

    m_DataPtr = reinterpret_cast<unsigned char*>(chunks.Data + 1);
    m_DataSize = chunks.DataSize;
    const unsigned short blockAlign = m_FmtBlob->nBlockAlign;
    m_AlignedSize = AlignUp(m_FmtBlob->nAvgBytesPerSec, blockAlign);

    if (chunks.DataSize < chunks.Data->cb)
    {
        char msg[FDUMP_TEXT_SIZE];
        char path[MAX_PATH] = {};
        static_cast<IFileSystem*>(m_FileSystem)->GetFileSysPath(path, sizeof(path) - 1);
        Fdump(FDUMP_WARNING, __FILE__, __LINE__,
              FormatFdumpText(msg, "StreamingSound: '%s%s' ends before the end of its data chunk\n",
                              path, m_Path.c_str()));
        if (blockAlign != 0)
            m_DataSize = AlignDown(chunks.DataSize, blockAlign);
        if (m_DataSize == 0)
            return false;
    }
    return true;
}

bool StreamingSound::CreateBuffer(IDirectSound* directSound, unsigned long bytes)
{
    DSBUFFERDESC desc = {};
    desc.dwSize = sizeof(DSBUFFERDESC1);
    desc.dwFlags =
        DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | s_ExtraBufferFlags;
    desc.dwBufferBytes = bytes;
    desc.lpwfxFormat = &m_PcmFormat;
    const HRESULT createHr = directSound->CreateSoundBuffer(&desc, &m_Buffer, nullptr);
    if (createHr < 0)
    {
        char msg[FDUMP_TEXT_SIZE];
        Fdump(FDUMP_ERROR, __FILE__, __LINE__,
              FormatFdumpText(msg, "StreamingSound: '%s': createsoundbuffer failed, error=#%08X",
                                    m_Path.c_str(), (unsigned int)createHr));
        return false;
    }
    // No buffer checks.
    m_Buffer->GetFormat(&m_PcmFormat, sizeof(WAVEFORMATEX), nullptr);
    m_BufferBytes = desc.dwBufferBytes;
    return true;
}

// gain is the length of the buffer in seconds.
// Retail: 0x06ef1560
bool StreamingSound::LoadWav(IDirectSound* directSound, float gain)
{
    if (directSound == nullptr)
        return false;
    // Less or equal fails; greater and NaN go on.
    m_BufferSeconds = gain;
    if (gain < 0.0f || gain == 0.0f)
        return false;
    if (m_FileSystem == nullptr)
        return false;

    OpenNestedWavFile();
    if (!MapFileView())
        return false;

    WavChunks chunks;
    if (!FindWavChunks(chunks) || !SetSource(chunks))
        return false;

    unsigned long requestBytes = 0;
    if (m_FmtBlob->wFormatTag == WAVE_FORMAT_PCM)
    {
        // Low dword of the int64 truncation.
        CopyBytes(&m_PcmFormat, m_FmtBlob, sizeof(PCMWAVEFORMAT));
        const double scaled = (double)(unsigned long long)m_PcmFormat.nAvgBytesPerSec *
                              (double)m_BufferSeconds;
        requestBytes = (unsigned long)(long long)scaled;
    }
    else
    {
        if (!OpenAcmStream())
        {
            char msg[FDUMP_TEXT_SIZE];
            Fdump(FDUMP_ERROR, __FILE__, __LINE__,
                  FormatFdumpText(msg,
                                        "StreamingSound: Error initializing ACM for WAV file  '%s'\n",
                                        m_Path.c_str()));
            return false;
        }
        requestBytes = m_AcmHeader.cbDstLength;
    }
    m_BytesPerSec = m_PcmFormat.nAvgBytesPerSec;

    if (!CreateBuffer(directSound, requestBytes))
        return false;
    m_WriteCursor = 0;
    m_EmittedPcm = 0;
    m_DecodeRead = 0;
    m_DecodeFilled = 0;
    ApplyBufferVolume();
    m_Buffer->SetPan(m_Pan);
    m_State = STREAM_READY;
    return true;
}
