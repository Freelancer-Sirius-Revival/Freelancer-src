// The render pipeline's state caches: the light manager with its light records, index pool
// and dirty list, the render-state cache, the transform cache, the device-state caches and
// the stream cache. The classes are declared in RP9Internal.h.
//
// Retail: rp8.dll, Src\RenderPipeline\StateCache.cpp.

#include "RP9Internal.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

// Constants local to this file.
namespace
{
    // The D3D light indices the pool holds at start, and the indices it grows by when all are
    // handed out.
    constexpr unsigned int LIGHT_INDEX_POOL_INITIAL_SIZE = 0x40;
    constexpr unsigned int LIGHT_INDEX_POOL_GROWTH = 0x10;
    // Rp9LightRecord::D3DIndex of a record without a D3D light index.
    constexpr int NO_LIGHT_INDEX = -1;
    // Rp9LightRecord::Generation of a record that was never queued.
    constexpr long LIGHT_NEVER_QUEUED = -1;
    // Rp9RenderStateEntry::Generation of a state that was never queued.
    constexpr unsigned long RENDER_STATE_NEVER_QUEUED = 0xFFFFFFFF;
} // namespace

// Types and helpers local to this file.
namespace
{
    // IDirect3DDevice8::GetTextureStageState with a D3D8 type number.
    HRESULT Rp9GetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                             DWORD* out)
    {
        D3DSAMPLERSTATETYPE sampler;
        if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
            return device->GetSamplerState(stage, sampler, out);
        return device->GetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), out);
    }

    // IDirect3DDevice8::SetRenderState with a D3D8 state number. States D3D9 kept are sent as
    // they are (same numbers, same value encodings, D3DORDER_* = D3DDEGREE_*); the six D3D9
    // dropped are translated here.
    HRESULT Rp9SendRenderState(IDirect3DDevice9* device, unsigned int d3D8State, unsigned long value,
                               int depthBiasZBits)
    {
        switch (d3D8State)
        {
        case D3D8_RS_LINE_PATTERN:
        case D3D8_RS_Z_VISIBLE:
            // RP9-GAP: no D3D9 counterpart (D3D9 removed line patterns; ZVISIBLE was already
            // unsupported by D3D8 drivers). The value lives in the cache only and counts as set.
            return D3D_OK;
        case D3D8_RS_EDGE_ANTIALIAS:
            // D3D9 renamed D3DRS_EDGEANTIALIAS to D3DRS_ANTIALIASEDLINEENABLE (both: antialias
            // lines, BOOL).
            return device->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, value);
        case D3D8_RS_Z_BIAS:
        {
            // RP9-GAP (the one approximation): D3D8 ZBIAS is an integer 0..16 whose unit is
            // driver-defined; D3D9 DEPTHBIAS is a float added to the [0,1] depth. One ZBIAS
            // step is taken as one step of the depth buffer, 2^-ZBits (16-bit Z: 1/65536,
            // 24-bit Z: 1/16777216), negated because a larger ZBIAS pulls geometry towards the
            // viewer while a positive DEPTHBIAS pushes it away. ZBits is the auto depth format's
            // depth width (m_Mode.DepthBpp, set by CreateBuffers).
            const float bias = (float)(-(double)(LONG)value * ldexp(1.0, -depthBiasZBits));
            return device->SetRenderState(D3DRS_DEPTHBIAS, BitCast<DWORD>(bias));
        }
        case D3D8_RS_SOFTWARE_VERTEX_PROCESSING:
            // D3D9 moved the switch out of the render states. Like D3D8 it is only meaningful
            // on a D3DCREATE_MIXED_VERTEXPROCESSING device, which RP9 creates exactly when RP8
            // does (MIXED_VERTEXPROCESSING in the INI).
            // RP9-GAP: on a non-mixed device the D3D9 runtime may return a different HRESULT
            // than D3D8's SetRenderState did; a failure only leaves the cache's device copy
            // unchanged, as in RP8.
            return device->SetSoftwareVertexProcessing(value != 0 ? TRUE : FALSE);
        case D3D8_RS_PATCH_SEGMENTS:
        {
            // D3D9 replaced D3DRS_PATCHSEGMENTS (float segments per N-patch edge) with
            // SetNPatchMode(float).
            return device->SetNPatchMode(BitCast<float>(value));
        }
        default:
            return device->SetRenderState((D3DRENDERSTATETYPE)(d3D8State), value);
        }
    }

    // ---- light state ----
    //
    // One record per light handle. Its destructor (also run by the map's erase) returns the D3D
    // index to the pool.
    struct Rp9LightRecord
    {
        unsigned char Enabled;     // LightEnable state last committed to the device
        unsigned char WantEnabled; // state asked for by SetLightEnable
        unsigned char DataDirty;   // Data must be resent with SetLight at the next flush
        long Generation;            // manager generation the record was queued in
        int D3DIndex;               // D3D light index from the pool, or NO_LIGHT_INDEX
        const D3DLIGHT8* Data;      // light data (AddLight passes the handle itself)
        ~Rp9LightRecord();
    };

    // The three globals in static-initializer order, so they are destroyed in reverse: the map
    // first (its records hand their indices back to the still-live pool), then the dirty list,
    // then the pool.
    // The free-index pool.
    std::vector<int> s_LightIndexPool(LIGHT_INDEX_POOL_INITIAL_SIZE, 0);
    // Pool entries handed out, and the next never-used D3D index.
    unsigned int s_LightIndexUsed = 0;
    unsigned int s_LightIndexNext = 0;
    // Records queued for the next flush.
    std::vector<Rp9LightRecord*> s_DirtyLights;
    // map<handle, record> (keys compared unsigned).
    std::map<unsigned long, Rp9LightRecord> s_LightRecords;

    // Take an index from the pool, growing it by LIGHT_INDEX_POOL_GROWTH (with a warning) when
    // full.
    // Retail: 0x06d2c553
    int LightIndexAlloc()
    {
        const unsigned int size = (unsigned int)(s_LightIndexPool.size());
        if (s_LightIndexUsed >= size)
        {
            const unsigned int newSize = size + LIGHT_INDEX_POOL_GROWTH;
            s_LightIndexPool.resize(newSize, 0);
            char text[0x2000];
            _snprintf(text, sizeof(text), " exceeded 64 allocated lights. now at: %d",
                      (int)newSize);
            text[sizeof(text) - 1] = '\0';
            Rp9Fdump(FDUMP_WARNING, __LINE__, "WARNING", text, __FILE__);
        }
        if (s_LightIndexUsed >= s_LightIndexNext)
        {
            s_LightIndexPool[s_LightIndexUsed] = (int)s_LightIndexNext;
            ++s_LightIndexNext;
        }
        const int index = s_LightIndexPool[s_LightIndexUsed];
        ++s_LightIndexUsed;
        return index;
    }

    // Retail: 0x06d2c7a2
    void LightIndexFree(int index)
    {
        --s_LightIndexUsed;
        s_LightIndexPool[s_LightIndexUsed] = index;
    }

    Rp9LightRecord::~Rp9LightRecord()
    {
        if (D3DIndex != NO_LIGHT_INDEX)
            LightIndexFree(D3DIndex);
    }

    // The record of a handle, or null.
    Rp9LightRecord* LightFind(unsigned long handle)
    {
        std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.find(handle);
        if (it == s_LightRecords.end())
            return nullptr;
        return &it->second;
    }

    // Queue a record for the next flush once per generation, and only when
    // its enable state changes or it is on with data to resend.
    // Retail: 0x06d2be34
    void LightQueueDirty(Rp9LightManager* manager, Rp9LightRecord* record)
    {
        if (record->Generation == manager->GetGeneration())
            return;
        if (record->Enabled == record->WantEnabled)
        {
            if (record->WantEnabled == 0)
                return;
            if (record->DataDirty == 0)
                return;
        }
        const size_t count = s_DirtyLights.size();
        s_DirtyLights.resize(count + 1, nullptr);
        s_DirtyLights[count] = record;
        record->Generation = manager->GetGeneration();
    }
} // namespace

