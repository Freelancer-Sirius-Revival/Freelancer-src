// Declarations private to SoundStreamer.dll: the streaming sound handle, the streamer object and
// its factory, stream states and the DirectSound identifiers it uses.
//
// The ABI that other modules see is src/include/SoundStreamer/SoundStreamer.h; the implementation is in
// SoundStreamer.cpp and StreamingSound.cpp.
//
// Retail: SoundStreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"
#include "ReadFile/ReadFile.h"
#include "SoundStreamer/SoundStreamer.h"
#include "SoundManager/AcmMp3Driver.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <msacm.h>
#include <aviriff.h>
#include <stddef.h>

#include <string>

static const unsigned long AGG_DESC_SIZE = sizeof(AggregatedComponentDesc);

static const char COMPONENT_NAME[] = "SoundStreamer";

static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};

// Defined in SoundStreamer.cpp, used by both files.
extern HACMDRIVER g_FraunhoferDriver;
void Fdump(unsigned int flags, const char* file, int line, const char* message);

class CSoundStreamer;

class CStreamerInner final : public IDAComponent
{
public:
    CStreamerInner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void Init(CSoundStreamer* self)
    {
        m_RefCount = 1;
        m_Self = self;
    }

private:
    unsigned long m_RefCount;
    CSoundStreamer* m_Self;
};

// QueryInterface, AddRef and Release are CDacomComponentFactory's.
class CSoundStreamerFactory final : public CDacomComponentFactory
{
public:
    CSoundStreamerFactory();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

// StreamingSound::m_State.
enum StreamState
{
    STREAM_IDLE = 0,     // no buffer yet / failed to start / closed
    STREAM_READY = 1,    // buffer created (LoadWav), not started
    STREAM_PRIMING = 2,  // play requested: pre-filling until the threshold is buffered
    STREAM_PLAYING = 3,  // DirectSound buffer playing
    STREAM_DRAINING = 6, // decoder exhausted: playing out the silence-padded tail
    STREAM_ENDED = 8,    // drained, or the buffer went missing
    STREAM_STOPPED = 9,  // StreamingSound::Stop
};

// CSoundStreamer::m_ThreadFlags.
enum StreamerThreadFlag
{
    STREAMER_THREAD_STARTED = 0x01, // PumpStreams entered
    STREAMER_THREAD_EXITED = 0x02,  // PumpStreams returned
    STREAMER_THREAD_STOP = 0x80,    // stop request from the destructor
};

// The heap handle of one stream that IStreamer2 hands out: file, ACM decoder and DirectSound
// buffer.
struct StreamingSound
{
    StreamingSound(const char* path, IDAComponent* fileSystem);
    ~StreamingSound();
    StreamingSound(const StreamingSound&) = delete;
    StreamingSound& operator=(const StreamingSound&) = delete;

