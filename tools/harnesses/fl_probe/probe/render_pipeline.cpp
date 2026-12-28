// render_pipeline.cpp -- DACOM and IRenderPipeline ABI, the pipeline vtable hooks, render device selection and the DirectX9 wrapper factory.

#include "probe_internal.h"
#include "../null_d3d9.h"

namespace probe {

// ---------------------------------------------------------------------------
// Minimal DACOM & IRenderPipeline ABI definitions (32-bit x86 __stdcall)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// IRenderPipeline, IRPDraw, and IRPVertexBuffer vtable hooks
// ---------------------------------------------------------------------------
//
// InstallPipelineVtableHooks (overlay.cpp) puts these functions into the vtable of RP9's
// pipeline. Each calls the original.
// - CreateBuffers gives the game window and the picture size. The input hooks and the watchdog
//   (max_seconds) start here.
// - SetPerspective between BeginScene and EndScene marks the frame as a 3D scene frame
//   (scene_frames, min_scene_frames); splash and loading screens draw without a perspective.
// - BeginScene, ResetRenderStatesToDefaults and SetRenderState keep wireframe on while the
//   scenario's fill mode is wireframe (fill_mode).
// - SetLightEnable and DestroyLight keep the set of lights that are on; every draw call reads its
//   size (light_count). The game turns on the lights that reach an object before it draws the
//   object, so the size is the number of lights on that object.
// - The clear, viewport, transform, texture, state and draw hooks record the frame that
//   frame_dissect takes apart.
// SwapBuffers (HookSwapBuffers, overlay.cpp) runs the step machine, the traces and the captures.

namespace {

std::vector<void*> g_LightsOn;

void NoteLightsAtDraw() {
    const int on = static_cast<int>(g_LightsOn.size());
    ++g_LightDraws;
    g_LightsMaxSinceLine = (std::max)(g_LightsMaxSinceLine, on);
    g_LightsMaxSinceCapture = (std::max)(g_LightsMaxSinceCapture, on);
}

}  // namespace

Genresult __stdcall HookCreateBuffers(void* self, HWND hwnd, const RenderModeBlob* mode,
                                      RenderModeBlob* outMode) {
    g_PipelineSelf = self;
    if (hwnd) {
        g_Hwnd = hwnd;
    }
    const RenderModeBlob* preMode = mode ? mode : outMode;
    if (preMode && preMode->width > 0 && preMode->height > 0) {
        g_ClientWidth = preMode->width;
        g_ClientHeight = preMode->height;
    }
    EnterCriticalSection(&g_InputLock);
    g_VirtMouseX = g_ClientWidth / 2;
    g_VirtMouseY = g_ClientHeight / 2;
    LeaveCriticalSection(&g_InputLock);

    InstallVirtualInputHooks();
    EnsureWindowSubclassAndFocus(false);
    EnsureWatchdogStarted();

    const Genresult gr = g_OrigCreateBuffers(self, hwnd, mode, outMode);
    if (gr >= 0) {
        InstallSubInterfaceVtableHooks(self);
    }
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_EverSetWorld = false;
    g_EverSetView = false;
    g_EverSetProjection = false;
    g_DissectTexCache.clear();

    const RenderModeBlob* active = outMode ? outMode : mode;
    if (active && active->width > 0 && active->height > 0) {
        g_ClientWidth = active->width;
        g_ClientHeight = active->height;
        EnterCriticalSection(&g_InputLock);
        g_VirtMouseX = g_ClientWidth / 2;
        g_VirtMouseY = g_ClientHeight / 2;
        LeaveCriticalSection(&g_InputLock);
    }

    char msg[256];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"create_buffers\",\"gr\":%ld,\"width\":%d,\"height\":%d,\"bpp\":%d,\"fullscreen\":%d",
                  gr, active ? active->width : 0, active ? active->height : 0,
                  active ? active->colorBpp : 0, active ? static_cast<int>(active->fullscreen) : 0);
    WriteLogLine(msg);
    return gr;
}

Genresult __stdcall HookDestroyGpuResources(void* self) {
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    g_DissectTexCache.clear();
    return g_OrigDestroyGpuResources(self);
}