void Rp9LightManager::Initialize()
{
    m_Generation = 0;
    m_EnabledCount = 0;
    s_DirtyLights.reserve(LIGHT_INDEX_POOL_INITIAL_SIZE);
}

// Only a new record borrows the caller's light data. Reusing a handle keeps its existing data.
int Rp9LightManager::FindOrCreate(unsigned long handle, const D3DLIGHT8* data)
{
    Rp9LightRecord record;
    record.Enabled = 0;
    record.WantEnabled = 0;
    record.DataDirty = 0;
    record.Generation = LIGHT_NEVER_QUEUED;
    record.D3DIndex = NO_LIGHT_INDEX;
    record.Data = data;
    std::pair<std::map<unsigned long, Rp9LightRecord>::iterator, bool> result =
        s_LightRecords.insert(std::pair<unsigned long, Rp9LightRecord>(handle, record));
    if (result.second)
    {
        result.first->second.D3DIndex = LightIndexAlloc();
        if (data != nullptr)
            result.first->second.DataDirty = 1;
    }
    return result.first->second.D3DIndex;
}

// Leave a hole in the queue so the remaining lights flush in order.
bool Rp9LightManager::Remove(unsigned long handle)
{
    std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.find(handle);
    if (it == s_LightRecords.end())
        return false;
    Rp9LightRecord* record = &it->second;
    const int count = (int)(s_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        if (s_DirtyLights[index] != record)
            continue;

        if (record->Enabled != 0)
            --m_EnabledCount;
        s_DirtyLights[index] = nullptr;
        break;
    }
    s_LightRecords.erase(it);
    return true;
}

