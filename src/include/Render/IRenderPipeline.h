// The interfaces of the renderer. Their numbers are those of Direct3D 8; RP9 translates them for
// Direct3D 9 (docs/architecture/d3d8-to-d3d9-pipeline-rp9.md).
//
// Retail: rp8.dll, IRenderPipeline.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "SDK/D3D8Min.h"
#include "Render/RenderMode.h"

#include <cstddef>

struct IFileSystem;
struct _D3DXIMAGE_INFO;
// Declared in RP9Internal.h.
struct Rp9Adapter;

// A texture or cube map of the pipeline.
struct RpTextureHandle;

// Pitch is in bytes, Format is a TextureFormatIndex.
struct RpLockedSurface
{
    unsigned int Width;
    unsigned int Height;
    int Pitch;
    void* Bits;
    int Format;
};


static const char RP8_DEFAULT_SECTION[] = "RenderPipeline";
static const char RP9_COMPONENT_NAME[] = "DirectX9";


struct IRenderPipeline : IDAComponent
{
    virtual Genresult DACOM_API Startup(const char* sectionName) = 0;
    virtual Genresult DACOM_API ShutdownPipeline() = 0;
    virtual Genresult DACOM_API SetPipelineState(int id, int value) = 0;
    virtual Genresult DACOM_API GetPipelineState(int id, int* out) = 0;
    // The mode array in the record is valid until ShutdownPipeline.
    virtual Genresult DACOM_API GetDeviceInfo(Rp9Adapter* adapterOut) = 0;
    virtual Genresult DACOM_API QueryDeviceAbility(unsigned int index, unsigned long* out) = 0;
    virtual Genresult DACOM_API GetDisplayModeCount(unsigned int* out) = 0;
    virtual Genresult DACOM_API GetDisplayModeEnum(unsigned int index, PipelineDisplayMode* out) = 0;
    // Ignores the refresh rate.
    virtual Genresult DACOM_API SelectMode(const RenderMode* mode, unsigned int* outIndex) = 0;
    virtual Genresult DACOM_API CreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* outMode) = 0;
    // Returns the adapter number too.
    virtual Genresult DACOM_API GetModeBlob(unsigned long* outAdapter, RenderMode* outMode) = 0;
    virtual Genresult DACOM_API DestroyGPUResources() = 0;
    virtual Genresult DACOM_API ClearBuffers(unsigned long flags, const void* rects) = 0;
    virtual Genresult DACOM_API SwapBuffers() = 0;
    virtual Genresult DACOM_API LockBuffer(RpLockedSurface* out) = 0;
    virtual Genresult DACOM_API UnlockBuffer() = 0;
    virtual Genresult DACOM_API SetViewportRect(int x, int y, int w, int h) = 0;
    virtual Genresult DACOM_API GetViewportRect(int* outX, int* outY, int* outW, int* outH) = 0;
    virtual Genresult DACOM_API SetDepthRange(float minZ, float maxZ) = 0;
    virtual Genresult DACOM_API GetDepthRange(float* outMinZ, float* outMaxZ) = 0;
    virtual Genresult DACOM_API SetWindow(HWND hwnd, int x, int y, int w, int h) = 0;
    // outLeft and outRight are the edges, outW and outH the size.
    virtual Genresult DACOM_API GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                          int* outH) = 0;
    virtual Genresult DACOM_API SetWorld(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetWorld(Transform* out12) = 0;
    virtual Genresult DACOM_API SetView(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetView(Transform* out12) = 0;
    // With view-space lights the world matrix gets the Z flip, otherwise the view matrix.
    virtual Genresult DACOM_API SetModelview(const Transform* m12) = 0;
    virtual Genresult DACOM_API GetModelview(Transform* out12) = 0;
    virtual Genresult DACOM_API SetProjection(const float* m16) = 0;
    virtual Genresult DACOM_API GetProjection(float* out16) = 0;
    virtual Genresult DACOM_API SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                          float atZ, float upX, float upY, float upZ) = 0;
    virtual Genresult DACOM_API SetOrtho(float left, float right, float bottom, float top,
                                         float nearPlane, float farPlane) = 0;
    // halfFovYDeg is half the vertical field of view, in degrees.
    virtual Genresult DACOM_API SetPerspective(float halfFovYDeg, float aspect, float nearPlane,
                                             float farPlane) = 0;
    virtual Genresult DACOM_API SetLight(void* handle, const D3DLIGHT8* light) = 0;
    virtual Genresult DACOM_API DestroyLight(void* handle) = 0;
    virtual Genresult DACOM_API GetLight(void const* handle, D3DLIGHT8* outLight) = 0;
    virtual Genresult DACOM_API SetLightEnable(void* handle, int enable) = 0;
    virtual Genresult DACOM_API GetLightEnable(void const* handle, int* outEnable) = 0;
    virtual Genresult DACOM_API SetMaterial(const D3DMATERIAL8* material) = 0;
    virtual Genresult DACOM_API GetMaterial(D3DMATERIAL8* material) = 0;
    virtual Genresult DACOM_API CreateTexture(int width, int height, unsigned int const* format,
                                              unsigned int levels, unsigned int flags,
                                              RpTextureHandle** outHandle) = 0;
    virtual Genresult DACOM_API DestroyTexture(RpTextureHandle* handle) = 0;
    virtual Genresult DACOM_API IsTexture(RpTextureHandle const* handle) = 0;
    // level selects a mip level, or the face of a cube texture.
    virtual Genresult DACOM_API LockTexture(RpTextureHandle* handle, int level, RpLockedSurface* out) = 0;
    virtual Genresult DACOM_API UnlockTexture(RpTextureHandle* handle, int level) = 0;
    virtual Genresult DACOM_API GetTextureFormat(RpTextureHandle const* handle, int* outFormat) = 0;
    // A cube texture reports 6 levels.
    virtual Genresult DACOM_API GetTextureDim(RpTextureHandle const* handle, unsigned int* outW, unsigned int* outH,
                                              int* outLevels) = 0;
    // pitch is in bytes. A level that the setting TEXTURE_LOD leaves out is ignored.
    virtual Genresult DACOM_API SetTextureLevelData(RpTextureHandle* handle, int level, int srcW, int srcH,
                                                    unsigned int pitch, unsigned int const* srcFormat,
                                                    const void* pixels, void* unused,
                                                    void const* palette) = 0;
    // A level of another size is scaled without smoothing.
    virtual Genresult DACOM_API BlitTexture(RpTextureHandle* dstHandle, int dstLevel, RpTextureHandle const* srcHandle, int srcLevel) = 0;
    virtual Genresult DACOM_API BeginScene() = 0;
    virtual Genresult DACOM_API EndScene() = 0;
    virtual Genresult DACOM_API ResetRenderStatesToDefaults() = 0;
    virtual Genresult DACOM_API SetRenderState(D3DRENDERSTATETYPE state, int value) = 0;
    virtual Genresult DACOM_API GetRenderState(D3DRENDERSTATETYPE state, int* out) = 0;
    virtual Genresult DACOM_API SetTextureStageState(int stage, int type, int value) = 0;
    virtual Genresult DACOM_API GetTextureStageState(int stage, int type, int* out) = 0;
    virtual Genresult DACOM_API SetTextureStageTransform(int stage, const float* matrix16) = 0;
    virtual Genresult DACOM_API GetTextureStageTransform(int stage, float* outMatrix16) = 0;
    virtual Genresult DACOM_API SetTextureStageTexture(int stage, RpTextureHandle* handle) = 0;
    virtual Genresult DACOM_API GetTextureStageTexture(int stage, RpTextureHandle** outHandle) = 0;
    // Checks that the device can draw with the current states.
    virtual Genresult DACOM_API VerifyState() = 0;
    virtual Genresult DACOM_API DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                              unsigned int count, void* unused) = 0;
    virtual Genresult DACOM_API DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                       const void* verts, unsigned int vertCount,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    virtual Genresult DACOM_API DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                                unsigned int count, void* unused) = 0;
    virtual Genresult DACOM_API DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                       unsigned int baseVertex, unsigned int numVerts,
                                                       const void* indices,
                                                       unsigned int indexCount,
                                                       unsigned long unused) = 0;
    virtual Genresult DACOM_API AddLight(void* handle) = 0;
    virtual Genresult DACOM_API RemoveLight(void* handle) = 0;
    virtual Genresult DACOM_API UpdateLight(void* handle) = 0;
    virtual Genresult DACOM_API SetWorldN(int worldIndex, const Transform* m12) = 0;
};

