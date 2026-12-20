// The streaming sound component: plays music and voice-over from WAV and MP3 files through ACM
// decoding into a DirectSound buffer that a worker thread keeps filled.
//
// CSoundStreamer implements IStreamer2: the factory, the inner unknown, device start-up and the
// worker thread that pumps the streams; each stream is a StreamingSound (StreamingSound.cpp). If
// no DirectSound object is passed to InitializeDevice the streamer creates its own. The classes
// are in SoundStreamerInternal.h, the ABI in src/include/SoundStreamer/SoundStreamer.h.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\SoundStreamer.cpp.

#include "SoundStreamerInternal.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "ReadFile/ReadFile.h"

#include <cstring>
#include <mmsystem.h>
#include <new>
#include <stddef.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "msacm32.lib")

// Constants local to this file.
namespace
{
    // The first allocation of a stream list, in entries; a full list doubles.
    constexpr size_t STREAM_LIST_FIRST_CAPACITY = 4;

    // The worker thread's stack size.
    constexpr SIZE_T WORKER_STACK_BYTES = 0x1000;

    // InitializeDevice polls for the worker's start this often and this many times (5 seconds).
    constexpr DWORD WORKER_START_POLL_MS = 10;
    constexpr int WORKER_START_POLLS = 500;

    // ShutdownDevice waits this long for the worker to exit.
    constexpr DWORD WORKER_EXIT_TIMEOUT_MS = 2000;

    // The worker's pass period, in milliseconds and in seconds.
    constexpr DWORD PUMP_PERIOD_MS = 40;
    constexpr float PUMP_PERIOD_SECONDS = 0.04f;

    // A stream with less than this many pump periods of PCM buffered is refilled.
    constexpr float LOW_BUFFER_PERIODS = 3.0f;

    // The extra fill of a pass goes to the least buffered stream below this many seconds.
    constexpr float EXTRA_FILL_MAX_BUFFERED_SECONDS = 60.0f;

    // The extra fill is this many pump periods of PCM per active stream.
    constexpr double EXTRA_FILL_PERIODS_PER_STREAM = 4.0;
} // namespace

// Helpers local to this file.
namespace
{
    CSoundStreamer* s_Streamer = nullptr;
    HACMDRIVERID s_FraunhoferDriverID = nullptr;

    // FDUMP sites of the streamer object report SoundStreamer.cpp.
    void FdumpStreamer(unsigned int flags, int line, const char* message)
    {
        FdumpAt((int)flags, __FILE__, line, message);
    }

    // The file and line go into the message and again into the FDUMP.
    void FdumpDsound(int line, HRESULT hr)
    {
        char inner[0x2000];
        FdumpStreamer(FDUMP_ERROR, line,
                      FormatFdumpText(inner, "%s(%d) : DSound error #%08X", __FILE__,
                                            line, (unsigned int)hr));
    }

    static const char FRAUNHOFER_NAME[] = "Fraunhofer IIS MPEG Layer-3 Codec (advanced)";

    // Unlike WavLib's, it refuses a search that found nothing and records the driver id.
    // Retail: 0x06ef3fb0
    HACMDRIVER OpenFraunhoferDriver()
    {
        AcmDriverSearch search;
        search.LongName = FRAUNHOFER_NAME;
        search.DriverID = nullptr;
        if (acmDriverEnum(AcmDriverSearchCallback, reinterpret_cast<DWORD_PTR>(&search), 0) != 0)
            return nullptr;
        if (search.DriverID == nullptr)
            return nullptr;
        HACMDRIVER driver = nullptr;
        if (acmDriverOpen(&driver, search.DriverID, 0) != 0)
            return nullptr;
        s_FraunhoferDriverID = search.DriverID;
        return driver;
    }

    DWORD WINAPI WorkerThreadProc(LPVOID param)
    {
        CSoundStreamer* streamer = static_cast<CSoundStreamer*>(param);
        const HRESULT hr = CoInitialize(nullptr);
        if (hr != S_OK && hr != S_FALSE)
            return 0;
        const unsigned long result = streamer->PumpStreams();
        CoUninitialize();
        return result;
    }