    unsigned long GetState() const { return m_State; }
    void SetLoop(bool value) { m_Loop = value; }
    unsigned short GetPcmBlock() const { return m_PcmFormat.nBlockAlign; }
    unsigned long GetBytesPerSec() const { return m_BytesPerSec; }

private:
    std::string m_Path;
    IDAComponent* m_FileSystem;
    unsigned long m_FileHandle = NO_FILE_HANDLE;
    unsigned long m_MapHandle = NO_FILE_HANDLE;
    unsigned char* m_MappedView = nullptr;
    unsigned long m_MappedSize = 0;
    unsigned long m_ReadCursor = 0;
    HACMSTREAM m_AcmStream = nullptr;
    ACMSTREAMHEADER m_AcmHeader = {};
    unsigned long m_State = STREAM_IDLE;
    bool m_Loop = false;
    bool m_WantPlay = false;
    long m_Volume = 0;
    long m_Pan = 0;
    unsigned long m_FactSamples;
    unsigned long m_SourceBlockBytes = 0;  // source bytes per conversion block
    unsigned long m_PcmBlockBytes = 0;     // PCM bytes for one source block
    unsigned char* m_DataPtr = nullptr;
    unsigned long m_DataSize = 0;
    unsigned long m_DataCursor = 0;
    unsigned char* m_DecodeHeap = nullptr;
    unsigned long m_DecodeCap = 0;
    unsigned long m_DecodeRead = 0;
    unsigned long m_DecodeFilled = 0;
    IDirectSoundBuffer* m_Buffer = nullptr;
    unsigned long m_BufferBytes = 0;
    unsigned long m_WriteCursor = 0;
    float m_BufferSeconds = 0.0f;          // seconds of PCM requested by LoadWav
    unsigned long m_EmittedPcm = 0;
    unsigned long m_TrimSamples = 0;
    long m_EncoderDelayBytes;
    WAVEFORMATEX* m_FmtBlob = nullptr;     // the 'fmt ' chunk's payload in the mapped file
    // The format the DirectSound buffer plays: the file's PCM format, or the one the ACM
    // decoder suggests
    WAVEFORMATEX m_PcmFormat = {};
    unsigned long m_AlignedSize = 0;
    unsigned long m_BytesPerSec = 0;
    unsigned long m_DrainStartCursor = 0;  // play cursor at EOF
    unsigned long m_DrainEndCursor = 0;    // write cursor at EOF, or DRAIN_END_NOT_ARMED
    unsigned long m_SilenceBytes = 0;      // silence still to write (SilenceLocked)
    void* m_LockPtr1 = nullptr;
    unsigned long m_LockBytes1 = 0;
    void* m_LockPtr2 = nullptr;
    unsigned long m_LockBytes2 = 0;

public:
    // Defined in StreamingSound.cpp.
    bool LoadWav(IDirectSound* directSound, float gain);
    bool OpenAcmStream();
    void Stop();
    void Start();
    void SetVolume(long value);
    void ApplyBufferVolume();
    static long FocusOffset;
    void SetPan(long value);
    long QueryBufferVolume();
    long QueryBufferPan();
    unsigned char* PeekMapped(unsigned long offset, unsigned long size);
    bool MapFileView();
    unsigned long GetPlayCursor();
    unsigned long GetBufferedBytes();
    unsigned long ComputeLockFree(unsigned long* lock1, unsigned long* lock2);
    bool LockBufferRegion(unsigned long want);
    unsigned long TrimEncoderDelay(unsigned char* dest, unsigned long count);
    unsigned long UnlockAdvance(unsigned long used1, unsigned long used2);
    void PrepareAcmSource(unsigned long want);
    bool AcmConvertBlock(void* dest, unsigned long destBytes);
    void ReopenAcmStream();
    void SilenceLocked();
    void AdvanceSourceOrDrain(unsigned long used);
    unsigned long FillPcmLocked(unsigned long want);
    void FillAcmBlock(unsigned long want);
    void Fill(unsigned long want);
    void PrefillAndPlay();
    bool Pump();
    // Helpers of the members named.
    unsigned long PcmFrameBytes();          // used by TrimEncoderDelay and AcmConvertBlock
    bool DecodeHeapExhausted();             // used by AdvanceSourceOrDrain and Pump
    void OpenNestedWavFile();               // used by LoadWav
    unsigned long CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2); // twice in FillAcmBlock
};

// The streamer: IStreamer2 and the aggregate facet; owns the worker thread and the active and
// pending stream lists.
class CSoundStreamer final : public IStreamer2, public IAggregateComponent
{
public:
    CSoundStreamer();
    ~CSoundStreamer();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    int DACOM_API InitializeDevice(StreamerInitDesc* desc) override;
    void* DACOM_API CreateStream(const char* path, IDAComponent* fileSystem,
                                 unsigned long flags) override;
    Genresult DACOM_API DestroyStream(void* handle) override;
    Genresult DACOM_API StopStream(void* handle) override;
    Genresult DACOM_API StartStream(void* handle) override;
    Genresult DACOM_API SetVolume(void* handle, long volume) override;
    Genresult DACOM_API GetVolume(void* handle, long* out) override;
    unsigned long DACOM_API QueryStatus(void* handle) override;
    Genresult DACOM_API SetPan(void* handle, long pan) override;
    Genresult DACOM_API GetPan(void* handle, long* out) override;

    Genresult DACOM_API Initialize() override;

    void BindOuter(AggregatedComponentDesc* desc);
    void ShutdownDevice();
    unsigned long PumpStreams();
    void MovePendingActive();
    void SetFocusOffset(long offset);
    bool OpenOwnDirectSound();

private:
    void FillActiveStreams();

    IDirectSound* m_DirectSound;
    HWND m_Window;
    // The original has StreamerInitDesc::Extra here and a dword that Initialize zeroes; nothing
    // reads them.
    float m_Gain;
    // The original has a byte here for its own CoInitialize, which it never sets.
    CRITICAL_SECTION m_Lock;
    // The original has a vector allocator dword before each of the two lists.
    StreamingSound** m_ActiveBegin;
    StreamingSound** m_ActiveEnd;
    StreamingSound** m_ActiveCap;
    StreamingSound** m_PendingBegin;
    StreamingSound** m_PendingEnd;
    StreamingSound** m_PendingCap;
    // The original has two dwords here that the constructor zeroes.
    HANDLE m_WorkerThread;
    unsigned long m_ThreadFlags;    // StreamerThreadFlag bits
    HANDLE m_WakeEvent;
    IDAComponent* m_Controlling;
    CStreamerInner m_Inner;
    DWORD m_DeviceComThread = 0;
    void CloseDeviceCom();
};

static_assert(sizeof(ACMSTREAMHEADER) == 0x54, "ACMSTREAMHEADER is 0x54");
// The 'fmt ' chunk's first 0x12 bytes are copied into StreamingSound::m_PcmFormat.
static_assert(sizeof(WAVEFORMATEX) == 0x12, "WAVEFORMATEX is the 0x12-byte 'fmt ' payload");