// Vertices in separate streams, for CopyVertexData.
struct RpVertexStream
{
    const unsigned char* Base;
    unsigned int ByteSize;           // of one element
    unsigned int Stride;             // bytes from one vertex to the next
    const unsigned long* IndexArray; // one index for each vertex, only with RP_VERTEX_SRC_INDEXED
    unsigned int Count;
};

enum RpVertexSrcFlags
{
    RP_VERTEX_SRC_INTERLEAVED = 2,
    RP_VERTEX_SRC_INDEXED = 4
};

struct RpVertexSrcDesc
{
    unsigned int Flags;
    RpVertexStream Position;
    RpVertexStream Normal;
    RpVertexStream Diffuse;
    RpVertexStream Tex[2];
    unsigned int SrcFvf;
    unsigned int SrcCount;
};

// A vertex buffer handle with the place of the vertices.
struct VBListing
{
    void* VertexBuffer;
    unsigned long Fvf;
    unsigned long BaseVertex;
};

// Vertices is the locked memory.
struct VertexMemoryLock
{
    VBListing Listing;
    void* Vertices;
};

struct IVertexBufferManager : IDAComponent
{
    virtual Genresult DACOM_API VBMgrReleaseAll() = 0;
    // The buffer is shared by all users of the FVF. Listing.BaseVertex is the first locked vertex.
    virtual Genresult DACOM_API LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out) = 0;
    virtual Genresult DACOM_API UnlockVertexMemory(VertexMemoryLock* out) = 0;
    virtual Genresult DACOM_API CopyVertexData(void* dest, unsigned int fvf,
                                              const RpVertexSrcDesc* source,
                                              unsigned int startVertex, unsigned int count) = 0;
};