unsigned char Rp9LightManager::GetEnable(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "light not found", __FILE__);
        return 0;
    }
    return record->WantEnabled;
}

bool Rp9LightManager::Update(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "light not found", __FILE__);
        return false;
    }
    record->DataDirty = 1;
    LightQueueDirty(this, record);
    return true;
}

// Enabling an unknown light reserves an index even before the caller supplies light data.
bool Rp9LightManager::SetEnable(unsigned long handle, int enable)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        if (enable == 0)
            return true;
        FindOrCreate(handle, nullptr);
        record = LightFind(handle);
    }
    record->WantEnabled = enable != 0 ? 1 : 0;
    LightQueueDirty(this, record);
    return true;
}

// Keep the requested lights across a device reset and mark their stored data for resubmission.
void Rp9LightManager::Reset()
{
    s_DirtyLights.clear();
    m_Generation = 0;
    m_EnabledCount = 0;
    for (std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.begin();
         it != s_LightRecords.end(); ++it)
    {
        Rp9LightRecord* record = &it->second;
        if (record->Data != nullptr)
            record->DataDirty = 1;
        if (record->WantEnabled != 0)
        {
            record->Enabled = 0;
            LightQueueDirty(this, record);
        }
    }
}

// Send changed data before enabling each light. The first failure discards the rest of the queue.
HRESULT Rp9LightManager::Flush(IDirect3DDevice9* device)
{
    HRESULT result = D3D_OK;
    const int count = (int)(s_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        Rp9LightRecord* record = s_DirtyLights[index];
        if (record == nullptr)
            continue;
        const unsigned char wasEnabled = record->Enabled;
        HRESULT hr = D3D_OK;
        if (record->DataDirty != 0 && record->WantEnabled != 0)
        {
            record->DataDirty = 0;
            hr = device->SetLight((DWORD)record->D3DIndex, record->Data);
        }
        if (record->WantEnabled != record->Enabled && hr >= 0)
        {
            hr = device->LightEnable((DWORD)record->D3DIndex,
                                     (BOOL)record->WantEnabled);
            if (hr >= 0)
                record->Enabled = record->WantEnabled;
        }
        result = hr;
        if (result < 0)
            break;
        if (wasEnabled == record->Enabled)
            continue;

        if (record->Enabled != 0)
            ++m_EnabledCount;
        else
            --m_EnabledCount;
    }
    s_DirtyLights.clear();
    ++m_Generation;
    return result;
}