    // CreateInstance writes straight into the caller's out slot.
    Genresult CreateFileSystem(const char* path, IDAComponent** out)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
        ICOManager* dacom = DACOM_Acquire();
        return dacom->CreateInstance(&desc,
                                     reinterpret_cast<void**>(out));
    }

    // IFileSystem::GetPathAttributes on the path, no checks.
    unsigned long FileSystemAttributes(IDAComponent* fileSystem, const char* path)
    {
        return (unsigned long)(
            static_cast<IFileSystem*>(fileSystem)->GetPathAttributes(path));
    }

    void PtrListPush(StreamingSound*** begin, StreamingSound*** end, StreamingSound*** cap,
                     StreamingSound* value)
    {
        if (*end == *cap)
        {
            const size_t count = (size_t)(*end - *begin);
            const size_t newCap = count == 0 ? STREAM_LIST_FIRST_CAPACITY : count * 2;
            StreamingSound** grown =
                static_cast<StreamingSound**>(realloc(*begin, newCap * sizeof(StreamingSound*)));
            *begin = grown;
            *end = grown + count;
            *cap = grown + newCap;
        }
        **end = value;
        *end += 1;
    }
} // namespace

// The handle of the Fraunhofer MP3 codec that Initialize opens; the streams open their ACM
// conversions on it.
HACMDRIVER g_FraunhoferDriver = nullptr;

// FDUMP is DACOM's statically initialised handler.
void Fdump(unsigned int flags, const char* file, int line, const char* message)
{
    FdumpAt((int)flags, file, line, message);
}

CStreamerInner::CStreamerInner() : m_RefCount(1), m_Self(nullptr) {}

// Retail: 0x06ef3d00
Genresult DACOM_API CStreamerInner::QueryInterface(const char* iid, void** out)
{
    // IStreamer and IStreamer2 answer with the streamer, IAggregateComponent with its aggregate
    // facet. The hit is AddRef'd through its own interface.
    if (Iids::EqualNoNullTest(iid, IID_IStreamer) || Iids::EqualNoNullTest(iid, IID_IStreamer2))
    {
        IStreamer2* facet = m_Self;
        facet->AddRef();
        *out = facet;
        return GR_OK;
    }
    if (Iids::EqualNoNullTest(iid, IID_IAggregateComponent))
    {
        IAggregateComponent* facet = m_Self;
        facet->AddRef();
        *out = facet;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CStreamerInner::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x06ef3dd0
unsigned long DACOM_API CStreamerInner::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining != 0)
        return remaining;

    // The destructor's ShutdownDevice clears s_Streamer; this does not.
    m_RefCount = 1;
    CSoundStreamer* owner = m_Self;
    delete owner;
    return 0;
}

CSoundStreamerFactory::CSoundStreamerFactory() : CDacomComponentFactory(COMPONENT_NAME) {}

// Retail: 0x06ef3bf0
Genresult DACOM_API CSoundStreamerFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    *instance = nullptr;
    AggregatedComponentDesc* streamDesc = static_cast<AggregatedComponentDesc*>(desc);
    if (streamDesc->Size != AGG_DESC_SIZE || strcmp(streamDesc->InterfaceName, Name) != 0)
        return GR_INTERFACE_UNSUPPORTED;

    CSoundStreamer* object = new (std::nothrow) CSoundStreamer();
    if (object == nullptr)
        return GR_OUT_OF_MEMORY;

    object->BindOuter(streamDesc);
    // A second streamer is refused with GR_GENERIC.
    if (s_Streamer != nullptr)
    {
        if (streamDesc->InnerOut != nullptr)
            *streamDesc->InnerOut = nullptr;
        delete object;
        return GR_GENERIC;
    }
    s_Streamer = object;
    object->Initialize();
    *instance = static_cast<IStreamer2*>(object);
    return GR_OK;
}

CSoundStreamer::CSoundStreamer()
    : m_DirectSound(nullptr), m_Window(nullptr), m_Extra(0), m_Gain(1.0f), m_CoInitialized(0),
      m_ActiveCookie(0), m_ActiveBegin(nullptr), m_ActiveEnd(nullptr), m_ActiveCap(nullptr), m_PendingCookie(0),
      m_PendingBegin(nullptr), m_PendingEnd(nullptr), m_PendingCap(nullptr), m_Reserved58(0), m_Reserved5C(0),
      m_WorkerThread(nullptr), m_ThreadFlags(0), m_WakeEvent(nullptr), m_Controlling(nullptr)
{
    InitializeCriticalSection(&m_Lock);
    m_WakeEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    m_Inner.SetSelf(this);
    m_Controlling = &m_Inner;
}

