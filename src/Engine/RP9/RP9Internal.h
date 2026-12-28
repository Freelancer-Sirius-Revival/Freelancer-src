// Declarations of the render pipeline: CDirectX9, the Direct3D 9 translation of the original
// Direct3D 8 renderer, with its state caches, buffers and adapter records.
//
// Same DACOM interfaces, IIDs and [RenderPipeline] section as rp8.dll; it registers as
// "DirectX9" (RP9_COMPONENT_NAME). Data that leaves the pipeline keeps its D3D8 shape (the adapter record,
// the 10-dword mode blob, D3DLIGHT8 / D3DMATERIAL8, D3D8 render-state and stage numbering).
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp.

#pragma once

#include "SDK/D3D8Min.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DACOM.h"
#include "LuaProfile/LuaProfile.h"
#include "Render/FvfSize.h"
#include "Render/IRenderPipeline.h"
#include "Rp9D3d8Types.h"
#include "WindowGamma.h"

#include <stddef.h>

#include <map>
#include <string>
#include <vector>

static const unsigned int RP9_ABILITY_COUNT = 20;
// The slot BROKEN_MULTITEXTURE holds the usable number of texture stages.
static const unsigned int RP9_PIPELINE_STATE_COUNT = 14;
static const char* const RP9_DEFAULT_SECTION = RP8_DEFAULT_SECTION;

struct Rp9Property
{
    const char* Name;
    int ID;
    unsigned long DefaultValue;
    unsigned long Value;
    bool Enabled;
};

typedef std::map<int, Rp9Property> Rp9PropertyMap;

struct Rp9PipelineStateSlot
{
    unsigned long Value;
    unsigned long FromProfile;
    unsigned long Overridden;
};

struct Rp9AdapterMode
{
    unsigned long PfIndices[2];
};

// The record of GetDeviceInfo. The modes belong to the pipeline and are freed by ShutdownPipeline.
struct Rp9Adapter
{
    Rp9Identifier8 Identifier;
    D3DDISPLAYMODE DisplayMode;
    Rp9Caps8 Caps;
    unsigned long CanRenderWindowed;
    Rp9AdapterMode* Modes;
    unsigned long ModeCount;
};

// A created vertex buffer or one of the pool.
struct Rp9VB
{
    void ReleaseGPU();

    unsigned long Flags;
    unsigned long Fvf;
    unsigned long Count;
    unsigned long Used;    // byte offset of the next dynamic lock
    void* Locked;          // mapped address, null while unlocked
    unsigned long LockStartVertex; // in vertices
    IDirect3DVertexBuffer9* GPU;
};

struct Rp9IB
{
    HRESULT LockRange(unsigned int start, unsigned int count, void** outBits,
                      unsigned int* outStart, bool sysLock);

    unsigned long Flags;
    IDirect3DIndexBuffer9* GPU;
    void* LockedBits;
    unsigned long Cursor;    // next dynamic lock, in 16-bit indices
    unsigned long Capacity;  // number of 16-bit indices
};

// Handles that stand for buffers of the pipeline: the scratch index buffer, and the pooled vertex
// buffer of a format or the selected vertex buffer.
Rp9IB* const SCRATCH_IB = reinterpret_cast<Rp9IB*>((INT_PTR)-1);
Rp9VB* const SHARED_VB = reinterpret_cast<Rp9VB*>((INT_PTR)-1);

enum Rp9SwapFlag
{
    SWAP_FLAG_LOCKABLE_BACKBUFFER = 0x1, // LOCKABLE_BACKBUFFER
    SWAP_FLAG_USE_SYSLOCK = 0x2,         // USE_SYSLOCK
    SWAP_FLAG_HANDLE_SWAP_LOSS = 0x4      // HANDLE_SWAPLOSS
};

enum Rp9DeviceReadyFlag
{
    DEVICE_READY_BUFFERS = 0x1,
    DEVICE_READY_GAMMA_ENABLE = 0x2
};

