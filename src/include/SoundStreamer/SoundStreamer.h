// The public ABI of soundstreamer.dll: the streaming sound interface and its initialization
// descriptor.
//
// DALib holds the live streamer and drives the device through it; what is private to the decomp
// stays in src/Engine/SoundStreamer/SoundStreamerInternal.h. See docs/re/audio.md.
//
// Retail: soundstreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "SDK/DSound8.h"

struct StreamerInitDesc
{
    unsigned long Size;        // must be 0x18
    IDirectSound* DirectSound;
    HWND Window;
    unsigned long Extra;       // never read after the store
    unsigned long Field_0x10;
    float Gain;                // 0 -> 1.0f
};

// IStreamer2::QueryStatus results: CSoundStreamer::QueryStatus maps the handle's state onto them.
enum StreamStatus
{
    STREAM_STATUS_INVALID = 0,    // no handle, no worker thread, or no buffer (STREAM_IDLE)
    STREAM_STATUS_PLAYING = 1,    // playing, or draining its tail
    STREAM_STATUS_NOT_PLAYING = 2, // ready, waiting to start, or stopped
    STREAM_STATUS_UNUSED3 = 3,    // only for a stream state that is never set
    STREAM_STATUS_FINISHED = 4,   // ran to the end; the client's IsFinished treats it like 0
};

// IStreamer2::CreateStream flags.
constexpr unsigned long STREAM_CREATE_PLAY = 0x1; // start playback
constexpr unsigned long STREAM_CREATE_LOOP = 0x2; // loop at the end

// The handle CreateStream returns for a missing path or a directory (with a file system).
constexpr uintptr_t STREAM_HANDLE_NOT_FOUND = 0xFFFFFFFF;

struct IStreamer2 : IDAComponent
{
    // Retain the supplied device or open one, then start the streaming worker.
    virtual int DACOM_API InitializeDevice(StreamerInitDesc* desc) = 0; // a BOOL
    // flags: STREAM_CREATE_PLAY, STREAM_CREATE_LOOP. With a file system, a missing path or
    // directory returns STREAM_HANDLE_NOT_FOUND. Other failures return null.
    virtual void* DACOM_API CreateStream(const char* path, IDAComponent* fileSystem,
                                         unsigned long flags) = 0;
    // Stop the stream and free it if found in the active or pending list.
    virtual Genresult DACOM_API DestroyStream(void* handle) = 0;
    virtual Genresult DACOM_API StopStream(void* handle) = 0;
    // Start playback and pump the stream once under the worker lock.
    virtual Genresult DACOM_API StartStream(void* handle) = 0;
    // Volume and pan use DirectSound units. Both setters cache the value even without a buffer.
    virtual Genresult DACOM_API SetVolume(void* handle, long volume) = 0;
    virtual Genresult DACOM_API GetVolume(void* handle, long* out) = 0;
    // Return a StreamStatus, including STREAM_STATUS_INVALID when the worker is absent.
    virtual unsigned long DACOM_API QueryStatus(void* handle) = 0;
    virtual unsigned long DACOM_API GetReserved58() = 0;
    virtual unsigned long DACOM_API GetReserved5C() = 0;
    virtual Genresult DACOM_API SetPan(void* handle, long pan) = 0;
    virtual Genresult DACOM_API GetPan(void* handle, long* out) = 0;
};
