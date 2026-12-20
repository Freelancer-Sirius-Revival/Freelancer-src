// The window gamma pass (WindowGamma.h).
//
// Exists only in this project.

#include "WindowGamma.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"

#include "WindowGammaShader.h"

#include <string.h>

// Constants local to this file.
namespace
{
    // The bytes of a ramp entry, in D3DFMT_A8R8G8B8 memory order.
    constexpr int RAMP_BLUE = 0;
    constexpr int RAMP_GREEN = 1;
    constexpr int RAMP_RED = 2;
    constexpr int RAMP_ALPHA = 3;
    constexpr unsigned char OPAQUE_ALPHA = 0xFF;

    // The samplers of WindowGamma.hlsl: s_Picture and s_Ramp.
    constexpr DWORD PICTURE_SAMPLER = 0;
    constexpr DWORD RAMP_SAMPLER = 1;
    constexpr DWORD SAMPLER_COUNT = 2;
} // namespace

// Types and helpers local to this file.
namespace
{
    const DWORD PICTURE_VERTEX_FORMAT = D3DFVF_XYZRHW | D3DFVF_TEX1;

    struct PictureVertex
    {
        float X;
        float Y;
        float Z;
        float Rhw;
        float U;
        float V;
    };

    template <typename ObjectType>
    void ReleaseObject(ObjectType*& object)
    {
        if (object == nullptr)
            return;
        object->Release();
        object = nullptr;
    }
} // namespace

CRp9WindowGamma::CRp9WindowGamma()
    : m_Identity(true)
    , m_RampChanged(false)
    , m_Failed(false)
    , m_Shader(nullptr)
    , m_RampTexture(nullptr)
    , m_PictureCopy(nullptr)
    , m_SavedState(nullptr)
{
    for (int index = 0; index < RAMP_SIZE; ++index)
    {
        m_Ramp[index][RAMP_BLUE] = (unsigned char)index;
        m_Ramp[index][RAMP_GREEN] = (unsigned char)index;
        m_Ramp[index][RAMP_RED] = (unsigned char)index;
        m_Ramp[index][RAMP_ALPHA] = OPAQUE_ALPHA;
    }
}

// Store the high byte of each selected channel in BGRA order. Keep the others from the last ramp.
void CRp9WindowGamma::SetRamp(const D3DGAMMARAMP& ramp, unsigned int channelMask)
{
    bool identity = true;
    for (int index = 0; index < RAMP_SIZE; ++index)
    {
        unsigned char* const entry = m_Ramp[index];
        if ((channelMask & RP_GAMMA_BLUE) != 0)
            entry[RAMP_BLUE] = (unsigned char)(ramp.blue[index] >> 8);
        if ((channelMask & RP_GAMMA_GREEN) != 0)
            entry[RAMP_GREEN] = (unsigned char)(ramp.green[index] >> 8);
        if ((channelMask & RP_GAMMA_RED) != 0)
            entry[RAMP_RED] = (unsigned char)(ramp.red[index] >> 8);
        if (entry[RAMP_BLUE] != index || entry[RAMP_GREEN] != index || entry[RAMP_RED] != index)
            identity = false;
    }
    m_Identity = identity;
    m_RampChanged = true;
}

// Sample a copy of the back buffer to avoid reading the current render target while drawing.
void CRp9WindowGamma::Apply(IDirect3DDevice9* device)
{
    if (m_Identity || m_Failed || device == nullptr)
        return;
    if (!CreateDeviceObjects(device))
        return;

    IDirect3DSurface9* backBuffer = nullptr;
    if (device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer) < 0)
        return;
    D3DSURFACE_DESC backBufferDesc;
    if (backBuffer->GetDesc(&backBufferDesc) < 0 || !CreatePictureCopy(device, backBufferDesc))
    {
        backBuffer->Release();
        return;
    }

    IDirect3DSurface9* copySurface = nullptr;
    if (m_PictureCopy->GetSurfaceLevel(0, &copySurface) < 0)
    {
        backBuffer->Release();
        return;
    }
    const HRESULT copied =
        device->StretchRect(backBuffer, nullptr, copySurface, nullptr, D3DTEXF_NONE);
    copySurface->Release();
    if (copied < 0)
    {
        // A lost device copies nothing for now; any other failure turns the pass off.
        if (copied != D3DERR_DEVICELOST)
            Disable("no copy of the picture", copied);
        backBuffer->Release();
        return;
    }

    if (m_RampChanged)
        UploadRamp();

    // The pass leaves the device as it found it: the state block puts the states back, the
    // render target is set back by hand.
    IDirect3DSurface9* renderTarget = nullptr;
    device->GetRenderTarget(0, &renderTarget);
    m_SavedState->Capture();
    device->SetRenderTarget(0, backBuffer);
    if (device->BeginScene() >= 0)
    {
        DrawPicture(device, backBufferDesc);
        device->EndScene();
    }
    if (renderTarget != nullptr)
    {
        device->SetRenderTarget(0, renderTarget);
        renderTarget->Release();
    }
    m_SavedState->Apply();
    backBuffer->Release();
}

void CRp9WindowGamma::ReleaseResetObjects()
{
    ReleaseObject(m_PictureCopy);
    ReleaseObject(m_SavedState);
}

