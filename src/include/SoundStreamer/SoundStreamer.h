// The interface of soundstreamer.dll, which plays long sounds from their files. See
// docs/re/audio.md.
//
// Retail: soundstreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "SDK/DSound8.h"

struct StreamerInitDesc
{
    unsigned long Size;        // 0x18
    IDirectSound* DirectSound;
    HWND Window;
    unsigned long Extra;       // not used
    unsigned long UnusedZero;  // 0; not read
    float BufferSeconds;       // the length of the sound buffers; 0 means 1
};

// Results of IStreamer2::QueryStatus.
enum StreamStatus
{
    STREAM_STATUS_INVALID = 0,    // no such stream, no buffer, or the streamer does not run
    STREAM_STATUS_PLAYING = 1,    // also while the end of the sound plays
    STREAM_STATUS_NOT_PLAYING = 2, // ready, waiting to start, or stopped
    STREAM_STATUS_FINISHED = 4,   // at the end
};

// The flags of IStreamer2::CreateStream.
constexpr unsigned long STREAM_CREATE_PLAY = 0x1; // play at once
constexpr unsigned long STREAM_CREATE_LOOP = 0x2;

// From CreateStream when path does not exist or is a directory.
constexpr uintptr_t STREAM_HANDLE_NOT_FOUND = 0xFFFFFFFF;

struct IStreamer2 : IDAComponent
{
    // Uses the given device or opens one, and starts the thread that fills the buffers.
    virtual int DACOM_API InitializeDevice(StreamerInitDesc const* desc) = 0; // not 0 on success
    // Returns STREAM_HANDLE_NOT_FOUND when path does not exist in fileSystem, null after other
    // errors.
    virtual void* DACOM_API CreateStream(const char* path, IDAComponent* fileSystem,
                                         unsigned long flags) = 0;
    virtual Genresult DACOM_API DestroyStream(void* handle) = 0;
    virtual Genresult DACOM_API StopStream(void* handle) = 0;
    virtual Genresult DACOM_API StartStream(void* handle) = 0;
    // In DirectSound units. The value is kept while the stream has no buffer.
    virtual Genresult DACOM_API SetVolume(void* handle, long volume) = 0;
    virtual Genresult DACOM_API GetVolume(void* handle, long* out) = 0;
    // A StreamStatus.
    virtual unsigned long DACOM_API QueryStatus(void* handle) = 0;
    virtual Genresult DACOM_API SetPan(void* handle, long pan) = 0;
    virtual Genresult DACOM_API GetPan(void* handle, long* out) = 0;
};