Genresult __stdcall HookClearBuffers(void* self, unsigned long flags, const void* rects) {
    const Genresult gr = g_OrigClearBuffers(self, flags, rects);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }

    DissectEventRecord ev;
    ev.afterDraw = static_cast<int>(g_DissectDraws.size());
    ev.type = "clear";
    std::string fstr;
    if (flags & 1ul) fstr += "TARGET";
    if (flags & 2ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "ZBUFFER";
    }
    if (flags & 4ul) {
        if (!fstr.empty()) fstr += "|";
        fstr += "STENCIL";
    }
    ev.flagsStr = fstr.empty() ? "NONE" : fstr;

    int rawColor = 0;
    int rawZBits = 0x3F800000;
    if (g_OrigGetPipelineState) {
        g_OrigGetPipelineState(self, 8, &rawColor);
        g_OrigGetPipelineState(self, 9, &rawZBits);
    }
    const unsigned int uc = static_cast<unsigned int>(rawColor);
    char cbuf[16];
    std::snprintf(cbuf, sizeof(cbuf), "#%02x%02x%02x", (uc >> 16) & 0xFFu, (uc >> 8) & 0xFFu,
                  uc & 0xFFu);
    ev.colorHex = cbuf;
    std::memcpy(&ev.z, &rawZBits, sizeof(float));
    CaptureFilteredStack(ev.stackAddrs);
    g_DissectEvents.push_back(std::move(ev));

    if ((flags & 1ul) != 0) {
        uint32_t w = 0, h = 0, pfId = 0;
        std::vector<uint8_t> clearedBgra;
        if (LockBackBufferToBgra(self, w, h, pfId, clearedBgra) &&
            w == g_DissectWidth && h == g_DissectHeight) {
            g_DissectPrevBgra.swap(clearedBgra);
        }
    }
    return gr;
}

Genresult __stdcall HookSetViewportRect(void* self, int x, int y, int w, int h) {
    const Genresult gr = g_OrigSetViewportRect(self, x, y, w, h);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetDepthRange(void* self, float minZ, float maxZ) {
    const Genresult gr = g_OrigSetDepthRange(self, minZ, maxZ);
    if (!g_DissectActive || gr < 0) {
        return gr;
    }
    const DissectViewport newVp = ReadViewportFromPipeline(self);
    if (newVp != g_DissectCurViewport) {
        g_DissectCurViewport = newVp;
        DissectEventRecord ev;
        ev.afterDraw = static_cast<int>(g_DissectDraws.size());
        ev.type = "viewport";
        ev.viewport = newVp;
        g_DissectEvents.push_back(std::move(ev));
    }
    return gr;
}

Genresult __stdcall HookSetWorld(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    return g_OrigSetWorld(self, m12);
}

Genresult __stdcall HookSetView(void* self, const RpTransform12* m12) {
    g_EverSetView = true;
    return g_OrigSetView(self, m12);
}

Genresult __stdcall HookSetModelview(void* self, const RpTransform12* m12) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetModelview(self, m12);
}

Genresult __stdcall HookSetProjection(void* self, const float* m16) {
    g_EverSetProjection = true;
    return g_OrigSetProjection(self, m16);
}

Genresult __stdcall HookSetLookat(void* self, float eyeX, float eyeY, float eyeZ, float atX,
                                  float atY, float atZ, float upX, float upY, float upZ) {
    g_EverSetWorld = true;
    g_EverSetView = true;
    return g_OrigSetLookat(self, eyeX, eyeY, eyeZ, atX, atY, atZ, upX, upY, upZ);
}

Genresult __stdcall HookSetOrtho(void* self, float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane) {
    g_EverSetProjection = true;
    return g_OrigSetOrtho(self, left, right, bottom, top, nearPlane, farPlane);
}

Genresult __stdcall HookSetPerspective(void* self, float fovDeg, float aspect, float nearPlane,
                                       float farPlane) {
    g_EverSetProjection = true;
    if (g_InScene) {
        g_DrewPerspectiveThisFrame = true;
    }
    return g_OrigSetPerspective(self, fovDeg, aspect, nearPlane, farPlane);
}

Genresult __stdcall HookDestroyTexture(void* self, RpTextureHandle* handle) {
    if (handle) {
        g_DissectTexCache.erase(handle);
        if (g_DissectActive) {
            for (int s = 0; s < 8; ++s) {
                if (g_DissectCurState.boundTextures[s] == handle) {
                    g_DissectCurState.boundTextures[s] = nullptr;
                }
            }
        }
    }
    return g_OrigDestroyTexture(self, handle);
}