enum Rp9StreamDirtyFlag : unsigned char
{
    STREAM_DIRTY_VERTEX_SOURCE = 1,
    STREAM_DIRTY_INDICES = 2
};

struct Rp9StreamDirtyFlags
{
    unsigned char Dirty;
};

// Before the first index buffer selection.
static const unsigned int NO_BASE_VERTEX = 0xFFFFFFFF;

struct Rp9StreamCache
{
    void Reset();
    void SelectVertexStream(Rp9VB* buffer, unsigned long fvf);
    void SelectIndices(Rp9IB* buffer, unsigned int baseVertex);

    unsigned long Fvf;
    Rp9VB* VertexBuffer;
    Rp9IB* IndexBuffer;
    unsigned int BaseVertex;
    Rp9StreamDirtyFlags Flags;
};

struct Rp9TextureStageState
{
    unsigned long Value;
    bool Valid;
};

struct Rp9TextureBinding
{
    RpTextureHandle* Handle;
    bool Valid;
};

struct Rp9TransformCache
{
    void Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type);
    void StoreAffine(const Transform* xform);
    void LoadAffine(Transform* xform) const;
    void StoreTransposed(const float* matrix);
    void LoadTransposed(float* matrix) const;

    void SetMatrix(const D3DMATRIX& value) { m_Matrix = value; }
    void ClearCommitted() { m_Committed = false; }
    bool GetApplyMarker() const { return m_ApplyMarker; }
    void MarkApplied() { m_ApplyMarker = true; }

private:
    D3DMATRIX m_Matrix;
    bool m_Committed;
    bool m_ApplyMarker; // set by SetModelview and SetLookat, cleared when the matrix is sent
};

struct Rp9DeviceStateCaches
{
    static const unsigned int STAGE_COUNT = 8;
    static const unsigned int STATE_COUNT = 29;

    // type is a D3D8 number, also for a state that Direct3D 9 keeps in the sampler.
    unsigned long ReadTextureStageState(IDirect3DDevice9* device, unsigned long stage,
                                        unsigned long type);

    Rp9TextureStageState TextureStates[STAGE_COUNT][STATE_COUNT];
    Rp9TextureBinding TextureBindings[STAGE_COUNT];
    Rp9TransformCache TextureTransforms[STAGE_COUNT];
};

struct Rp9PipelineTransforms
{
    Rp9TransformCache View;
    Rp9TransformCache World;
    Rp9TransformCache Projection;
};

// The size of a pixel and the bits of its channels.
struct FormatBits
{
    int Bpp;
    int Red;
    int Green;
    int Blue;
    int Alpha;
};

// The light records are global variables in StateCache.cpp.
struct Rp9LightManager
{
    void Initialize();
    int FindOrCreate(unsigned long handle, const D3DLIGHT8* data);
    bool Remove(unsigned long handle);
    bool GetEnable(unsigned long handle) const;
    bool Update(unsigned long handle);
    bool SetEnable(unsigned long handle, int enable);
    void Reset();
    HRESULT Flush(IDirect3DDevice9* device);

    long GetGeneration() const { return m_Generation; }

private:
    long m_EnabledCount; // on the device
    long m_Generation;   // counts the flushes
};

class CDirectX9;
class MgsdbDatabase;

struct Rp9RenderStateEntry
{
    unsigned long Cached;
    unsigned long Pending;
    unsigned long Generation;
    bool Enabled;
};

// Indexed by the Direct3D 8 state number.
struct Rp9RenderStateCache
{
    static const unsigned int STATE_COUNT = 256;

    void Initialize();
    void ResetGeneration();
    unsigned long GetPending(unsigned int stateID) const;
    HRESULT Apply(IDirect3DDevice9* device, unsigned int stateID, unsigned long value);
    bool MarkDirty(unsigned int stateID, unsigned long value);
    void Flush(IDirect3DDevice9* device);

