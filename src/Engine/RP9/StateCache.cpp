// The caches of the render pipeline: lights, render states, transforms, texture stages and streams.
//
// Retail: rp8.dll, Src\RenderPipeline\StateCache.cpp.

#include "RP9Internal.h"
#include "Decomp/BitCast.h"
#include "Decomp/TextBuffer.h"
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
    constexpr unsigned int LIGHT_INDEX_POOL_INITIAL_SIZE = 0x40;
    constexpr unsigned int LIGHT_INDEX_POOL_GROWTH = 0x10;
    constexpr int NO_LIGHT_INDEX = -1;
    constexpr long LIGHT_NEVER_QUEUED = -1;
    constexpr unsigned long RENDER_STATE_NEVER_QUEUED = 0xFFFFFFFF;
} // namespace

// Types and helpers local to this file.
namespace
{
    HRESULT Rp9GetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                             DWORD* out)
    {
        D3DSAMPLERSTATETYPE sampler;
        if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
            return device->GetSamplerState(stage, sampler, out);
        return device->GetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), out);
    }

    HRESULT Rp9SendRenderState(IDirect3DDevice9* device, unsigned int d3D8State, unsigned long value,
                               int depthBiasZBits)
    {
        switch (d3D8State)
        {
        case D3D8_RS_LINE_PATTERN:
        case D3D8_RS_Z_VISIBLE:
            // RP9-GAP: Direct3D 9 has no line patterns and no ZVISIBLE. Only the cache keeps the
            // value.
            return D3D_OK;
        case D3D8_RS_EDGE_ANTIALIAS:
            return device->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, value);
        case D3D8_RS_Z_BIAS:
        {
            // RP9-GAP: one step of ZBIAS is taken as one step of the depth buffer. A driver could
            // choose its own step in Direct3D 8. A larger ZBIAS moves towards the viewer, a larger
            // DEPTHBIAS away.
            const float bias = (float)(-(double)(LONG)value * ldexp(1.0, -depthBiasZBits));
            return device->SetRenderState(D3DRS_DEPTHBIAS, BitCast<DWORD>(bias));
        }
        case D3D8_RS_SOFTWARE_VERTEX_PROCESSING:
            // Works only on a device with mixed vertex processing.
            return device->SetSoftwareVertexProcessing(value != 0 ? TRUE : FALSE);
        case D3D8_RS_PATCH_SEGMENTS:
        {
            return device->SetNPatchMode(BitCast<float>(value));
        }
        default:
            return device->SetRenderState((D3DRENDERSTATETYPE)(d3D8State), value);
        }
    }

    // The destructor gives the light index back to the pool.
    struct Rp9LightRecord
    {
        bool Enabled;     // on the device
        bool WantEnabled;
        bool DataDirty;   // Data must be sent again
        long Generation;            // the flush for which the record was last queued
        int D3DIndex;               // light number on the device, or NO_LIGHT_INDEX
        const D3DLIGHT8* Data;      // borrowed
        ~Rp9LightRecord();
    };

    // The order matters: the records are destroyed first, because they give their indices back to
    // the pool.
    std::vector<int> s_LightIndexPool(LIGHT_INDEX_POOL_INITIAL_SIZE, 0);
    // s_LightIndexUsed counts the indices in use; s_LightIndexNext is the next one that was never
    // given out.
    unsigned int s_LightIndexUsed = 0;
    unsigned int s_LightIndexNext = 0;
    std::vector<Rp9LightRecord*> s_DirtyLights;
    std::map<unsigned long, Rp9LightRecord> s_LightRecords;

    // Retail: 0x06d2c553
    int LightIndexAlloc()
    {
        const unsigned int size = (unsigned int)(s_LightIndexPool.size());
        if (s_LightIndexUsed >= size)
        {
            const unsigned int newSize = size + LIGHT_INDEX_POOL_GROWTH;
            s_LightIndexPool.resize(newSize, 0);
            char text[0x2000];
            FormatToBuffer(text, " exceeded 64 allocated lights. now at: %d",
                           (int)newSize);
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

    Rp9LightRecord* LightFind(unsigned long handle)
    {
        std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.find(handle);
        if (it == s_LightRecords.end())
            return nullptr;
        return &it->second;
    }

    // Queues a light once per flush, when it is switched or when it is on and its data changed.
    // Retail: 0x06d2be34
    void LightQueueDirty(Rp9LightManager const* manager, Rp9LightRecord* record)
    {
        if (record->Generation == manager->GetGeneration())
            return;
        if (record->Enabled == record->WantEnabled)
        {
            if (!record->WantEnabled)
                return;
            if (!record->DataDirty)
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

// data is borrowed, and only by a new record.
int Rp9LightManager::FindOrCreate(unsigned long handle, const D3DLIGHT8* data)
{
    Rp9LightRecord record;
    record.Enabled = false;
    record.WantEnabled = false;
    record.DataDirty = false;
    record.Generation = LIGHT_NEVER_QUEUED;
    record.D3DIndex = NO_LIGHT_INDEX;
    record.Data = data;
    std::pair<std::map<unsigned long, Rp9LightRecord>::iterator, bool> result =
        s_LightRecords.insert(std::pair<unsigned long, Rp9LightRecord>(handle, record));
    if (result.second)
    {
        result.first->second.D3DIndex = LightIndexAlloc();
        if (data != nullptr)
            result.first->second.DataDirty = true;
    }
    return result.first->second.D3DIndex;
}

bool Rp9LightManager::Remove(unsigned long handle)
{
    std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.find(handle);
    if (it == s_LightRecords.end())
        return false;
    Rp9LightRecord const* record = &it->second;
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

bool Rp9LightManager::GetEnable(unsigned long handle) const
{
    Rp9LightRecord const* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, __LINE__, "NOTICE", "light not found", __FILE__);
        return false;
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
    record->DataDirty = true;
    LightQueueDirty(this, record);
    return true;
}

// An unknown light is created without data.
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
    record->WantEnabled = enable != 0;
    LightQueueDirty(this, record);
    return true;
}

// For a new device: all lights are sent again.
void Rp9LightManager::Reset()
{
    s_DirtyLights.clear();
    m_Generation = 0;
    m_EnabledCount = 0;
    for (std::map<unsigned long, Rp9LightRecord>::iterator it = s_LightRecords.begin();
         it != s_LightRecords.end(); ++it)
    {
        Rp9LightRecord* record = &it->second;
        // The old number can be the one with which the counter starts again.
        record->Generation = LIGHT_NEVER_QUEUED;
        if (record->Data != nullptr)
            record->DataDirty = true;
        if (record->WantEnabled)
        {
            record->Enabled = false;
            LightQueueDirty(this, record);
        }
    }
}

// The first failure drops the rest of the queue.
HRESULT Rp9LightManager::Flush(IDirect3DDevice9* device)
{
    HRESULT result = D3D_OK;
    const int count = (int)(s_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        Rp9LightRecord* record = s_DirtyLights[index];
        if (record == nullptr)
            continue;
        const bool wasEnabled = record->Enabled;
        HRESULT hr = D3D_OK;
        if (record->DataDirty && record->WantEnabled)
        {
            record->DataDirty = false;
            hr = device->SetLight((DWORD)record->D3DIndex, record->Data);
        }
        if (record->WantEnabled != record->Enabled && hr >= 0)
        {
            hr = device->LightEnable((DWORD)record->D3DIndex,
                                     record->WantEnabled ? TRUE : FALSE);
            if (hr >= 0)
                record->Enabled = record->WantEnabled;
        }
        result = hr;
        if (result < 0)
            break;
        if (wasEnabled == record->Enabled)
            continue;

        if (record->Enabled)
            ++m_EnabledCount;
        else
            --m_EnabledCount;
    }
    s_DirtyLights.clear();
    ++m_Generation;
    return result;
}

void Rp9RenderStateCache::Initialize()
{
    for (unsigned int index = 0; index < STATE_COUNT; ++index)
    {
        Rp9RenderStateEntry& entry = m_Entries[index];
        entry.Cached = 0;
        entry.Pending = 0;
        entry.Generation = RENDER_STATE_NEVER_QUEUED;
        entry.Enabled = true;
    }
    m_Generation = 0;
}

void Rp9RenderStateCache::ResetGeneration()
{
    m_DirtyCount = 0;
    ++m_Generation;
}

unsigned long Rp9RenderStateCache::GetPending(unsigned int stateID) const
{
    return m_Entries[stateID].Pending;
}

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

// False when the state was already queued for this flush or is disabled.
bool Rp9RenderStateCache::MarkDirty(unsigned int stateID, unsigned long value)
{
    Rp9RenderStateEntry& entry = m_Entries[stateID];
    if (!entry.Enabled)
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

// The states are sent in the order of their first request. A failure does not stop the rest.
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

// A failed matrix is sent again with the next call.
void Rp9TransformCache::Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type)
{
    if (m_Committed)
        return;
    m_ApplyMarker = false;
    m_Committed = true;
    const HRESULT hr = device->SetTransform(type, &m_Matrix);
    m_Committed = hr >= 0;
}

// Returns zero when the device cannot be read.
unsigned long Rp9DeviceStateCaches::ReadTextureStageState(IDirect3DDevice9* device,
                                                         unsigned long stage,
                                                         unsigned long type)
{
    Rp9TextureStageState& entry = TextureStates[stage][type];
    if (entry.Valid)
        return entry.Value;

    const HRESULT hr = Rp9GetStageState(device, stage, type, &entry.Value);
    entry.Valid = hr >= 0;
    if (!entry.Valid)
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

// Direct3D matrices are transposed.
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
    m_Committed = false;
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
    m_Committed = false;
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
