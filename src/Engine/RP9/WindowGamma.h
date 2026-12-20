// The gamma of a game in a window. Direct3D applies a device gamma ramp only in exclusive full
// screen; in a window CDirectX9::SwapBuffers has this pass draw the back buffer once more through
// the same ramp before it is presented. Exclusive full screen keeps the device ramp alone.
//
// Exists only in this project.

#pragma once

#include "SDK/D3D8Min.h"

class CRp9WindowGamma
{
public:
    CRp9WindowGamma();

    // Replace the selected channels. An identity ramp turns the pass off.
    void SetRamp(const D3DGAMMARAMP& ramp, unsigned int channelMask);
    // Draws the back buffer through the ramp. Does nothing without a ramp or after the pass
    // could not be set up on this device.
    void Apply(IDirect3DDevice9* device);
    // Releases what a device reset needs released (the picture copy and the state block).
    void ReleaseResetObjects();
    // Releases every object of the device; the next Apply creates them on the new device.
    void ReleaseDeviceObjects();

private:
    // The entries of the ramp, the width of the ramp texture.
    static const int RAMP_SIZE = 256;
    // The bytes of a ramp entry: one D3DFMT_A8R8G8B8 texel.
    static const int RAMP_ENTRY_BYTES = 4;

    bool CreateDeviceObjects(IDirect3DDevice9* device);
    bool CreatePictureCopy(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer);
    void UploadRamp();
    void DrawPicture(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer);
    void Disable(const char* what, HRESULT hr);

    // The ramp in the bytes the ramp texture holds: blue, green, red, alpha per entry.
    unsigned char m_Ramp[RAMP_SIZE][RAMP_ENTRY_BYTES];
    bool m_Identity;
    bool m_RampChanged;
    // Set when an object of the pass cannot be created; the pass stays off until the device is
    // created again.
    bool m_Failed;
    IDirect3DPixelShader9* m_Shader;
    IDirect3DTexture9* m_RampTexture;
    IDirect3DTexture9* m_PictureCopy;
    IDirect3DStateBlock9* m_SavedState;
};
