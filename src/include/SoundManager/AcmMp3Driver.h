// What soundmanager.dll and soundstreamer.dll share for MP3 sound: two chunks of a compressed WAVE
// file, checks for a file that is cut off, and the search for the MP3 driver of the audio
// compression manager (ACM).
//
// Retail: soundmanager.dll and soundstreamer.dll, one copy in each.

#pragma once

#include <windows.h>
#include <mmreg.h>
#include <msacm.h>
#include <aviriff.h>

#include <cstddef>
#include <cstring>

// A chunk with one number: 'fact' (the length in samples; cb is 4 or more) or 'trim' (the encoder
// delay in samples; cb is 4).
struct RiffDwordChunk
{
    RIFFCHUNK Header;
    DWORD Value;
};
static_assert(offsetof(RiffDwordChunk, Value) == 8, "dword chunk Value");
static_assert(sizeof(RiffDwordChunk) == 0xC, "dword chunk 0xC");

// The size of a chunk whose data starts at dataOffset. In a file that is cut off this is less than
// the cb of its last chunk.
inline unsigned long RiffChunkBytesInFile(const RIFFCHUNK* chunk, unsigned long dataOffset,
                                          unsigned long fileSize)
{
    const unsigned long available = fileSize - dataOffset;
    return chunk->cb < available ? chunk->cb : available;
}

// The offset of the chunk after one of the given length that ends at end. A chunk with an odd length
// has a 0 after it, which some programs leave out.
inline unsigned long NextRiffChunk(const unsigned char* view, unsigned long end, unsigned long length,
                                   unsigned long fileSize)
{
    return (length & 1) != 0 && end < fileSize && view[end] == 0 ? end + 1 : end;
}

// False when the extra bytes of a compressed format are not all in the file.
inline bool IsWaveFormatInFile(const WAVEFORMATEX* format, unsigned long bytesToFileEnd)
{
    return format->wFormatTag == WAVE_FORMAT_PCM ||
           sizeof(WAVEFORMATEX) + format->cbSize <= bytesToFileEnd;
}

// The name to look for and the driver found; DriverID is not changed when there is none.
struct AcmDriverSearch
{
    const char* LongName;
    HACMDRIVERID DriverID;
};

// For acmDriverEnum with an AcmDriverSearch as the instance. Stops at the first match.
inline BOOL CALLBACK AcmDriverSearchCallback(HACMDRIVERID driverID, DWORD_PTR instance, DWORD /*Support*/)
{
    AcmDriverSearch* search = reinterpret_cast<AcmDriverSearch*>(instance);
    if (search == nullptr || search->LongName == nullptr)
        return TRUE;
    ACMDRIVERDETAILSA details;
    details.cbStruct = sizeof(details);
    if (acmDriverDetailsA(driverID, &details, 0) != 0)
        return TRUE;
    // Current Windows has only this decoder (docs/deviations.md, "Windows compatibility").
    if (std::strcmp(search->LongName, details.szLongName) != 0 &&
        std::strcmp(details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") != 0)
        return TRUE;
    search->DriverID = driverID;
    return FALSE;
}