struct IRPDraw : IDAComponent
{
    // count is the number of indices. SelectIB gives the base vertex.
    virtual Genresult DACOM_API DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                     unsigned int numVertices,
                                                     unsigned int startIndex,
                                                     unsigned int count) = 0;
};

enum RpBufferCreateFlags
{
    RP_BUFFER_DYNAMIC = 1,            // a ring buffer; CreateVB shares it by FVF
    RP_BUFFER_SOFTWARE_PROCESSING = 2
};

struct IRPIndexBuffer : IDAComponent
{
    // flags: RpBufferCreateFlags.
    virtual Genresult DACOM_API CreateIB(unsigned int count, void** out,
                                         unsigned int flags) = 0;
    // Sets the caller's handle to null.
    virtual Genresult DACOM_API DestroyIB(void** handle) = 0;
    virtual Genresult DACOM_API ResizeIB(void* handle, unsigned int count) = 0;
    // *outOffset is in indices.
    virtual Genresult DACOM_API CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData, unsigned int count) = 0;
    // The handle -1 is the scratch index buffer of the pipeline.
    virtual Genresult DACOM_API LockIB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    virtual Genresult DACOM_API UnlockIB(void* handle) = 0;
    virtual Genresult DACOM_API SelectIB(void* handle, unsigned int baseVertexIndex,
                                         unsigned int unusedA, unsigned int unusedB) = 0;
    // In indices.
    virtual Genresult DACOM_API GetIBCapacity(void* handle, unsigned int* outCapacity) = 0;
    virtual Genresult DACOM_API IsIBValid(void* handle) = 0;
};

struct IRPVertexBuffer : IDAComponent
{
    virtual Genresult DACOM_API CreateVB(unsigned int fvf, unsigned int count, void** out,
                                         unsigned int flags) = 0;
    // Sets the caller's handle to null.
    virtual Genresult DACOM_API DestroyVB(void** handle) = 0;
    virtual Genresult DACOM_API ResizeVB(void* handle, unsigned int fvf, unsigned int count) = 0;
    // A buffer that the caller has locked stays locked.
    virtual Genresult DACOM_API CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* srcData, unsigned int startVertex, unsigned int count) = 0;
    virtual Genresult DACOM_API LockVB(void* handle, unsigned int* offset, void** out,
                                       unsigned int count) = 0;
    virtual Genresult DACOM_API UnlockVB(void* handle) = 0;
    virtual Genresult DACOM_API SelectVB(void* handle) = 0;
    virtual Genresult DACOM_API GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount) = 0;
    virtual Genresult DACOM_API IsVBValid(void* handle) = 0;
};

enum RpGammaChannel
{
    RP_GAMMA_RED = 1,
    RP_GAMMA_GREEN = 2,
    RP_GAMMA_BLUE = 4
};

struct IGammaControl : IDAComponent
{
    // Fills the selected channels with clamp(brightness + pow(contrast * x + bias, 1 / gamma), 0,
    // 1), where x runs from 0 to 1.
    virtual Genresult DACOM_API SetGammaFunction(unsigned int channelMask, float gamma,
                                                 float brightness, float contrast,
                                                 float bias) = 0;
    // rampData has 256 entries, which all selected channels receive.
    virtual Genresult DACOM_API SetGammaRamp(unsigned int channelMask,
                                             const unsigned short* rampData) = 0;
    // channel is one RpGammaChannel. outRamp receives 256 entries.
    virtual Genresult DACOM_API GetGammaRamp(unsigned int channel, unsigned short* outRamp) = 0;
    // Only bit 0 counts.
    virtual Genresult DACOM_API SetGammaEnable(unsigned char enable) = 0;
    // GR_OK when enabled, GR_GENERIC when not, GR_INTERFACE_UNSUPPORTED without the ability.
    virtual Genresult DACOM_API GetGammaEnable() const = 0;
};

struct IRPTexture : IDAComponent
{
    // parentFileSystem must be null. Saves the format that the file extension names.
    virtual Genresult DACOM_API PrintScreen(void const* parentFileSystem, const char* fileName) = 0;
    virtual Genresult DACOM_API LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                            RpTextureHandle** outHandle) = 0;
    // srcData is an image file in memory. level selects a mip level, or the face of a cube texture.
    virtual Genresult DACOM_API LoadSurfaceData(RpTextureHandle* handle, int level, unsigned int srcSize,
                                                const void* srcData) = 0;
    virtual Genresult DACOM_API GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                             const void* srcData) = 0;
    // Fails when the device has no cube textures.
    virtual Genresult DACOM_API LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                            RpTextureHandle** outHandle) = 0;
};