// Retail: 0x06ef2b50
CSoundStreamer::~CSoundStreamer()
{
    // The CloseHandle is unconditional; s_Streamer is left to ShutdownDevice.
    ShutdownDevice();
    CloseHandle(m_WakeEvent);
    free(m_PendingBegin);
    m_PendingBegin = nullptr;
    m_PendingEnd = nullptr;
    m_PendingCap = nullptr;
    free(m_ActiveBegin);
    m_ActiveBegin = nullptr;
    m_ActiveEnd = nullptr;
    m_ActiveCap = nullptr;
    DeleteCriticalSection(&m_Lock);
}

void CSoundStreamer::BindOuter(AggregatedComponentDesc* desc)
{
    // Inline in CreateInstance; InnerOut is written unchecked when there is an outer.
    m_Inner.Init(this);
    if (desc->Outer != nullptr)
    {
        m_Controlling = desc->Outer;
        *desc->InnerOut = &m_Inner;
    }
    else
    {
        m_Controlling = &m_Inner;
    }
}

// QueryInterface, AddRef and Release forward to the controlling unknown.
// Retail: 0x06ef3e10
Genresult DACOM_API CSoundStreamer::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

// Retail: 0x06ef3e20
unsigned long DACOM_API CSoundStreamer::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x06ef3e30
unsigned long DACOM_API CSoundStreamer::Release()
{
    return m_Controlling->Release();
}

// A null driver lets ACM choose the decoder. OpenAcmStream failures include the file name.
Genresult DACOM_API CSoundStreamer::Initialize()
{
    m_DirectSound = nullptr;
    m_Window = nullptr;
    m_Extra = 0;
    m_Gain = 0.0f;
    m_WorkerThread = nullptr;
    m_ThreadFlags = 0;
    // On every Initialize. A previously opened driver is neither checked nor closed.
    g_FraunhoferDriver = OpenFraunhoferDriver();
    return GR_OK;
}

bool CSoundStreamer::OpenOwnDirectSound()
{
    const HRESULT hr = CoInitialize(nullptr);
    if (FAILED(hr))
    {
        FdumpStreamer(FDUMP_ERROR, __LINE__, "SoundStreamer - Failed to CoInitialize.");
        return false;
    }

    const HRESULT createHr =
        CoCreateInstance(CLSID_DIRECT_SOUND, nullptr, CLSCTX_INPROC_SERVER, IID_DIRECT_SOUND_RETAIL,
                         reinterpret_cast<void**>(&m_DirectSound));
    // A failed CoCreateInstance is only reported; Initialize is then called unchecked.
    if (createHr != 0)
        FdumpDsound(__LINE__, createHr);

    if (m_DirectSound->Initialize(nullptr) != 0)
    {
        m_DirectSound->Release();
        m_DirectSound = nullptr;
        CoUninitialize();
        m_CoInitialized = 0;
        FdumpStreamer(FDUMP_ERROR, __LINE__, "SoundStreamer - Failed to initialize Direct Sound.");
        return false;
    }
    const HRESULT coopHr = m_DirectSound->SetCooperativeLevel(m_Window, DSSCL_NORMAL);
    if (coopHr != 0)
        FdumpDsound(__LINE__, coopHr);
    return true;
}

// Retain the supplied device or open one, then wait for the worker to start or exit.
int DACOM_API CSoundStreamer::InitializeDevice(StreamerInitDesc* desc)
{
    if (desc == nullptr || desc->Size != sizeof(StreamerInitDesc))
    {
        FdumpStreamer(FDUMP_ERROR, __LINE__, "SoundStreamer - Invalid parameters.");
        return 0;
    }

    m_Window = desc->Window;
    m_Extra = desc->Extra;

    if (desc->DirectSound != nullptr)
    {
        m_DirectSound = desc->DirectSound;
        m_DirectSound->AddRef();
    }
    else if (!OpenOwnDirectSound())
        return 0;

    m_Gain = desc->Gain;
    if (m_Gain == 0.0f)
        m_Gain = 1.0f;

    DWORD threadID = 0;
    m_WorkerThread = CreateThread(nullptr, WORKER_STACK_BYTES, WorkerThreadProc, this, 0, &threadID);
    if (m_WorkerThread == nullptr)
    {
        FdumpStreamer(FDUMP_ERROR, __LINE__, "SoundStreamer - failed to Create thread.");
        if (m_DirectSound != nullptr)
        {
            m_DirectSound->Release();
            m_DirectSound = nullptr;
        }
        return 0;
    }
    SetThreadPriority(m_WorkerThread, THREAD_PRIORITY_HIGHEST);

    int wait = WORKER_START_POLLS;
    while ((m_ThreadFlags & (STREAMER_THREAD_STARTED | STREAMER_THREAD_EXITED)) == 0)
    {
        Sleep(WORKER_START_POLL_MS);
        --wait;
        if (wait != 0)
            continue;

        FdumpStreamer(FDUMP_ERROR, __LINE__, "SoundStreamer - failed to Activate thread.");
        // The handle is closed but m_WorkerThread keeps the stale value.
        CloseHandle(m_WorkerThread);
        if (m_DirectSound != nullptr)
        {
            m_DirectSound->Release();
            m_DirectSound = nullptr;
        }
        return 0;
    }
    return 1;
}