    Rp9RenderStateEntry const* GetEntries() const { return m_Entries; }
    void DisableEntry(unsigned int stateID) { m_Entries[stateID].Enabled = false; }
    void SetDepthBiasZBits(int value) { m_DepthBiasZBits = value; }

private:
    Rp9RenderStateEntry m_Entries[STATE_COUNT];
    unsigned long m_DirtyStates[STATE_COUNT];
    unsigned long m_DirtyCount;
    unsigned long m_Generation;
    // Depth bits of the depth buffer; the conversion of ZBIAS needs them.
    int m_DepthBiasZBits;
};

class CDirectX9 final
    : public CAggregatedComponent<CDirectX9, IRenderPipeline, IVertexBufferManager, IRPDraw, IRPIndexBuffer,
                                  IRPVertexBuffer, IGammaControl, IRPTexture, IAggregateComponent>
{
public:
    CDirectX9();
    ~CDirectX9();

    // The eight interfaces of the class.
    IDAComponent* FindInterface(const char* iid);

    // Takes the section name from the descriptor's Value.
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);

    Genresult DACOM_API Startup(const char* sectionName) override;
    Genresult DACOM_API ShutdownPipeline() override;
    Genresult DACOM_API SetPipelineState(int id, int value) override;
    Genresult DACOM_API GetPipelineState(int id, int* out) override;
    Genresult DACOM_API GetDeviceInfo(Rp9Adapter* adapterOut) override;
    Genresult DACOM_API QueryDeviceAbility(unsigned int index, unsigned long* out) override;
    Genresult DACOM_API GetDisplayModeCount(unsigned int* out) override;
    Genresult DACOM_API GetDisplayModeEnum(unsigned int index, PipelineDisplayMode* out) override;
    Genresult DACOM_API SelectMode(const RenderMode* mode, unsigned int* outIndex) override;
    Genresult DACOM_API CreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* outMode) override;
    Genresult DACOM_API GetModeBlob(unsigned long* outAdapter, RenderMode* outMode) override;
    Genresult DACOM_API DestroyGPUResources() override;
    Genresult DACOM_API ClearBuffers(unsigned long flags, const void* rects) override;
    Genresult DACOM_API SwapBuffers() override;
    Genresult DACOM_API LockBuffer(RpLockedSurface* out) override;
    Genresult DACOM_API UnlockBuffer() override;
    Genresult DACOM_API SetViewportRect(int x, int y, int w, int h) override;
    Genresult DACOM_API GetViewportRect(int* outX, int* outY, int* outW, int* outH) override;
    Genresult DACOM_API SetDepthRange(float minZ, float maxZ) override;
    Genresult DACOM_API GetDepthRange(float* outMinZ, float* outMaxZ) override;
    Genresult DACOM_API SetWindow(HWND hwnd, int x, int y, int w, int h) override;
    Genresult DACOM_API GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                  int* outH) override;
    Genresult DACOM_API SetWorld(const Transform* m12) override;
    Genresult DACOM_API GetWorld(Transform* out12) override;
    Genresult DACOM_API SetView(const Transform* m12) override;
    Genresult DACOM_API GetView(Transform* out12) override;
    Genresult DACOM_API SetModelview(const Transform* m12) override;
    Genresult DACOM_API GetModelview(Transform* out12) override;
    Genresult DACOM_API SetProjection(const float* m16) override;
    Genresult DACOM_API GetProjection(float* out16) override;
    Genresult DACOM_API SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                  float atZ, float upX, float upY, float upZ) override;
    Genresult DACOM_API SetOrtho(float left, float right, float bottom, float top,
                                 float nearPlane, float farPlane) override;
    Genresult DACOM_API SetPerspective(float halfFovYDeg, float aspect, float nearPlane,
                                       float farPlane) override;
    Genresult DACOM_API SetLight(void* handle, const D3DLIGHT8* light) override;
    Genresult DACOM_API DestroyLight(void* handle) override;
    Genresult DACOM_API GetLight(void const* handle, D3DLIGHT8* outLight) override;
    Genresult DACOM_API SetLightEnable(void* handle, int enable) override;
    Genresult DACOM_API GetLightEnable(void const* handle, int* outEnable) override;
    Genresult DACOM_API SetMaterial(const D3DMATERIAL8* material) override;
    Genresult DACOM_API GetMaterial(D3DMATERIAL8* material) override;
    Genresult DACOM_API CreateTexture(int width, int height, unsigned int const* format,
                                      unsigned int levels, unsigned int flags,
                                      RpTextureHandle** outHandle) override;
    Genresult DACOM_API DestroyTexture(RpTextureHandle* handle) override;
    Genresult DACOM_API IsTexture(RpTextureHandle const* handle) override;
    Genresult DACOM_API LockTexture(RpTextureHandle* handle, int level, RpLockedSurface* out) override;
    Genresult DACOM_API UnlockTexture(RpTextureHandle* handle, int level) override;
    Genresult DACOM_API GetTextureFormat(RpTextureHandle const* handle, int* outFormat) override;
    Genresult DACOM_API GetTextureDim(RpTextureHandle const* handle, unsigned int* outW, unsigned int* outH,
                                      int* outLevels) override;
    Genresult DACOM_API SetTextureLevelData(RpTextureHandle* handle, int level, int srcW, int srcH,
                                            unsigned int pitch, unsigned int const* srcFormat,
                                            const void* pixels, void* unused,
                                            void const* palette) override;
    Genresult DACOM_API BlitTexture(RpTextureHandle* dstHandle, int dstLevel, RpTextureHandle const* srcHandle, int srcLevel) override;
    Genresult DACOM_API BeginScene() override;
    Genresult DACOM_API EndScene() override;
    Genresult DACOM_API ResetRenderStatesToDefaults() override;
    Genresult DACOM_API SetRenderState(D3DRENDERSTATETYPE state, int value) override;
    Genresult DACOM_API GetRenderState(D3DRENDERSTATETYPE state, int* out) override;
    Genresult DACOM_API SetTextureStageState(int stage, int type, int value) override;
    Genresult DACOM_API GetTextureStageState(int stage, int type, int* out) override;
    Genresult DACOM_API SetTextureStageTransform(int stage, const float* matrix16) override;
    Genresult DACOM_API GetTextureStageTransform(int stage, float* outMatrix16) override;
    Genresult DACOM_API SetTextureStageTexture(int stage, RpTextureHandle* handle) override;
    Genresult DACOM_API GetTextureStageTexture(int stage, RpTextureHandle** outHandle) override;
    Genresult DACOM_API VerifyState() override;
    Genresult DACOM_API DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                      unsigned int count, void* unused) override;
    Genresult DACOM_API DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                               const void* verts, unsigned int vertCount,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) override;
    Genresult DACOM_API DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                        unsigned int count, void* unused) override;
    Genresult DACOM_API DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                               unsigned int baseVertex, unsigned int numVerts,
                                               const void* indices, unsigned int indexCount,
                                               unsigned long unused) override;
    Genresult DACOM_API AddLight(void* handle) override;
    Genresult DACOM_API RemoveLight(void* handle) override;
    Genresult DACOM_API UpdateLight(void* handle) override;
    Genresult DACOM_API SetWorldN(int worldIndex, const Transform* m12) override;

    Genresult DACOM_API VBMgrReleaseAll() override;
    Genresult DACOM_API LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out) override;
    Genresult DACOM_API UnlockVertexMemory(VertexMemoryLock* out) override;
    Genresult DACOM_API CopyVertexData(void* dest, unsigned int fvf,
                                      const RpVertexSrcDesc* source,
                                      unsigned int startVertex, unsigned int count) override;

    Genresult DACOM_API DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                             unsigned int numVertices, unsigned int startIndex,
                                             unsigned int count) override;

    Genresult DACOM_API CreateIB(unsigned int count, void** out,
                                 unsigned int flags) override;
    Genresult DACOM_API DestroyIB(void** handle) override;
    Genresult DACOM_API ResizeIB(void* handle, unsigned int count) override;
    Genresult DACOM_API CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData, unsigned int count) override;
    Genresult DACOM_API LockIB(void* handle, unsigned int* offset, void** out,
                               unsigned int count) override;
    Genresult DACOM_API UnlockIB(void* handle) override;
    Genresult DACOM_API SelectIB(void* handle, unsigned int baseVertexIndex, unsigned int unusedA,
                                 unsigned int unusedB) override;
    Genresult DACOM_API GetIBCapacity(void* handle, unsigned int* outCapacity) override;
    Genresult DACOM_API IsIBValid(void* handle) override;

    Genresult DACOM_API CreateVB(unsigned int fvf, unsigned int count, void** out,
                                 unsigned int flags) override;
    Genresult DACOM_API DestroyVB(void** handle) override;
    Genresult DACOM_API ResizeVB(void* handle, unsigned int fvf, unsigned int count) override;
    Genresult DACOM_API CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* srcData, unsigned int startVertex, unsigned int count) override;
    Genresult DACOM_API LockVB(void* handle, unsigned int* offset, void** out,
                               unsigned int count) override;
    Genresult DACOM_API UnlockVB(void* handle) override;
    Genresult DACOM_API SelectVB(void* handle) override;
    Genresult DACOM_API GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount) override;
    Genresult DACOM_API IsVBValid(void* handle) override;

    Genresult DACOM_API SetGammaEnable(unsigned char enable) override;
    Genresult DACOM_API GetGammaEnable() const override;
    Genresult DACOM_API SetGammaFunction(unsigned int channelMask, float gamma, float brightness,
                                         float contrast, float bias) override;
    Genresult DACOM_API SetGammaRamp(unsigned int channelMask, const unsigned short* rampData) override;
    Genresult DACOM_API GetGammaRamp(unsigned int channel, unsigned short* outRamp) override;

    Genresult DACOM_API PrintScreen(void const* parentFileSystem, const char* fileName) override;
    Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                    RpTextureHandle** outHandle) override;
    Genresult DACOM_API LoadSurfaceData(RpTextureHandle* handle, int level, unsigned int srcSize,
                                        const void* srcData) override;
    Genresult DACOM_API GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                     const void* srcData) override;
    Genresult DACOM_API LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                    RpTextureHandle** outHandle) override;

    Genresult DACOM_API Initialize() override;

    void FlushDrawState(IDirect3DDevice9* device);
    // Startup and CreateBuffers call it with the device caps, in D3D8 shape. The flag part runs only after the MGSDB database loaded; the ability-map overrides run on
    // every path.
    void ApplyDeviceCaps(const Rp9Caps8* caps);
    void ApplyMgsdbFlags(MgsdbDatabase const* db);
    void ForcePipelineState(int id, unsigned long value);
    void ApplyAbilityOverrides();
    unsigned long QueryVidMem();
    D3DFORMAT PickDepthFormat(D3DFORMAT adapterFormat, D3DFORMAT backBufferFormat, int* wantedZ,
                              int* wantedS);
    bool CheckTextureFormat(unsigned int format, unsigned long usage, D3DRESOURCETYPE rType);
    D3DFORMAT PickBackBufferFormat(D3DFORMAT displayFormat, int bits);
    bool StageOpsSupported(unsigned long stageCount);
    void SetSwapParameters(const RenderMode* desc, D3DPRESENT_PARAMETERS* present);
    D3DMULTISAMPLE_TYPE PickMultiSampleType(D3DFORMAT backBuffer, D3DFORMAT depth, BOOL windowed);
    HRESULT FindDisplayMode(const RenderMode& desc, D3DDISPLAYMODE* outDisplay, int* outIndex);
    HRESULT OpenDevice(HWND hwnd, D3DPRESENT_PARAMETERS* present);
    HRESULT OpenOrResetDevice(HWND hwnd, D3DPRESENT_PARAMETERS* present);
    void StoreDeviceMode(const RenderMode& desc, const D3DPRESENT_PARAMETERS& present, int modeIndex);
    HRESULT CopyBackBuffer(int width, int height, D3DFORMAT format);
    HRESULT CreateScratchIndexBuffer();
    // In the coordinates of the adapter's monitor.
    void GetOutputClientRect(RECT* outRect);
    unsigned int PrimCountFromVerts(unsigned long prim, unsigned int count);
    void EnumAdapters();
    // Return GR_OK when the pipeline is in the needed state, otherwise log the message.
    Genresult NeedStartup(const char* message, const char* file, int line);
    Genresult NeedBuffers(const char* message, const char* file, int line);
    Genresult NeedDeviceLifetime(const char* message, const char* file, int line);
    // False for an id without a slot.
    bool PipelineStateWords(int id, unsigned long** outValue, unsigned long** outFromProfile,
                            unsigned long** outOverridden);
    Rp9IB* ResolveIBHandle(void* handle);
    // Direct3D 8 functions that Direct3D 9 does not have in this form.
    void ReadAdapterIdentifier8(UINT adapter, Rp9Identifier8* out);
    UINT AdapterModeCount(UINT adapter);
    HRESULT EnumAdapterMode(UINT adapter, UINT index, D3DDISPLAYMODE* out);
    // Negates the z row.
    void MulZFlip12(Transform* out12, const Transform* in12);
    void ApplyIdentityTransforms();
    void ApplyDeviceViewport();
    void ApplyDefaultRenderStates();
    void ApplyDefaultTextureStages();
    void ApplyPostDeviceHelpers();
    void UnbindTextureHandle(RpTextureHandle const* handle);
    unsigned int PfIndex(unsigned int format);
    unsigned int PfToD3d(unsigned int format);
    Rp9VB* FindOrInsertPoolVB(unsigned int fvf);
    void GrowPoolVB(Rp9VB* wrapper, unsigned int fvf, unsigned int count);
    void ReleasePoolVbs();
    unsigned long StageCount();
    int PipelineStateValue(int id);

    unsigned int FindPixelFormat(const FormatBits& bits) const;
    unsigned int FormatClassKeyFromPfID(unsigned int pfID);
    void AddFormatToClass(unsigned int key, const FormatBits& bits);
    void AddDefaultFormatClasses();
    void ApplyFormatClassLine(char* line);
    void LoadFormatClasses();