// Requested states are deferred until Flush; failed device writes leave Cached unchanged.
void Rp9RenderStateCache::Initialize()
{
    for (unsigned int index = 0; index < STATE_COUNT; ++index)
    {
        Rp9RenderStateEntry& entry = m_Entries[index];
        entry.Cached = 0;
        entry.Pending = 0;
        entry.Generation = RENDER_STATE_NEVER_QUEUED;
        entry.Enabled = 1;
    }
    m_Generation = 0;
}

void Rp9RenderStateCache::ResetGeneration()
{
    m_DirtyCount = 0;
    ++m_Generation;
}

// Returns the requested value even when a later device write fails.
unsigned long Rp9RenderStateCache::GetPending(unsigned int stateID) const
{
    return m_Entries[stateID].Pending;
}

// stateID is a D3D8 number; the device receives its D3D9 translation (Rp9SendRenderState), the
// cache keeps the D3D8 value.
HRESULT Rp9RenderStateCache::Apply(IDirect3DDevice9* device, unsigned int stateID,
                                    unsigned long value)
{
    const HRESULT hr = Rp9SendRenderState(device, stateID, value, m_DepthBiasZBits);
    if (SUCCEEDED(hr))
    {
        m_Entries[stateID].Pending = value;
        m_Entries[stateID].Cached = value;
    }
    return hr;
}

// Variables local to this file.
namespace
{
    bool s_RsQueueOverflowReported = false;
} // namespace

// Disabled states ignore requests; the result indicates membership in this generation.
bool Rp9RenderStateCache::MarkDirty(unsigned int stateID, unsigned long value)
{
    Rp9RenderStateEntry& entry = m_Entries[stateID];
    if (entry.Enabled == 0)
        return entry.Generation == m_Generation;

    if (entry.Generation != m_Generation && entry.Cached != value)
    {
        if (m_DirtyCount < STATE_COUNT)
        {
            m_DirtyStates[m_DirtyCount] = stateID;
            ++m_DirtyCount;
            entry.Generation = m_Generation;
        }
        else if (!s_RsQueueOverflowReported)
        {
            s_RsQueueOverflowReported = true;
            Rp9Fdump(FDUMP_ERROR, __LINE__, "ERROR",
                     "critical error: too many renderstate requests", __FILE__);
        }
    }
    entry.Pending = value;
    return entry.Generation == m_Generation;
}

// Apply the last value of each state in first-request order. A failed write does not stop the rest.
void Rp9RenderStateCache::Flush(IDirect3DDevice9* device)
{
    for (unsigned long index = 0; index < m_DirtyCount; ++index)
    {
        const unsigned long stateID = m_DirtyStates[index];
        const Rp9RenderStateEntry& entry = m_Entries[stateID];
        if (entry.Pending != entry.Cached)
            Apply(device, stateID, entry.Pending);
    }
    ResetGeneration();
}

// Submitting the transform clears the apply marker. A failed submission can be retried.
void Rp9TransformCache::Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type)
{
    if (m_Committed != 0)
        return;
    m_ApplyMarker = 0;
    m_Committed = 1;
    const HRESULT hr = device->SetTransform(type, &m_Matrix);
    m_Committed = hr >= 0 ? 1 : 0;
}

// Failed device reads return zero and leave the entry invalid for a later retry.
unsigned long Rp9DeviceStateCaches::ReadTextureStageState(IDirect3DDevice9* device,
                                                         unsigned long stage,
                                                         unsigned long type)
{
    Rp9TextureStageState& entry = TextureStates[stage][type];
    if (entry.Valid != 0)
        return entry.Value;

    const HRESULT hr = Rp9GetStageState(device, stage, type, &entry.Value);
    entry.Valid = hr >= 0 ? 1 : 0;
    if (entry.Valid == 0)
        entry.Value = 0;
    return entry.Value;
}

void Rp9StreamCache::Reset()
{
    Fvf = 0;
    VertexBuffer = nullptr;
    IndexBuffer = nullptr;
    BaseVertex = NO_BASE_VERTEX;
    memset(&Flags, 0, sizeof(Flags));
}