// Drop the lock while waiting for the worker. After two seconds cleanup proceeds even if the
// worker has yet to exit.
void CSoundStreamer::ShutdownDevice()
{
    if (s_Streamer == nullptr)
        return;
    s_Streamer = nullptr;

    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        (*scan)->Stop();
        ++scan;
    }
    LeaveCriticalSection(&m_Lock);

    if (m_WorkerThread != nullptr)
    {
        m_ThreadFlags |= STREAMER_THREAD_STOP;
        WaitForSingleObject(m_WorkerThread, WORKER_EXIT_TIMEOUT_MS);
        CloseHandle(m_WorkerThread);
        m_WorkerThread = nullptr;
    }

    EnterCriticalSection(&m_Lock);
    scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        StreamingSound* stream = *scan;
        if (stream != nullptr)
        {
            stream->ReleaseResources();
            free(stream);
        }
        ++scan;
    }
    m_ActiveEnd = m_ActiveBegin;
    scan = m_PendingBegin;
    while (scan != m_PendingEnd)
    {
        StreamingSound* stream = *scan;
        if (stream != nullptr)
        {
            stream->ReleaseResources();
            free(stream);
        }
        ++scan;
    }
    m_PendingEnd = m_PendingBegin;
    LeaveCriticalSection(&m_Lock);

    if (m_DirectSound != nullptr)
    {
        m_DirectSound->AddRef();
        m_DirectSound->Release();
        m_DirectSound->Release();
        m_DirectSound = nullptr;
    }
    if (m_CoInitialized != 0)
        CoUninitialize();
    m_CoInitialized = 0;
}

// Keep only streams that need priming, playback or draining on the worker's active list.
// Retail: 0x06ef3790
void CSoundStreamer::MovePendingActive()
{
    // No null-handle checks. A moving entry is erased in place and appended to the other
    // vector.
    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        StreamingSound* stream = *scan;
        if (stream->GetState() == STREAM_PRIMING || stream->GetState() == STREAM_PLAYING || stream->GetState() == STREAM_DRAINING)
        {
            ++scan;
            continue;
        }
        memmove(scan, scan + 1, (size_t)(m_ActiveEnd - (scan + 1)) * sizeof(*scan));
        --m_ActiveEnd;
        PtrListPush(&m_PendingBegin, &m_PendingEnd, &m_PendingCap, stream);
    }
    scan = m_PendingBegin;
    while (scan != m_PendingEnd)
    {
        StreamingSound* stream = *scan;
        if (stream->GetState() != STREAM_PRIMING && stream->GetState() != STREAM_PLAYING && stream->GetState() != STREAM_DRAINING)
        {
            ++scan;
            continue;
        }
        memmove(scan, scan + 1, (size_t)(m_PendingEnd - (scan + 1)) * sizeof(*scan));
        --m_PendingEnd;
        PtrListPush(&m_ActiveBegin, &m_ActiveEnd, &m_ActiveCap, stream);
    }
    LeaveCriticalSection(&m_Lock);
}

