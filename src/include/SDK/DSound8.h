// Includes the Windows SDK DirectSound 8 header with DIRECTSOUND_VERSION set to 0x0800.
//
// The code uses IID_DIRECT_SOUND_RETAIL (SoundManagerInternal.h, SoundStreamerInternal.h), which
// differs from the SDK's IID.
//
// Decomp-only: build shim for the Windows SDK in place of the DirectX 8 SDK headers.

#pragma once


#ifndef DIRECTSOUND_VERSION
#define DIRECTSOUND_VERSION 0x0800
#endif

#include <windows.h>

#include <dsound.h>