void CRp9WindowGamma::ReleaseDeviceObjects()
{
    ReleaseResetObjects();
    ReleaseObject(m_Shader);
    ReleaseObject(m_RampTexture);
    m_Failed = false;
}

// The shader, the ramp texture and the state block; false (and the pass off for this device)
// when one of them cannot be created. A pure device ([RenderPipeline] PUREDEVICE) gets no pass:
// its state blocks cannot be relied on to give the states back.
bool CRp9WindowGamma::CreateDeviceObjects(IDirect3DDevice9* device)
{
    if (m_Shader == nullptr)
    {
        D3DDEVICE_CREATION_PARAMETERS creation;
        if (device->GetCreationParameters(&creation) >= 0 &&
            (creation.BehaviorFlags & D3DCREATE_PUREDEVICE) != 0)
        {
            Disable("a pure device", S_OK);
            return false;
        }
        DWORD code[sizeof(WINDOW_GAMMA_PIXEL_SHADER) / sizeof(DWORD)];
        memcpy(code, WINDOW_GAMMA_PIXEL_SHADER, sizeof(code));
        const HRESULT hr = device->CreatePixelShader(code, &m_Shader);
        if (hr < 0)
        {
            Disable("no pixel shader 2.0", hr);
            return false;
        }
    }
    if (m_RampTexture == nullptr)
    {
        const HRESULT hr = device->CreateTexture(RAMP_SIZE, 1, 1, 0, D3DFMT_A8R8G8B8,
                                                 D3DPOOL_MANAGED, &m_RampTexture, nullptr);
        if (hr < 0)
        {
            Disable("no ramp texture", hr);
            return false;
        }
        m_RampChanged = true;
    }
    if (m_SavedState == nullptr)
    {
        const HRESULT hr = device->CreateStateBlock(D3DSBT_ALL, &m_SavedState);
        if (hr < 0)
        {
            Disable("no state block", hr);
            return false;
        }
    }
    return true;
}

// A render target texture of the back buffer's size and format that StretchRect copies the
// picture into.
bool CRp9WindowGamma::CreatePictureCopy(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer)
{
    if (m_PictureCopy != nullptr)
    {
        D3DSURFACE_DESC copy;
        if (m_PictureCopy->GetLevelDesc(0, &copy) >= 0 && copy.Width == backBuffer.Width &&
            copy.Height == backBuffer.Height && copy.Format == backBuffer.Format)
            return true;
        ReleaseObject(m_PictureCopy);
    }
    return device->CreateTexture(backBuffer.Width, backBuffer.Height, 1, D3DUSAGE_RENDERTARGET,
                                 backBuffer.Format, D3DPOOL_DEFAULT, &m_PictureCopy,
                                 nullptr) >= 0;
}

// A failed lock leaves the upload pending for the next frame.
void CRp9WindowGamma::UploadRamp()
{
    D3DLOCKED_RECT locked;
    if (m_RampTexture->LockRect(0, &locked, nullptr, 0) < 0)
        return;
    memcpy(locked.pBits, m_Ramp, sizeof(m_Ramp));
    m_RampTexture->UnlockRect(0);
    m_RampChanged = false;
}

// One quad over the whole back buffer: the copy through the shader, nothing blended, no depth.
void CRp9WindowGamma::DrawPicture(IDirect3DDevice9* device, const D3DSURFACE_DESC& backBuffer)
{
    device->SetVertexShader(nullptr);
    device->SetPixelShader(m_Shader);
    device->SetFVF(PICTURE_VERTEX_FORMAT);
    device->SetTexture(PICTURE_SAMPLER, m_PictureCopy);
    device->SetTexture(RAMP_SAMPLER, m_RampTexture);
    for (DWORD sampler = 0; sampler < SAMPLER_COUNT; ++sampler)
    {
        device->SetSamplerState(sampler, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        device->SetSamplerState(sampler, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        device->SetSamplerState(sampler, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        device->SetSamplerState(sampler, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        device->SetSamplerState(sampler, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        device->SetSamplerState(sampler, D3DSAMP_SRGBTEXTURE, FALSE);
    }
    device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    device->SetRenderState(D3DRS_FOGENABLE, FALSE);
    device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,
                           D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                               D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);

    // Pixel centres sit half a pixel inside the corners in Direct3D 9.
    const float right = (float)backBuffer.Width - 0.5f;
    const float bottom = (float)backBuffer.Height - 0.5f;
    const PictureVertex quad[4] = {
        {-0.5f, -0.5f, 0.0f, 1.0f, 0.0f, 0.0f},
        {right, -0.5f, 0.0f, 1.0f, 1.0f, 0.0f},
        {-0.5f, bottom, 0.0f, 1.0f, 0.0f, 1.0f},
        {right, bottom, 0.0f, 1.0f, 1.0f, 1.0f},
    };
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(PictureVertex));
}

// Keep the pass off across resets until ReleaseDeviceObjects clears the failure.
void CRp9WindowGamma::Disable(const char* what, HRESULT hr)
{
    m_Failed = true;
    ReleaseResetObjects();
    ReleaseObject(m_Shader);
    ReleaseObject(m_RampTexture);
    g_Fdump(FDUMP_WARNING,
            "RP9: the window gamma is off (%s, 0x%08lx); the gamma setting takes effect in "
            "full screen only\n",
            what, (unsigned long)hr);
}