void Rp9StreamCache::SelectVertexStream(Rp9VB* buffer, unsigned long fvf)
{
    if (buffer != VertexBuffer || fvf != Fvf)
    {
        Flags.Dirty = (unsigned char)(Flags.Dirty | STREAM_DIRTY_VERTEX_SOURCE);
        VertexBuffer = buffer;
        Fvf = fvf;
    }
}

void Rp9StreamCache::SelectIndices(Rp9IB* buffer, unsigned int baseVertex)
{
    if (buffer != IndexBuffer || baseVertex != BaseVertex)
    {
        Flags.Dirty = (unsigned char)(Flags.Dirty | STREAM_DIRTY_INDICES);
        IndexBuffer = buffer;
        BaseVertex = baseVertex;
    }
}

// Transpose the rotation and put translation in the last row for Direct3D.
void Rp9TransformCache::StoreAffine(const Transform* xform)
{
    m_Matrix._11 = xform->rotation.e[0][0];
    m_Matrix._21 = xform->rotation.e[0][1];
    m_Matrix._31 = xform->rotation.e[0][2];
    m_Matrix._12 = xform->rotation.e[1][0];
    m_Matrix._22 = xform->rotation.e[1][1];
    m_Matrix._32 = xform->rotation.e[1][2];
    m_Matrix._13 = xform->rotation.e[2][0];
    m_Matrix._23 = xform->rotation.e[2][1];
    m_Matrix._33 = xform->rotation.e[2][2];
    m_Matrix._41 = xform->translation.x;
    m_Matrix._42 = xform->translation.y;
    m_Matrix._43 = xform->translation.z;
    m_Matrix._14 = 0.0f;
    m_Matrix._24 = 0.0f;
    m_Matrix._34 = 0.0f;
    m_Matrix._44 = 1.0f;
    m_Committed = 0;
}

void Rp9TransformCache::LoadAffine(Transform* out) const
{
    out->rotation.e[0][0] = m_Matrix._11;
    out->rotation.e[0][1] = m_Matrix._21;
    out->rotation.e[0][2] = m_Matrix._31;
    out->rotation.e[1][0] = m_Matrix._12;
    out->rotation.e[1][1] = m_Matrix._22;
    out->rotation.e[1][2] = m_Matrix._32;
    out->rotation.e[2][0] = m_Matrix._13;
    out->rotation.e[2][1] = m_Matrix._23;
    out->rotation.e[2][2] = m_Matrix._33;
    out->translation = {m_Matrix._41, m_Matrix._42, m_Matrix._43};
}

void Rp9TransformCache::StoreTransposed(const float* m16)
{
    m_Matrix._11 = m16[0];
    m_Matrix._21 = m16[1];
    m_Matrix._31 = m16[2];
    m_Matrix._41 = m16[3];
    m_Matrix._12 = m16[4];
    m_Matrix._22 = m16[5];
    m_Matrix._32 = m16[6];
    m_Matrix._42 = m16[7];
    m_Matrix._13 = m16[8];
    m_Matrix._23 = m16[9];
    m_Matrix._33 = m16[10];
    m_Matrix._43 = m16[11];
    m_Matrix._14 = m16[12];
    m_Matrix._24 = m16[13];
    m_Matrix._34 = m16[14];
    m_Matrix._44 = m16[15];
    m_Committed = 0;
}

void Rp9TransformCache::LoadTransposed(float* out16) const
{
    out16[0] = m_Matrix._11;
    out16[1] = m_Matrix._21;
    out16[2] = m_Matrix._31;
    out16[3] = m_Matrix._41;
    out16[4] = m_Matrix._12;
    out16[5] = m_Matrix._22;
    out16[6] = m_Matrix._32;
    out16[7] = m_Matrix._42;
    out16[8] = m_Matrix._13;
    out16[9] = m_Matrix._23;
    out16[10] = m_Matrix._33;
    out16[11] = m_Matrix._43;
    out16[12] = m_Matrix._14;
    out16[13] = m_Matrix._24;
    out16[14] = m_Matrix._34;
    out16[15] = m_Matrix._44;
}