// Every 40 ms, refill streams with less than 120 ms buffered. Give one extra fill to the
// least buffered of the remaining playing or priming streams below 60 seconds.
unsigned long CSoundStreamer::PumpStreams()
{
    m_ThreadFlags |= STREAMER_THREAD_STARTED;
    while ((char)m_ThreadFlags >= 0)
    {
        if (m_ActiveBegin != nullptr && m_ActiveBegin != m_ActiveEnd)
        {
            // x87 (/arch:IA32): the double locals are exact widenings, the float locals (rate,
            // threshold, bestBuffered) are rounded to float, and each multiply / divide rounds
            // once.
            EnterCriticalSection(&m_Lock);
            StreamingSound* emptiest = nullptr;
            float bestBuffered = EXTRA_FILL_MAX_BUFFERED_SECONDS;
            const float threshold = LOW_BUFFER_PERIODS * PUMP_PERIOD_SECONDS;
            StreamingSound** scan = m_ActiveBegin;
            while (scan != m_ActiveEnd)
            {
                StreamingSound* stream = *scan;
                ++scan;
                if (stream == nullptr)
                    continue;
                stream->Pump();
                if (stream->GetState() != STREAM_PLAYING && stream->GetState() != STREAM_PRIMING)
                    continue;
                const unsigned long buffered = stream->GetBufferedBytes();
                // A zero rate gives inf/NaN, which fails both '<' tests below.
                const float rate = (float)(unsigned long long)stream->GetBytesPerSec();
                const double seconds =
                    (double)(unsigned long long)buffered / (double)rate;
                if (seconds < (double)threshold)
                {
                    unsigned long want = 0;
                    const unsigned long block = stream->GetPcmBlock();
                    if (block != 0)
                    {
                        const unsigned long raw = (unsigned long)(
                            (long long)((double)threshold * (double)rate));
                        want = ((raw + block - 1) / block) * block;
                    }
                    stream->Fill(want);
                }
                else if (seconds < (double)bestBuffered)
                {
                    bestBuffered = (float)seconds;
                    emptiest = stream;
                }
            }
            if (emptiest != nullptr)
            {
                unsigned long count = 0;
                if (m_ActiveBegin != nullptr)
                    count = (unsigned long)(m_ActiveEnd - m_ActiveBegin);
                unsigned long want = 0;
                const unsigned long block = emptiest->GetPcmBlock();
                if (block != 0)
                {
                    // The rate is multiplied as a signed int.
                    const double raw = (double)(int)count * EXTRA_FILL_PERIODS_PER_STREAM *
                                       (double)PUMP_PERIOD_SECONDS *
                                       (double)(int)emptiest->GetBytesPerSec();
                    const unsigned long bytes =
                        (unsigned long)(long long)raw;
                    want = ((bytes + block - 1) / block) * block;
                }
                emptiest->Fill(want);
            }
            LeaveCriticalSection(&m_Lock);
        }
        MovePendingActive();
        Sleep(PUMP_PERIOD_MS);
    }
    m_ThreadFlags |= STREAMER_THREAD_EXITED;
    return 1;
}

// Queue the stream for the worker. Flag 1 requests playback and flag 2 enables looping.
// Retail: 0x06ef3060
void* DACOM_API CSoundStreamer::CreateStream(const char* path, IDAComponent* fileSystem,
                                             unsigned long flags)
{
    if (m_WorkerThread == nullptr)
        return nullptr;

    // ownedFs is released on every exit after this point. name is what the handle gets and what
    // the error message prints.
    IDAComponent* ownedFs = nullptr;
    const char* name = nullptr;
    if (fileSystem == nullptr)
    {
        // Create a FileSystem on the file itself. The handle gets the empty name, for which
        // OpenNestedWavFile reads the file system's own file (handle 0). The original gives it
        // a null name, whose length its constructor takes, a fault.
        if (path == nullptr)
            return nullptr;
        if (CreateFileSystem(path, &ownedFs) != GR_OK)
        {
            if (ownedFs != nullptr)
                ownedFs->Release();
            return nullptr;
        }
        fileSystem = ownedFs;
        name = "";
    }
    else
    {
        // A missing path or a directory returns -1, not null.
        name = path;
        const unsigned long attrs = FileSystemAttributes(fileSystem, path);
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
            return reinterpret_cast<void*>((uintptr_t)0xFFFFFFFF);
    }

    // A null allocation is dereferenced.
    StreamingSound* stream = static_cast<StreamingSound*>(calloc(1, sizeof(StreamingSound)));
    stream->Construct(name, fileSystem);
    stream->SetLoop((unsigned char)((flags >> 1) & 1));
    if (!stream->LoadWav(m_DirectSound, m_Gain))
    {
        char readMsg[0x2000];
        FdumpStreamer(FDUMP_ERROR, __LINE__,
                      FormatFdumpText(readMsg, "StreamingSound: Error reading WAV file  '%s'\n",
                                            name));
        stream->ReleaseResources();
        free(stream);
        if (ownedFs != nullptr)
            ownedFs->Release();
        return nullptr;
    }

    if ((flags & 1) != 0)
        stream->Start();

    EnterCriticalSection(&m_Lock);
    PtrListPush(&m_PendingBegin, &m_PendingEnd, &m_PendingCap, stream);
    LeaveCriticalSection(&m_Lock);

    if (ownedFs != nullptr)
        ownedFs->Release();
    return stream;
}

