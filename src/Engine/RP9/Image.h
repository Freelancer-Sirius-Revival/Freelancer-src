// Loads, converts and saves images and textures and names HRESULT codes. It replaces D3DX.

#pragma once

#include "SDK/D3D8Min.h"

// The name of an unknown code is valid until the next unknown code.
const char* Rp9HrToString(HRESULT hr);

// srcPitch is in bytes. dstRect can be null for the whole surface; srcRect cannot.
HRESULT Rp9LoadSurfaceFromMemory(IDirect3DSurface9* dstSurface,
                                 const PALETTEENTRY* dstPalette,
                                 const RECT* dstRect,
                                 LPCVOID srcMemory,
                                 D3DFORMAT srcFormat,
                                 UINT srcPitch,
                                 const PALETTEENTRY* srcPalette,
                                 const RECT* srcRect,
                                 DWORD filter,
                                 D3DCOLOR colorKey);

HRESULT Rp9LoadSurfaceFromSurface(IDirect3DSurface9* dstSurface,
                                  const PALETTEENTRY* dstPalette,
                                  const RECT* dstRect,
                                  IDirect3DSurface9* srcSurface,
                                  const PALETTEENTRY* srcPalette,
                                  const RECT* srcRect,
                                  DWORD filter,
                                  D3DCOLOR colorKey);

HRESULT Rp9GetImageInfoFromMemory(LPCVOID srcData, UINT srcDataSize, _D3DXIMAGE_INFO* info);

HRESULT Rp9LoadSurfaceFromFileInMemory(IDirect3DSurface9* dstSurface,
                                       const PALETTEENTRY* dstPalette,
                                       const RECT* dstRect,
                                       LPCVOID srcData,
                                       UINT srcDataSize,
                                       const RECT* srcRect,
                                       DWORD filter,
                                       D3DCOLOR colorKey,
                                       _D3DXIMAGE_INFO* srcInfo);

// The caller releases the texture. It is returned also when the file has too few mip levels.
HRESULT Rp9CreateTextureFromFileInMemory(IDirect3DDevice9* device,
                                         LPCVOID srcData,
                                         UINT srcDataSize,
                                         IDirect3DTexture9** outTexture);

// Only square DDS cube maps. The caller releases the texture.
HRESULT Rp9CreateCubeTextureFromFileInMemory(IDirect3DDevice9* device,
                                             LPCVOID srcData,
                                             UINT srcDataSize,
                                             IDirect3DCubeTexture9** outCube);

HRESULT Rp9SaveSurfaceToFileA(LPCSTR destFile,
                              D3DXIMAGE_FILEFORMAT destFormat,
                              IDirect3DSurface9* srcSurface,
                              const PALETTEENTRY* srcPalette,
                              const RECT* srcRect);