Genresult __stdcall HookBeginScene(void* self) {
    g_PipelineSelf = self;
    const Genresult gr = g_OrigBeginScene(self);
    if (gr >= 0) {
        g_InScene = true;
        g_DrewPerspectiveThisFrame = false;
        if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
            g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
        }
        if (g_DissectArmed && !g_DissectActive && !g_DissectCompletedThisStep) {
            ResetDissectFrameState();
            g_DissectFrameIndex = g_TotalFrames + 1;
            g_DissectCurViewport = ReadViewportFromPipeline(self);
            RefreshDissectTransforms(self);
            ReadShadowFromPipeline(self, g_DissectBeginState);
            g_DissectCurState = g_DissectBeginState;
            uint32_t w = 0, h = 0, pfId = 0;
            Genresult lgr = 0;
            if (LockBackBufferToBgra(self, w, h, pfId, g_DissectPrevBgra, &lgr)) {
                g_DissectWidth = w;
                g_DissectHeight = h;
                g_DissectPfId = pfId;
                g_DissectActive = true;
            } else {
                char msg[160];
                std::snprintf(msg, sizeof(msg),
                              "\"event\":\"frame_dissect_begin_lock_error\",\"gr\":%ld", lgr);
                WriteLogLine(msg);
            }
        }
    }
    return gr;
}

Genresult __stdcall HookEndScene(void* self) {
    g_InScene = false;
    return g_OrigEndScene(self);
}

Genresult __stdcall HookResetRenderStates(void* self) {
    const Genresult gr = g_OrigResetRenderStates(self);
    if (g_CurrentFillMode == kD3dFillWireframe && g_OrigSetRenderState) {
        g_OrigSetRenderState(self, kD3dRsFillMode, kD3dFillWireframe);
    }
    if (g_DissectActive && gr >= 0) {
        DissectStateShadow refreshed;
        ReadShadowFromPipeline(self, refreshed);
        for (const auto& kv : refreshed.renderStates) {
            g_DissectCurState.renderStates[kv.first] = kv.second;
        }
        for (int s = 0; s < 8; ++s) {
            g_DissectCurState.boundTextures[s] = refreshed.boundTextures[s];
            for (int t = 0; t < 32; ++t) {
                if (refreshed.tssValid[s][t]) {
                    g_DissectCurState.tssValid[s][t] = true;
                    g_DissectCurState.tssValues[s][t] = refreshed.tssValues[s][t];
                }
            }
        }
    }
    return gr;
}