// Retail: 0x06ef3290
Genresult DACOM_API CSoundStreamer::DestroyStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    // The handle is torn down and freed only where it is found (first match in the active
    // vector, then in the pending vector). A handle in neither vector is left alone.
    StopStream(stream);
    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd && *scan != stream)
        ++scan;
    if (scan != m_ActiveEnd)
    {
        if (*scan != nullptr)
        {
            (*scan)->ReleaseResources();
            free(*scan);
        }
        memmove(scan, scan + 1, (size_t)(m_ActiveEnd - (scan + 1)) * sizeof(*scan));
        --m_ActiveEnd;
    }
    scan = m_PendingBegin;
    while (scan != m_PendingEnd && *scan != stream)
        ++scan;
    if (scan != m_PendingEnd)
    {
        if (*scan != nullptr)
        {
            (*scan)->ReleaseResources();
            free(*scan);
        }
        memmove(scan, scan + 1, (size_t)(m_PendingEnd - (scan + 1)) * sizeof(*scan));
        --m_PendingEnd;
    }
    LeaveCriticalSection(&m_Lock);
    return 1;
}

Genresult DACOM_API CSoundStreamer::StopStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->Stop();
    return 1;
}

// Try to prime the buffer once here before the worker takes over.
Genresult DACOM_API CSoundStreamer::StartStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->Start();
    EnterCriticalSection(&m_Lock);
    stream->Pump();
    LeaveCriticalSection(&m_Lock);
    return 1;
}

void __cdecl SoundStreamerSetFocusOffset(long offset)
{
    if (s_Streamer != nullptr)
        s_Streamer->SetFocusOffset(offset);
    else
        StreamingSound::FocusOffset = offset;
}

// The decoder thread can move streams between lists and recreate their buffers.
void CSoundStreamer::SetFocusOffset(long offset)
{
    EnterCriticalSection(&m_Lock);
    if (StreamingSound::FocusOffset != offset)
    {
        StreamingSound::FocusOffset = offset;
        for (StreamingSound** scan = m_ActiveBegin; scan != m_ActiveEnd; ++scan)
            if (*scan != nullptr)
                (*scan)->ApplyBufferVolume();
        for (StreamingSound** scan = m_PendingBegin; scan != m_PendingEnd; ++scan)
            if (*scan != nullptr)
                (*scan)->ApplyBufferVolume();
    }
    LeaveCriticalSection(&m_Lock);
}

Genresult DACOM_API CSoundStreamer::SetVolume(void* handle, long volume)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->SetVolume(volume);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetVolume(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = stream->QueryBufferVolume();
    return 1;
}

unsigned long DACOM_API CSoundStreamer::QueryStatus(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return STREAM_STATUS_INVALID;
    switch (stream->GetState())
    {
    case STREAM_READY:
    case STREAM_PRIMING:
    case STREAM_STOPPED:
        return STREAM_STATUS_NOT_PLAYING;
    case STREAM_PLAYING:
    case STREAM_DRAINING:
    case STREAM_UNUSED7:
        return STREAM_STATUS_PLAYING;
    case STREAM_UNUSED5:
        return STREAM_STATUS_UNUSED3;
    case STREAM_ENDED:
        return STREAM_STATUS_FINISHED;
    default:
        return 0;
    }
}

unsigned long DACOM_API CSoundStreamer::GetReserved58()
{
    return m_Reserved58;
}

unsigned long DACOM_API CSoundStreamer::GetReserved5C()
{
    return m_Reserved5C;
}

Genresult DACOM_API CSoundStreamer::SetPan(void* handle, long pan)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->SetPan(pan);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetPan(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = stream->QueryBufferPan();
    return 1;
}

// Retail: 0x06ef3890
BOOL WINAPI DllMain(HINSTANCE /*Instance*/, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        // No DisableThreadLibraryCalls.
        CSoundStreamerFactory* factory = new (std::nothrow) CSoundStreamerFactory();
        if (factory == nullptr)
            return TRUE;
        ICOManager* dacom = DACOM_Acquire();
        dacom->RegisterComponent(factory, COMPONENT_NAME, reinterpret_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        if (s_Streamer != nullptr)
        {
            s_Streamer->ShutdownDevice();
            s_Streamer = nullptr;
        }
    }
    return TRUE;
}
