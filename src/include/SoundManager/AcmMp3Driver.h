// What soundmanager.dll and soundstreamer.dll share for MP3 sound: two chunks of a compressed WAVE
// file and the search for the MP3 driver of the audio compression manager (ACM).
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
    // SOUND-ACM-DECODE-ONLY (docs/deviations.md): current Windows has only this decoder.
    if (std::strcmp(search->LongName, details.szLongName) != 0 &&
        std::strcmp(details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") != 0)
        return TRUE;
    search->DriverID = driverID;
    return FALSE;
}