private:
    // The INI section of Startup(nullptr).
    std::string m_SectionName;
    unsigned long m_CreateFlags;
    unsigned long m_SwapFlags;
    IDirect3D9* m_D3D;
    IDirect3DDevice9* m_Device;
    IDirect3DSurface9* m_LockBufferSurf;
    Rp9StreamCache m_StreamCache = {};
    // The inline scratch index-buffer node; the IRPIndexBuffer handle SCRATCH_IB names it.
    Rp9IB m_ScratchIB = {};
    unsigned long m_VidMem;
    // The shared dynamic vertex buffers by FVF.
    std::map<unsigned long, Rp9VB> m_VBPool;
    unsigned long m_VBPoolBytes;
    // Rp9DeviceReadyFlag bits.
    unsigned long m_DeviceReady;
    // The formats of each texture format class, best first. The key is a FOURCC code.
    std::map<unsigned int, std::vector<unsigned int>> m_FormatClasses;
    std::vector<Rp9Adapter> m_Adapters;
    std::vector<std::vector<Rp9AdapterMode>> m_AdapterModes; // for each adapter
    unsigned long m_AdapterIndex;
    unsigned long m_DeviceType;
    std::string m_MgsdbPath;
    unsigned long m_DisplayPfIndex; // display pfenum, the adapter format of format checks
    unsigned long m_BbPfIndex;
    // Saved for recovery. ColorBpp reflects the selected format and SwapFlip keeps the request.
    RenderMode m_Mode = {};
    HWND m_Hwnd;
    int m_WindowX;
    int m_WindowY;
    int m_WindowW;
    int m_WindowH;
    HWND m_WindowOverride;
    Rp9PropertyMap m_PropertyMap;
    Rp9PropertyMap m_AbilityMap;
    Rp9PropertyMap m_RenderStateMap;
    Rp9PropertyMap m_StageStateMaps[Rp9DeviceStateCaches::STAGE_COUNT];
    Rp9PipelineStateSlot m_PipelineStates[RP9_PIPELINE_STATE_COUNT] = {};
    unsigned long m_Ability[RP9_ABILITY_COUNT] = {};
    Rp9RenderStateCache m_RenderStates = {};
    Rp9DeviceStateCaches m_DeviceStates = {};
    Rp9LightManager m_LightManager = {};
    Rp9PipelineTransforms m_Transforms = {};
    D3DVIEWPORT9 m_ViewportCache = {};
    unsigned char m_DepthRangeValid;
    unsigned char m_ViewportRectValid;
    // The buffers that the caller created, for the device reset.
    std::vector<Rp9VB*> m_VertexBuffers;
    std::vector<Rp9IB*> m_IndexBuffers;
    // D3D9 only. D3D8 keeps the BaseVertexIndex of SetIndices as device state; D3D9 takes it as
    // an argument of every DrawIndexedPrimitive. This is the value the last successful flush of
    // the index stream gave the D3D8 device (0 after create/reset, as D3D8's default).
    INT m_DeviceBaseVertex;
    // Draws the picture of a window through the gamma ramp (WindowGamma.h).
    Rp9WindowGamma m_WindowGamma;
};

