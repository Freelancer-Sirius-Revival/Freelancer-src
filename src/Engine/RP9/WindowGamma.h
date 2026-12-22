// Gamma for the game in a window, where Direct3D ignores the device's gamma ramp. Before the
// picture is shown, it is drawn once more through the same ramp. Freelancer 1.1 has no gamma in a
// window.

#pragma once

#include "SDK/D3D8Min.h"

class CRp9WindowGamma
{
public:
    CRp9WindowGamma();

    // A ramp that changes nothing turns the pass off.
    void SetRamp(const D3DGAMMARAMP& ramp, unsigned int channelMask);
    // Does nothing without a ramp or when the objects could not be created.
    void Apply(IDirect3DDevice9* device);
    // Must be called before a device reset.
    void ReleaseResetObjects();
    // The next Apply creates them again.
    void ReleaseDeviceObjects();

private:
    static const int RAMP_SIZE = 256;
    static const int RAMP_ENTRY_BYTES = 4;

    bool CreateDeviceObjects(IDirect3DDevice9* device);
    bool CreatePictureCopy(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer);
    void UploadRamp();
    void DrawPicture(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer);
    void Disable(const char* what, HRESULT hr);

    unsigned char m_Ramp[RAMP_SIZE][RAMP_ENTRY_BYTES];
    bool m_Identity;
    bool m_RampChanged;
    // An object could not be created; stays set until the device is created again.
    bool m_Failed;
    IDirect3DPixelShader9* m_Shader;
    IDirect3DTexture9* m_RampTexture;
    IDirect3DTexture9* m_PictureCopy;
    IDirect3DStateBlock9* m_SavedState;
};