Genresult __stdcall HookSetRenderState(void* self, unsigned int state, int value) {
    if (state == kD3dRsFillMode && g_CurrentFillMode == kD3dFillWireframe) {
        value = kD3dFillWireframe;
    }
    const Genresult gr = g_OrigSetRenderState(self, state, value);
    if (g_DissectActive && gr >= 0) {
        g_DissectCurState.renderStates[state] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageState(void* self, int stage, int type, int value) {
    const Genresult gr = g_OrigSetTextureStageState(self, stage, type, value);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8 && type >= 0 && type < 32) {
        g_DissectCurState.tssValid[stage][type] = true;
        g_DissectCurState.tssValues[stage][type] = value;
    }
    return gr;
}

Genresult __stdcall HookSetTextureStageTexture(void* self, int stage, RpTextureHandle* handle) {
    const Genresult gr = g_OrigSetTextureStageTexture(self, stage, handle);
    if (g_DissectActive && gr >= 0 && stage >= 0 && stage < 8) {
        int texEnabled = 1;
        if (g_OrigGetPipelineState) {
            g_OrigGetPipelineState(self, 0, &texEnabled);
        }
        if (texEnabled != 0) {
            g_DissectCurState.boundTextures[stage] = handle;
        }
    }
    return gr;
}

FnSetLightEnable g_OrigSetLightEnable = nullptr;
FnDestroyLight g_OrigDestroyLight = nullptr;
int g_LightsMaxSinceLine = 0;
int g_LightsMaxSinceCapture = 0;
int g_LightDraws = 0;

Genresult __stdcall HookSetLightEnable(void* self, void* handle, int enable) {
    const auto it = std::find(g_LightsOn.begin(), g_LightsOn.end(), handle);
    if (enable != 0 && it == g_LightsOn.end()) {
        g_LightsOn.push_back(handle);
    } else if (enable == 0 && it != g_LightsOn.end()) {
        g_LightsOn.erase(it);
    }
    return g_OrigSetLightEnable(self, handle, enable);
}

Genresult __stdcall HookDestroyLight(void* self, void* handle) {
    const auto it = std::find(g_LightsOn.begin(), g_LightsOn.end(), handle);
    if (it != g_LightsOn.end()) {
        g_LightsOn.erase(it);
    }
    return g_OrigDestroyLight(self, handle);
}

Genresult __stdcall HookDrawPrimitive(void* self, unsigned long prim, unsigned int fvf,
                                      const void* verts, unsigned int count, void* unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawPrimitive(self, prim, fvf, verts, count, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitive", prim, fvf, true, true, count, false, 0,
                              primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveUp(void* self, unsigned long prim, unsigned int fvf,
                                               const void* verts, unsigned int vertCount,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    NoteLightsAtDraw();
    const Genresult gr =
        g_OrigDrawIndexedPrimitiveUp(self, prim, fvf, verts, vertCount, indices, indexCount, unused);
    g_SelectedVb = nullptr;
    g_SelectedVbFvf = 0;
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveUp", prim, fvf, true, true, vertCount,
                              true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawPrimitiveVB(void* self, unsigned long prim, void* vb,
                                        unsigned int startVertex, unsigned int count,
                                        void* unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawPrimitiveVB(self, prim, vb, startVertex, count, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, count, false, 0, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookDrawIndexedPrimitiveVB(void* self, unsigned long prim, void* vb,
                                               unsigned int baseVertex, unsigned int numVerts,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) {
    NoteLightsAtDraw();
    const Genresult gr = g_OrigDrawIndexedPrimitiveVB(self, prim, vb, baseVertex, numVerts,
                                                      indices, indexCount, unused);
    if (vb && vb != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = vb;
        if (g_OrigRpVb_GetVBInfo) {
            void* vbSelf = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(self) +
                                                   static_cast<uintptr_t>(g_RpVbOffset));
            unsigned int fvf = 0;
            if (g_OrigRpVb_GetVBInfo(vbSelf, vb, &fvf, nullptr) >= 0) {
                g_SelectedVbFvf = fvf;
            }
        }
    }
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
        if (primCount > 0) {
            RecordDissectDraw(self, "DrawIndexedPrimitiveVB", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVerts, true, indexCount, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookSetWorldN(void* self, int worldIndex, const RpTransform12* m12) {
    return g_OrigSetWorldN(self, worldIndex, m12);
}

Genresult __stdcall HookRpDraw_DrawIndexedPrimitive(void* rpDrawSelf, unsigned long prim,
                                                    unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count) {
    const Genresult gr =
        g_OrigRpDraw_DrawIndexedPrimitive(rpDrawSelf, prim, minIndex, numVertices, startIndex, count);
    if (g_DissectActive && gr >= 0) {
        const unsigned int primCount = PrimCountFromVerts(prim, count);
        if (primCount > 0) {
            void* pipeline = g_PipelineSelf;
            if (g_RpDrawOffset != 0) {
                pipeline = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(rpDrawSelf) -
                                                 static_cast<uintptr_t>(g_RpDrawOffset));
            }
            RecordDissectDraw(pipeline, "DrawIndexedPrimitive", prim, g_SelectedVbFvf,
                              g_SelectedVbFvf != 0, true, numVertices, true, count, primCount);
        }
    }
    return gr;
}

Genresult __stdcall HookRpVb_CreateVB(void* vbSelf, unsigned int fvf, unsigned int count,
                                      void** out, unsigned int flags) {
    const Genresult gr = g_OrigRpVb_CreateVB(vbSelf, fvf, count, out, flags);
    if (gr >= 0 && (flags & 1u) != 0 && out && *out) {
        g_SelectedVb = *out;
        g_SelectedVbFvf = fvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_DestroyVB(void* vbSelf, void** handle) {
    void* old = handle ? *handle : nullptr;
    const Genresult gr = g_OrigRpVb_DestroyVB(vbSelf, handle);
    if (old && old == g_SelectedVb) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    }
    return gr;
}

Genresult __stdcall HookRpVb_CopyVertices(void* vbSelf, void* handle, unsigned int* outOffset,
                                          const void* srcData, unsigned int startVertex,
                                          unsigned int count) {
    const Genresult gr =
        g_OrigRpVb_CopyVertices(vbSelf, handle, outOffset, srcData, startVertex, count);
    if (gr >= 0 && handle == reinterpret_cast<void*>(static_cast<intptr_t>(-1)) && srcData) {
        // RpVertexSrcDesc::SrcFvf is at +0x68 (src/include/Render/IRenderPipeline.h).
        const unsigned int srcFvf =
            *reinterpret_cast<const unsigned int*>(static_cast<const uint8_t*>(srcData) + 0x68);
        g_SelectedVb = handle;
        g_SelectedVbFvf = srcFvf;
    }
    return gr;
}

Genresult __stdcall HookRpVb_SelectVB(void* vbSelf, void* handle) {
    const Genresult gr = g_OrigRpVb_SelectVB(vbSelf, handle);
    if (handle == nullptr) {
        g_SelectedVb = nullptr;
        g_SelectedVbFvf = 0;
    } else if (gr >= 0 && handle != reinterpret_cast<void*>(static_cast<intptr_t>(-1))) {
        g_SelectedVb = handle;
        unsigned int fvf = 0;
        if (g_OrigRpVb_GetVBInfo && g_OrigRpVb_GetVBInfo(vbSelf, handle, &fvf, nullptr) >= 0) {
            g_SelectedVbFvf = fvf;
        }
    }
    return gr;
}

// ---------------------------------------------------------------------------
// Render device selection: legacy D3D9, the D3D9Ex fallback for desktops where legacy D3D9
// has no HAL device, or the null device of null_d3d9.h for sessions without a D3D9 adapter.
// ---------------------------------------------------------------------------

namespace {

using FnDirect3DCreate9 = IDirect3D9*(WINAPI*)(UINT sdkVersion);

using FnDirect3DCreate9Ex = HRESULT(WINAPI*)(UINT sdkVersion, IDirect3D9Ex** out);

using FnD3d9CreateDevice = HRESULT(__stdcall*)(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                               HWND focusWnd, DWORD behaviorFlags,
                                               D3DPRESENT_PARAMETERS* pp,
                                               IDirect3DDevice9** outDev);

using FnD3d9CreateTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                                DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                IDirect3DTexture9** outTex, HANDLE* shared);

using FnD3d9CreateCubeTexture = HRESULT(__stdcall*)(IDirect3DDevice9* self, UINT edge, UINT levels,
                                                    DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                    IDirect3DCubeTexture9** outCube,
                                                    HANDLE* shared);

FnDirect3DCreate9Ex g_PfnDirect3DCreate9Ex = nullptr;

FnD3d9CreateDevice g_OrigD3d9CreateDevice = nullptr;

FnD3d9CreateTexture g_OrigD3d9CreateTexture = nullptr;

FnD3d9CreateCubeTexture g_OrigD3d9CreateCubeTexture = nullptr;

// A D3D9Ex device has no managed pool, which RP9 uses for textures: they become dynamic textures
// in the default pool.
HRESULT __stdcall HookD3d9CreateTexture(IDirect3DDevice9* self, UINT w, UINT h, UINT levels,
                                        DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                        IDirect3DTexture9** outTex, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateTexture(self, w, h, levels, usage, fmt, pool, outTex, shared);
}

HRESULT __stdcall HookD3d9CreateCubeTexture(IDirect3DDevice9* self, UINT edge, UINT levels,
                                            DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                            IDirect3DCubeTexture9** outCube, HANDLE* shared) {
    if (pool == D3DPOOL_MANAGED) {
        usage |= D3DUSAGE_DYNAMIC;
        pool = D3DPOOL_DEFAULT;
    }
    return g_OrigD3d9CreateCubeTexture(self, edge, levels, usage, fmt, pool, outCube, shared);
}

void PatchDeviceVtableFor9Ex(IDirect3DDevice9* dev) {
    if (!dev) {
        return;
    }
    void** vtbl = *reinterpret_cast<void***>(dev);
    if (!vtbl || vtbl[23] == reinterpret_cast<void*>(&HookD3d9CreateTexture)) {
        return;
    }
    g_OrigD3d9CreateTexture = reinterpret_cast<FnD3d9CreateTexture>(vtbl[23]);
    g_OrigD3d9CreateCubeTexture = reinterpret_cast<FnD3d9CreateCubeTexture>(vtbl[25]);
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[23], 3 * sizeof(void*), PAGE_READWRITE, &oldProt)) {
        vtbl[23] = reinterpret_cast<void*>(&HookD3d9CreateTexture);
        vtbl[25] = reinterpret_cast<void*>(&HookD3d9CreateCubeTexture);
        DWORD dummy = 0;
        VirtualProtect(&vtbl[23], 3 * sizeof(void*), oldProt, &dummy);
    }
}

HRESULT __stdcall HookD3d9CreateDevice(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                       HWND focusWnd, DWORD behaviorFlags,
                                       D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    if (pp != nullptr && g_VirtualClock && !g_Config.virtualClockPaced) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigD3d9CreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    if (SUCCEEDED(hr) && outDev && *outDev) {
        PatchDeviceVtableFor9Ex(*outDev);
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"d3d9ex_create_device\",\"hr\":\"0x%08lX\",\"adapter\":%u,\"dev_type\":%d,"
                  "\"behavior\":\"0x%08lX\",\"windowed\":%d,\"width\":%u,\"height\":%u,\"format\":%d,"
                  "\"swap_effect\":%d",
                  static_cast<unsigned long>(hr), adapter, static_cast<int>(devType),
                  static_cast<unsigned long>(behaviorFlags), pp ? pp->Windowed : -1,
                  pp ? pp->BackBufferWidth : 0u, pp ? pp->BackBufferHeight : 0u,
                  pp ? static_cast<int>(pp->BackBufferFormat) : 0,
                  pp ? static_cast<int>(pp->SwapEffect) : 0);
    WriteLogLine(msg);
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9(UINT sdkVersion) {
    if (!g_PfnDirect3DCreate9Ex) {
        return nullptr;
    }
    IDirect3D9Ex* ex = nullptr;
    const HRESULT hr = g_PfnDirect3DCreate9Ex(sdkVersion, &ex);
    if (FAILED(hr) || !ex) {
        return nullptr;
    }
    IDirect3D9* base = static_cast<IDirect3D9*>(ex);
    void** vtbl = *reinterpret_cast<void***>(base);
    if (vtbl && vtbl[16] != reinterpret_cast<void*>(&HookD3d9CreateDevice)) {
        g_OrigD3d9CreateDevice = reinterpret_cast<FnD3d9CreateDevice>(vtbl[16]);
        DWORD oldProt = 0;
        if (VirtualProtect(&vtbl[16], sizeof(void*), PAGE_READWRITE, &oldProt)) {
            vtbl[16] = reinterpret_cast<void*>(&HookD3d9CreateDevice);
            DWORD dummy = 0;
            VirtualProtect(&vtbl[16], sizeof(void*), oldProt, &dummy);
        }
    }
    return base;
}

IDirect3D9* WINAPI HookDirect3DCreate9Null(UINT /*sdkVersion*/) {
    return new nulld3d9::NullDirect3D9();
}

// virtual_clock_pace = none on a D3D9 display: the device presents at once instead of on the
// vertical blank, so frames are not held to the display's refresh rate.
using FnD3d9Reset = HRESULT(__stdcall*)(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp);

constexpr size_t kD3d9CreateDeviceSlot = 16;

constexpr size_t kD3d9DeviceResetSlot = 16;

FnDirect3DCreate9 g_PfnDirect3DCreate9 = nullptr;

FnD3d9CreateDevice g_OrigImmediateCreateDevice = nullptr;

FnD3d9Reset g_OrigImmediateReset = nullptr;

// log_present = true: every CreateDevice and Reset is logged as `present_params` (call, result,
// windowed, size, presentation interval as RP9 asked for it and as passed on, swap effect,
// multisample type and quality, flags, back buffer count, and the refresh rate of the monitor the
// device window is on).
bool g_PresentForceImmediate = false;

unsigned int MonitorRefreshOf(HWND hwnd) {
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXA info = {};
    info.cbSize = sizeof(info);
    if (monitor == nullptr || !GetMonitorInfoA(monitor, &info)) {
        return 0;
    }
    DEVMODEA mode = {};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        return 0;
    }
    return mode.dmDisplayFrequency;
}

void LogPresentParams(const char* call, HRESULT hr, const D3DPRESENT_PARAMETERS* pp, UINT askedInterval) {
    if (!g_Config.logPresent) {
        return;
    }
    char msg[480];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"present_params\",\"call\":\"%s\",\"hr\":\"0x%08lX\",\"windowed\":%d,\"width\":%u,"
                  "\"height\":%u,\"interval_asked\":\"0x%08X\",\"interval\":\"0x%08X\",\"refresh\":%u,"
                  "\"swap_effect\":%u,\"multisample\":%u,\"multisample_quality\":%lu,\"flags\":\"0x%08lX\","
                  "\"back_buffers\":%u,\"monitor_refresh\":%u,\"frame\":%d",
                  call, static_cast<unsigned long>(hr), pp ? pp->Windowed : -1, pp ? pp->BackBufferWidth : 0u,
                  pp ? pp->BackBufferHeight : 0u, askedInterval, pp ? pp->PresentationInterval : 0u,
                  pp ? pp->FullScreen_RefreshRateInHz : 0u, pp ? static_cast<unsigned>(pp->SwapEffect) : 0u,
                  pp ? static_cast<unsigned>(pp->MultiSampleType) : 0u, pp ? pp->MultiSampleQuality : 0ul,
                  pp ? pp->Flags : 0ul, pp ? pp->BackBufferCount : 0u,
                  pp ? MonitorRefreshOf(pp->hDeviceWindow) : 0u, g_TotalFrames);
    WriteLogLine(msg);
    CountGameEvent(std::string("present_params.") + call);
}

HRESULT __stdcall HookD3d9ResetImmediate(IDirect3DDevice9* self, D3DPRESENT_PARAMETERS* pp) {
    const UINT asked = pp != nullptr ? pp->PresentationInterval : 0u;
    if (pp != nullptr && g_PresentForceImmediate) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr = g_OrigImmediateReset(self, pp);
    LogPresentParams("reset", hr, pp, asked);
    return hr;
}

HRESULT __stdcall HookD3d9CreateDeviceImmediate(IDirect3D9* self, UINT adapter, D3DDEVTYPE devType,
                                                HWND focusWnd, DWORD behaviorFlags,
                                                D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** outDev) {
    const UINT asked = pp != nullptr ? pp->PresentationInterval : 0u;
    if (pp != nullptr && g_PresentForceImmediate) {
        pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    const HRESULT hr =
        g_OrigImmediateCreateDevice(self, adapter, devType, focusWnd, behaviorFlags, pp, outDev);
    LogPresentParams("create", hr, pp, asked);
    if (SUCCEEDED(hr) && outDev != nullptr && *outDev != nullptr) {
        ReplaceVtableSlot(*outDev, kD3d9DeviceResetSlot, reinterpret_cast<void*>(&HookD3d9ResetImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateReset));
    }
    return hr;
}

IDirect3D9* WINAPI HookDirect3DCreate9Immediate(UINT sdkVersion) {
    IDirect3D9* d3d = g_PfnDirect3DCreate9(sdkVersion);
    if (d3d != nullptr) {
        ReplaceVtableSlot(d3d, kD3d9CreateDeviceSlot, reinterpret_cast<void*>(&HookD3d9CreateDeviceImmediate),
                          reinterpret_cast<void**>(&g_OrigImmediateCreateDevice));
    }
    return d3d;
}

}  // namespace

void ReplaceVtableSlot(void* object, size_t slot, void* replacement, void** original) {
    void** vtbl = *static_cast<void***>(object);
    if (vtbl == nullptr || vtbl[slot] == replacement) {
        return;
    }
    DWORD oldProt = 0;
    if (VirtualProtect(&vtbl[slot], sizeof(void*), PAGE_READWRITE, &oldProt)) {
        *original = vtbl[slot];
        vtbl[slot] = replacement;
        DWORD dummy = 0;
        VirtualProtect(&vtbl[slot], sizeof(void*), oldProt, &dummy);
    }
}

// Picks what RP9.dll's Direct3DCreate9 returns, before RP9.dll calls it:
// - "d3d9": legacy Direct3DCreate9 has a HAL adapter (an interactive desktop); left untouched.
// - "d3d9ex": legacy D3D9 reports no HAL device but Direct3DCreate9Ex has an adapter;
//   Direct3DCreate9 returns the D3D9Ex object (HookDirect3DCreate9).
// - "null": no D3D9 adapter at all (a disconnected session has no display output, so both
//   report none); Direct3DCreate9 returns nulld3d9::NullDirect3D9 and nothing is drawn.
void SelectRenderDevice() {
    static bool checked = false;
    if (checked) {
        return;
    }
    checked = true;
    if (g_OriginalClient) {
        return;
    }
    HMODULE d3d9 = GetModuleHandleA("d3d9.dll");
    if (!d3d9) {
        d3d9 = LoadLibraryA("d3d9.dll");
    }
    HMODULE rp9 = GetModuleHandleA("RP9.dll");
    if (!d3d9 || !rp9) {
        return;
    }
    auto pfnCreate9 = reinterpret_cast<FnDirect3DCreate9>(GetProcAddress(d3d9, "Direct3DCreate9"));
    auto pfnCreate9Ex =
        reinterpret_cast<FnDirect3DCreate9Ex>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
    if (!pfnCreate9) {
        return;
    }
    IDirect3D9* legacy = pfnCreate9(D3D_SDK_VERSION);
    UINT legacyAdapters = 0;
    HRESULT capsHr = E_FAIL;
    if (legacy) {
        legacyAdapters = legacy->GetAdapterCount();
        D3DCAPS9 caps = {};
        capsHr = legacy->GetDeviceCaps(0, D3DDEVTYPE_HAL, &caps);
        legacy->Release();
    }

    HRESULT exHr = E_NOTIMPL;
    UINT exAdapters = 0;
    const char* mode = "d3d9";
    bool presentImmediately = false;
    if (g_Config.forceNullDevice) {
        // render_device = null: the null device whatever the session offers.
        if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    } else if (SUCCEEDED(capsHr) && g_VirtualClock && !g_Config.virtualClockPaced) {
        g_PfnDirect3DCreate9 = pfnCreate9;
        g_PresentForceImmediate = true;
        presentImmediately = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                            reinterpret_cast<void*>(&HookDirect3DCreate9Immediate));
    } else if (SUCCEEDED(capsHr) && g_Config.logPresent) {
        g_PfnDirect3DCreate9 = pfnCreate9;
        PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9", reinterpret_cast<void*>(&HookDirect3DCreate9Immediate));
    }
    if (FAILED(capsHr) && !g_NullRenderDevice) {
        IDirect3D9Ex* ex = nullptr;
        if (pfnCreate9Ex) {
            exHr = pfnCreate9Ex(D3D_SDK_VERSION, &ex);
        }
        if (SUCCEEDED(exHr) && ex) {
            exAdapters = ex->GetAdapterCount();
            ex->Release();
        }
        if (exAdapters > 0) {
            g_PfnDirect3DCreate9Ex = pfnCreate9Ex;
            mode = PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9))
                       ? "d3d9ex"
                       : "d3d9";
        } else if (PatchModuleIat(rp9, "d3d9.dll", "Direct3DCreate9",
                                  reinterpret_cast<void*>(&HookDirect3DCreate9Null))) {
            g_NullRenderDevice = true;
            mode = "null";
        }
    }
    char msg[320];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"render_device\",\"mode\":\"%s\",\"legacy_adapters\":%u,"
                  "\"legacy_caps_hr\":\"0x%08lX\",\"d3d9ex_hr\":\"0x%08lX\",\"d3d9ex_adapters\":%u,"
                  "\"present_immediately\":%s",
                  mode, legacyAdapters, static_cast<unsigned long>(capsHr),
                  static_cast<unsigned long>(exHr), exAdapters, presentImmediately ? "true" : "false");
    WriteLogLine(msg);
}

// ---------------------------------------------------------------------------
// DACOM DirectX9 wrapper factory
// ---------------------------------------------------------------------------
//
// The probe registers a DACOM factory of its own under the name DirectX9, with a higher priority
// than the one of RP9.dll. When the game creates its pipeline, the wrapper calls RP9's factory and
// hooks the vtable of the pipeline it gets. In the original client the name is
// DirectX8 and the DLL RP8.dll (InstallOriginalPipelineHooks).

ProbeDirectX9Factory g_ProbeFactory;

int __cdecl FindOriginalDirectX9Cb(IDAComponent* factory, const char* /*name*/,
                                   unsigned long /*priority*/, void* /*context*/) {
    if (factory && factory != static_cast<IDAComponent*>(&g_ProbeFactory)) {
        factory->QueryInterface("1.11_IComponentFactory",
                                reinterpret_cast<void**>(&g_OrigDirectX9Factory));
        if (g_OrigDirectX9Factory) {
            return 0;  // stop walk
        }
    }
    return 1;
}

}  // namespace probe