// The caches keep the Direct3D 8 numbers; only what is sent to the device is translated.

// States that Direct3D 9 does not have. d3d8types.h cannot be included here.
const unsigned int D3D8_RS_LINE_PATTERN = 10;               // D3DRS_LINEPATTERN
const unsigned int D3D8_RS_Z_VISIBLE = 30;                  // D3DRS_ZVISIBLE
const unsigned int D3D8_RS_EDGE_ANTIALIAS = 40;             // D3DRS_EDGEANTIALIAS
const unsigned int D3D8_RS_Z_BIAS = 47;                     // D3DRS_ZBIAS
const unsigned int D3D8_RS_SOFTWARE_VERTEX_PROCESSING = 153; // D3DRS_SOFTWAREVERTEXPROCESSING
const unsigned int D3D8_RS_PATCH_SEGMENTS = 164;            // D3DRS_PATCHSEGMENTS

// False when the state is a texture stage state in Direct3D 9 too.
bool Rp9SamplerStateFromTss(unsigned long d3D8Type, D3DSAMPLERSTATETYPE* out);

// RP9-GAP: the filters FLATCUBIC (4) and GAUSSIANCUBIC (5) are passed on, but Direct3D 9 has none.
HRESULT Rp9SetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                         DWORD value);

void Rp9Fdump(int flags, int line, const char* kind, const char* message,
              const char* file);

// format has one %s, which receives the name of hr.
void FdumpHr(const char* format, HRESULT hr, int line, const char* file);

void FdumpIBCreate(HRESULT hr, unsigned int bytes);

void ReleaseIBGPU(Rp9IB* wrapper);

// 0 for a format id without a descriptor.
unsigned int PixelFormatBitsPerPixel(unsigned int pfID);

void Rp9Caps8FromCaps9(const D3DCAPS9& caps9, Rp9Caps8* out);
