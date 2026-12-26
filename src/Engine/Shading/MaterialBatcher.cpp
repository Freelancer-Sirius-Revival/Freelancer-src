// The material batcher. A submit with a material of [BatchedMaterials] goes into one of two bins,
// which are sorted and drawn at the flush.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#include "MaterialBatcher.h"
#include "Render/Slots.h"
#include "DACOM/ProfileValue.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// Constants local to this file.
namespace
{
    constexpr unsigned long NO_BATCH_BIN = 0xFFFFFFFF;
    const char MATERIAL_BATCHER_SECTION[] = "MaterialBatcher";
    // In bytes; the size without BufferSize in [MaterialBatcher].
    constexpr unsigned long DEFAULT_SCRATCH_SIZE = 0x100000;
    constexpr unsigned long TRIANGLE_CORNERS = 3;
} // namespace

// Retail: 0x06eca5d0
void CMaterialBatcher::ResetScratch()
{
    delete[] m_ScratchBuffer;
    m_ScratchBuffer = nullptr;
    m_ExtraScratch.clear();
    m_BufferSize = 0;
    m_ScratchOffset = 0;
    m_ScratchResetOffset = 0;
}

// Retail: 0x06eca560
void CMaterialBatcher::InitializeScratch(unsigned long size)
{
    ResetScratch();
    if (size != 0)
    {
        m_ScratchBuffer = new unsigned char[size];
        m_BufferSize = size;
    }
    m_ScratchOffset = 0;
    m_ScratchResetOffset = 0;
}

// Retail: 0x06eca620
void* CMaterialBatcher::AllocateScratch(unsigned long size)
{
    if (size > m_BufferSize - m_ScratchOffset)
        return AllocateExtraScratch(size);
    void* const memory = m_ScratchBuffer + m_ScratchOffset;
    m_ScratchOffset += size;
    return memory;
}

void* CMaterialBatcher::AllocateExtraScratch(unsigned long size)
{
    if (!m_ExtraScratchReported)
    {
        m_ExtraScratchReported = true;
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
                "MaterialBatcher: BufferSize in [MaterialBatcher] is too small for this scene\n");
    }
    m_ExtraScratch.emplace_back(new unsigned char[size]);
    return m_ExtraScratch.back().get();
}

// Retail: 0x06eca3d0
unsigned short* CMaterialBatcher::CloneIndices(const unsigned short* source, unsigned long count)
{
    const unsigned long bytes = count * sizeof(unsigned short);
    unsigned short* dest = (unsigned short*)AllocateScratch(bytes);
    if (bytes != 0)
        std::memcpy(dest, source, bytes);
    return dest;
}

// Retail: 0x06eca400
void CMaterialBatcher::CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest,
                                         unsigned long indexCount)
{
    dest.ByteSize = source.ByteSize;
    dest.Stride = source.Stride;
    dest.Count = source.Count;
    if (source.Base != nullptr)
    {
        const unsigned long bytes = source.Count * source.Stride;
        unsigned char* copy = (unsigned char*)AllocateScratch(bytes);
        dest.Base = copy;
        std::memcpy(copy, source.Base, bytes);
    }
    else
        dest.Base = nullptr;
    if (source.IndexArray != nullptr)
    {
        const unsigned long bytes = indexCount * sizeof(unsigned long);
        unsigned long* copy = (unsigned long*)AllocateScratch(bytes);
        dest.IndexArray = copy;
        std::memcpy(copy, source.IndexArray, bytes);
    }
    else
        dest.IndexArray = nullptr;
}

// Retail: 0x06eca4a0
void CMaterialBatcher::CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest)
{
    dest.Flags = source.Flags;
    dest.SrcFvf = source.SrcFvf;
    dest.SrcCount = source.SrcCount;
    CloneVertexStream(source.Position, dest.Position, source.SrcCount);
    CloneVertexStream(source.Normal, dest.Normal, source.SrcCount);
    CloneVertexStream(source.Diffuse, dest.Diffuse, source.SrcCount);
    CloneVertexStream(source.Tex[0], dest.Tex[0], source.SrcCount);
    CloneVertexStream(source.Tex[1], dest.Tex[1], source.SrcCount);
}

RpVertexSrcDesc* CMaterialBatcher::CloneVertexSource(const RpVertexSrcDesc& source)
{
    void* storage = AllocateScratch(sizeof(RpVertexSrcDesc));
    RpVertexSrcDesc* dest = new (storage) RpVertexSrcDesc();
    CopyVertexSource(source, *dest);
    return dest;
}

BatchRecord::BatchRecord()
    : IndicesCopiedOnSubmit(false), Context(), World(), View(), Combined(), PrimType(0), Start(0),
      Count(0), IBStart(0), IndexSpan(0), VertexBufferListing(), IndexBufferScratch(), Flags(0),
      RecordTag(nullptr), RecordTagContext(nullptr), SortDepth(0.0f)
{
    Context.World = &World;
    Context.View = &View;
}

BatchBin::BatchBin() : OrderKey(0), SortKind(0), RecordCount(0) {}

BatchRecord& BatchBin::AddRecord(IMaterial* material)
{
    BatchGroup*& group = GroupOfMaterial[material];
    if (group == nullptr)
    {
        group = &Groups.emplace_back();
        group->Material = material;
    }
    ++RecordCount;
    return group->Records.emplace_back();
}

void BatchBin::Clear()
{
    Groups.clear();
    GroupOfMaterial.clear();
    RecordCount = 0;
}

// Batched is borrowed.
struct BatchDispatch
{
    unsigned long MaterialFlags;
    float Key;
    BatchRecord* Record;
    IBatchedMaterial* Batched;
    IMaterial* Material;
};

struct BatchTriangle
{
    float Key;
    unsigned long PositionIndices[TRIANGLE_CORNERS];
    unsigned short Indices[TRIANGLE_CORNERS];
};

// Helpers local to this file.
namespace
{
    int CompareBatchKeys(float a, float b, bool ascending)
    {
        if (ascending ? a < b : a > b)
            return -1;
        return a == b ? 0 : 1;
    }

    int __cdecl CompareBatchDispatchAscending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->Key,
                                (static_cast<const BatchDispatch*>(b))->Key, true);
    }

    int __cdecl CompareBatchDispatchDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->Key,
                                (static_cast<const BatchDispatch*>(b))->Key, false);
    }

    int __cdecl CompareBatchTriangleAscending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->Key,
                                (static_cast<const BatchTriangle*>(b))->Key, true);
    }

    int __cdecl CompareBatchTriangleDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->Key,
                                (static_cast<const BatchTriangle*>(b))->Key, false);
    }

    double ComputeBatchPositionDepth(const BatchRecord& record, const float* position)
    {
        double depth = (double)record.Combined.rotation.e[2][2] * position[2];
        depth += (double)record.Combined.rotation.e[1][2] * position[1];
        depth += (double)record.Combined.rotation.e[0][2] * position[0];
        depth += record.Combined.translation.z;
        return depth;
    }

    // The mean depth of all vertices, unless the submit gave a depth.
    float ComputeBatchDepth(const BatchRecord& record)
    {
        if ((record.Flags & MATERIAL_SUBMIT_SORT_DEPTH) != 0)
            return -record.SortDepth;
        const RpVertexSrcDesc& source = *record.Context.SourceVertices;
        const unsigned char* cursor = source.Position.Base;
        const uintptr_t end = (uintptr_t)cursor +
                              source.Position.Count * source.Position.Stride;
        double sum = 0.0;
        while ((uintptr_t)cursor != end)
        {
            sum = ComputeBatchPositionDepth(record, (const float*)cursor) + sum;
            cursor += source.Position.Stride;
        }
        return (float)(sum / (double)source.Position.Count);
    }
} // namespace

// Retail: 0x06ec9da0
void CMaterialBatcher::BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch)
{
    for (BatchGroup& group : bin->Groups)
    {
        IMaterial* material = group.Material;
        unsigned long materialFlags = 0;
        material->GetRenderFlags(&materialFlags);
        IBatchedMaterial* batched = nullptr;
        if (material->QueryInterface(IID_IBatchedMaterial, (void**)&batched) < 0)
            continue;

        for (BatchRecord& record : group.Records)
        {
            dispatch->MaterialFlags = materialFlags;
            dispatch->Record = &record;
            dispatch->Batched = batched;
            dispatch->Material = material;
            dispatch->Key = ComputeBatchDepth(record);
            ++dispatch;
        }
        batched->Release();
    }
}

// Retail: 0x06ecba70
IDAComponent* CMaterialBatcher::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_IMaterialBatcher) == 0 || std::strcmp(iid, IID_IMaterialBatcher2) == 0)
        return this;
    return m_Library.FindInterface(iid);
}

CMaterialBatcher::CMaterialBatcher()
    : m_Outer(nullptr),
      m_Pipeline(nullptr),
      m_RpVertexBuffer(nullptr),
      m_RpIndexBuffer(nullptr),
      m_ScratchBuffer(nullptr),
      m_BufferSize(0),
      m_Bin1SortOrder(0),
      m_SelectedBin(nullptr),
      m_Events(nullptr),
      m_RecordTag(nullptr),
      m_RecordTagContext(nullptr),
      m_ScratchOffset(0),
      m_ScratchResetOffset(0),
      m_ExtraScratchReported(false)
{
    m_Library.SetOwnerBatcher(this);
    m_BinOrder[0] = NO_BATCH_BIN;
    m_BinOrder[1] = NO_BATCH_BIN;
}

CMaterialBatcher::~CMaterialBatcher()
{
    m_Library.ClearRuntime();
    ResetScratch();
}

// Retail: 0x06ec85a0
Genresult CMaterialBatcher::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    if (m_Library.InitializeFromDescriptor(desc) < 0)
        return GR_GENERIC;
    m_Outer = desc->Outer;
    return GR_OK;
}

// Bin 0 draws at once until SetBinOrder changes it.
// Retail: 0x06ec85d0
Genresult CMaterialBatcher::StartupFromOuter()
{
    // The interfaces are borrowed; the pipeline and the engine live longer.
    const Genresult pipelineResult = m_Outer->QueryInterface(IID_IRenderPipeline8B,
                                                          (void**)&m_Pipeline);
    if (pipelineResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__, __LINE__, "Unable to acquire IID_IRenderPipeline, cannot continue");
        return GR_GENERIC;
    }
    m_Pipeline->Release();
    const Genresult vertexResult = m_Pipeline->QueryInterface(IID_IRPVertexBuffer,
                                                            (void**)&m_RpVertexBuffer);
    if (vertexResult < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__, __LINE__, "Unable to acquire IID_IRPVertexBuffer........");
    else
        m_RpVertexBuffer->Release();
    const Genresult indexResult = m_Pipeline->QueryInterface(IID_IRPIndexBuffer,
                                                           (void**)&m_RpIndexBuffer);
    if (indexResult < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              __FILE__, __LINE__, "Unable to acquire IID_IRPIndexBuffer........");
    else
        m_RpIndexBuffer->Release();

    m_BufferSize = ReadProfileUnsigned(MATERIAL_BATCHER_SECTION, "BufferSize", DEFAULT_SCRATCH_SIZE);
    InitializeScratch(m_BufferSize);
    const Genresult baseResult = m_Library.InitializeBase(m_Outer);
    if (baseResult < 0)
        return GR_GENERIC;
    ParseBatchedMaterials();
    m_Bin1SortOrder = ReadProfileUnsigned(MATERIAL_BATCHER_SECTION, "Bin1SortOrder", BATCH_SORT_ASCENDING);
    m_BinOrder[0] = BATCH_BIN_OPAQUE;
    BatchBin* opaqueBin = new BatchBin();
    m_Bins[BATCH_BIN_OPAQUE].reset(opaqueBin);
    m_Bins[BATCH_BIN_OPAQUE]->OrderKey = BATCH_ORDER_IMMEDIATE;
    m_Bins[BATCH_BIN_OPAQUE]->SortKind = BATCH_SORT_STATE;
    m_BinOrder[1] = BATCH_BIN_TRANSLUCENT;
    BatchBin* translucentBin = new BatchBin();
    m_Bins[BATCH_BIN_TRANSLUCENT].reset(translucentBin);
    m_Bins[BATCH_BIN_TRANSLUCENT]->OrderKey = BATCH_ORDER_QUEUED;
    m_Bins[BATCH_BIN_TRANSLUCENT]->SortKind = m_Bin1SortOrder;
    m_SelectedBin = m_Bins[BATCH_BIN_OPAQUE].get();
    m_ScratchResetOffset = m_ScratchOffset;
    return GR_OK;
}

// Retail: 0x06ec8bd0
void CMaterialBatcher::ParseBatchedMaterials()
{
    IProfileParser* parser = nullptr;
    ICOManager* manager = DACOM_Acquire();
    const Genresult result = manager->QueryInterface(IID_IProfileParser, (void**)&parser);
    if (result >= 0)
    {
        void* section = parser->OpenSection("BatchedMaterials", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            char line[0x400];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
            {
                char* eq = std::strchr(line, '=');
                if (eq != nullptr)
                {
                    const char* key = line;
                    while (*key != '\0' && *key != ';' && (*key == ' ' || *key == '\t'))
                        ++key;
                    char* keyEnd = eq;
                    while (*keyEnd != '\0' &&
                           (*keyEnd == '=' || *keyEnd == ';' || *keyEnd == ' ' || *keyEnd == '\t'))
                        --keyEnd;
                    keyEnd[1] = '\0';
                    char* value = eq + 1;
                    while (*value != '\0' && *value != ';' && (*value == ' ' || *value == '\t'))
                        ++value;
                    char* valueEnd = value + std::strlen(value) - 1;
                    while (*valueEnd != '\0' &&
                           (*valueEnd == ';' || *valueEnd == ' ' || *valueEnd == '\t'))
                        --valueEnd;
                    valueEnd[1] = '\0';
                    if (_stricmp(key, "type") == 0)
                        AddRule(BATCH_RULE_TYPE, value);
                    else if (_stricmp(key, "name") == 0)
                        AddRule(BATCH_RULE_NAME, value);
                }
                ++lineIndex;
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
        parser->Release();
}

void CMaterialBatcher::ClearBin(BatchBin* bin)
{
    if (bin == nullptr)
        return;
    bin->Clear();
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06eca370
    void WarnUnsupportedBatchSort()
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            __FILE__, __LINE__, "IMB_SO_PRIM_BACK_TO_FRONT/FRONT_TO_BACK sort order unimplemented, contact pbleisch\n");
    }

    // Retail: 0x06eca3a0
    void WarnMalformedBatchSort()
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
            __FILE__, __LINE__, "MaterialBatcher: sort statte not well implemented, contact stravis\n");
    }
} // namespace

// Retail: 0x06ec9d20
void CMaterialBatcher::FlushOne(BatchBin* bin, bool clear)
{
    if (m_Events != nullptr)
        m_Events->BeginFlush(clear);
    switch (bin->SortKind)
    {
    case BATCH_SORT_STATE:
        WarnMalformedBatchSort();
        break;
    case BATCH_SORT_ASCENDING:
    case BATCH_SORT_DESCENDING:
    case BATCH_SORT_ASCENDING_TRIANGLES:
    case BATCH_SORT_DESCENDING_TRIANGLES:
        ProcessQueuedBin(bin);
        break;
    case BATCH_SORT_PRIM_BACK_TO_FRONT:
    case BATCH_SORT_PRIM_FRONT_TO_BACK:
        WarnUnsupportedBatchSort();
        break;
    default:
        break;
    }
    // A callback can have changed the object.
    if (m_Events != nullptr)
        m_Events->EndFlush(clear);
}

// By their mean depth.
void CMaterialBatcher::SortRecordTriangles(BatchRecord& record, const BatchBin* bin)
{
    const unsigned long triangleCount = record.IndexSpan / TRIANGLE_CORNERS;
    const RpVertexSrcDesc& source = *record.Context.SourceVertices;
    const float* positions = (const float*)source.Position.Base;
    const unsigned long* remap = source.Position.IndexArray;
    BatchTriangle* triangles =
        static_cast<BatchTriangle*>(AllocateScratch(triangleCount * sizeof(BatchTriangle)));
    const unsigned short* indices = record.Context.Indices + record.IBStart;
    for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
    {
        BatchTriangle& triangle = triangles[triangleIndex];
        for (unsigned long corner = 0; corner < TRIANGLE_CORNERS; ++corner)
        {
            triangle.Indices[corner] = indices[triangleIndex * TRIANGLE_CORNERS + corner];
            triangle.PositionIndices[corner] = remap != nullptr ?
                remap[triangle.Indices[corner]] : triangle.Indices[corner];
        }
        // The positions must be three floats without a gap.
        double depth = ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[1] * 3);
        depth += ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[2] * 3);
        depth += ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[0] * 3);
        triangle.Key = (float)(depth * (double)(1.0f / 3.0f));
    }
    if (bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES)
        std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleAscending);
    else if (bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES)
        std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleDescending);
    // The caller's indices stay unchanged.
    if (!record.IndicesCopiedOnSubmit)
    {
        record.Context.Indices =
            static_cast<unsigned short*>(AllocateScratch(triangleCount * TRIANGLE_CORNERS * sizeof(unsigned short)));
        record.IBStart = 0;
    }
    unsigned short* destination = record.Context.Indices + record.IBStart;
    for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
    {
        destination[triangleIndex * TRIANGLE_CORNERS] = triangles[triangleIndex].Indices[0];
        destination[triangleIndex * TRIANGLE_CORNERS + 1] = triangles[triangleIndex].Indices[1];
        destination[triangleIndex * TRIANGLE_CORNERS + 2] = triangles[triangleIndex].Indices[2];
    }
}

// Draws from the copied vertices when a buffer is not available.
void CMaterialBatcher::PrepareBatchDraw(BatchRecord& record)
{
    if ((record.Flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        if (m_RpVertexBuffer->SelectVB(record.VertexBufferListing.VertexBuffer) < 0 ||
            m_RpIndexBuffer->SelectIB(record.IndexBufferScratch.IndexBuffer,
                                    record.VertexBufferListing.BaseVertex, 0, 0) < 0)
            record.Flags &= ~(unsigned long)MATERIAL_SUBMIT_USE_BUFFERS;
    }
    int viewSpaceLights = 1;
    m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
        m_Pipeline->SetModelview(&record.Combined);
    else
    {
        m_Pipeline->SetWorld(&record.World);
        m_Pipeline->SetView(&record.View);
    }
}

// Draws that follow each other with the same material share one Bind, unless it has
// MATERIAL_RENDER_REBIND.
// Retail: 0x06ec9f10
void CMaterialBatcher::ProcessQueuedBin(BatchBin* bin)
{
    BatchDispatch* dispatch = static_cast<BatchDispatch*>(AllocateScratch(bin->RecordCount * sizeof(BatchDispatch)));
    BuildBatchDispatch(bin, dispatch);
    const bool sortTriangles = bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES ||
                               bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES;
    if (bin->SortKind == BATCH_SORT_ASCENDING || bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES)
        std::qsort(dispatch, bin->RecordCount, sizeof(BatchDispatch), CompareBatchDispatchAscending);
    else if (bin->SortKind == BATCH_SORT_DESCENDING || bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES)
        std::qsort(dispatch, bin->RecordCount, sizeof(BatchDispatch), CompareBatchDispatchDescending);

    IBatchedMaterial* active = nullptr;
    MaterialSubmitContext* previousContext = nullptr;
    const void* activeRecordTag = nullptr;
    for (unsigned long index = 0; index < bin->RecordCount; ++index)
    {
        const BatchDispatch& item = dispatch[index];
        BatchRecord& record = *item.Record;
        if (sortTriangles)
            SortRecordTriangles(record, bin);
        PrepareBatchDraw(record);

        if (active != item.Batched || (item.MaterialFlags & MATERIAL_RENDER_REBIND) != 0)
        {
            if (active != nullptr)
                active->Teardown(previousContext);
            active = item.Batched;
            active->Bind(&record.Context);
        }
        if (m_Events != nullptr && (record.RecordTag == nullptr || activeRecordTag != record.RecordTag))
        {
            m_Events->BeginRecord(item.Material, record.RecordTag, record.RecordTagContext);
            activeRecordTag = record.RecordTag;
        }
        previousContext = &record.Context;
        active->Submit(previousContext, record.PrimType, record.Start, record.Count,
                      record.IBStart, record.IndexSpan, record.Flags);
        if (m_Events != nullptr)
            m_Events->EndRecord(item.Material, record.RecordTag, record.RecordTagContext);
    }
    if (previousContext != nullptr)
        active->Teardown(previousContext);
}

// Retail: 0x06ec8f20
Genresult DACOM_API CMaterialBatcher::ClearRules()
{
    m_RuleList.clear();
    return GR_OK;
}

// Retail: 0x06ec8fa0
Genresult DACOM_API CMaterialBatcher::AddRule(BatchRuleKind kind, const char* pattern)
{
    BatchRule rule;
    rule.Kind = kind;
    rule.Pattern.assign(pattern);
    rule.Expression = MaterialRegex::Compile(pattern);
    m_RuleList.push_back(std::move(rule));
    return GR_OK;
}

// Retail: 0x06ec9080
Genresult DACOM_API CMaterialBatcher::RemoveRule(BatchRuleKind kind, const char* pattern)
{
    for (size_t index = 0; index < m_RuleList.size(); ++index)
    {
        if (m_RuleList[index].Kind == kind && m_RuleList[index].Pattern == pattern)
        {
            m_RuleList.erase(m_RuleList.begin() + index);
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

// Retail: 0x06ec9140
Genresult DACOM_API CMaterialBatcher::SelectBin(unsigned long index)
{
    if (index >= BATCH_BIN_COUNT)
        return GR_GENERIC;
    m_SelectedBin = m_Bins[index].get();
    return GR_OK;
}

// Retail: 0x06ec9160
Genresult DACOM_API CMaterialBatcher::SetBinSortKind(unsigned long index, const void* value)
{
    if (index >= BATCH_BIN_COUNT)
        return GR_GENERIC;
    m_Bins[index]->SortKind = (unsigned long)(uintptr_t)value;
    return GR_OK;
}

// Retail: 0x06ec9190
Genresult DACOM_API CMaterialBatcher::SetBinOrder(unsigned long index, long key)
{
    if (index >= BATCH_BIN_COUNT)
        return GR_GENERIC;

    m_Bins[index]->OrderKey = key;
    m_BinOrder[0] = NO_BATCH_BIN;
    m_BinOrder[1] = NO_BATCH_BIN;

    // This works only for two bins.
    unsigned long count = 0;
    for (unsigned long candidate = 0; candidate < BATCH_BIN_COUNT; ++candidate)
    {
        if (m_Bins[candidate]->OrderKey < 0)
            continue;
        unsigned long position = 0;
        for (; position < count; ++position)
        {
            const unsigned long slot = m_BinOrder[position];
            if (m_Bins[index]->OrderKey < m_Bins[slot]->OrderKey)
            {
                std::memmove(&m_BinOrder[slot], &m_BinOrder[slot + 1], (BATCH_BIN_COUNT - 1 - slot) * sizeof(m_BinOrder[0]));
                m_BinOrder[slot] = candidate;
                break;
            }
        }
        if (position == count)
        {
            m_BinOrder[count] = candidate;
            ++count;
        }
    }
    return GR_OK;
}

// Retail: 0x06ec9270
Genresult DACOM_API CMaterialBatcher::FlushBin(unsigned long index, bool clear)
{
    if (index >= BATCH_BIN_COUNT)
        return GR_GENERIC;
    BatchBin* target = m_Bins[index].get();
    if (target->RecordCount == 0)
        return GR_OK;
    FlushOne(target, clear);
    if (clear != 0)
    {
        ClearBin(m_Bins[index].get());
    }
    return GR_OK;
}

// Retail: 0x06ec9350
Genresult DACOM_API CMaterialBatcher::FlushAll(bool clear)
{
    for (unsigned long position = 0; position < BATCH_BIN_COUNT; ++position)
    {
        const unsigned long index = m_BinOrder[position];
        if (index >= BATCH_BIN_COUNT)
            continue;
        BatchBin* bin = m_Bins[index].get();
        if (bin->RecordCount == 0)
            continue;
        FlushOne(bin, clear);
        if (clear != 0)
            ClearBin(bin);
    }
    if (clear != 0)
    {
        m_ScratchOffset = m_ScratchResetOffset;
        m_ExtraScratch.clear();
    }
    return GR_OK;
}

// Retail: 0x06ec9570
Genresult DACOM_API CMaterialBatcher::Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                                              unsigned long start, unsigned long count,
                                              unsigned long ibStart, unsigned long indexSpan,
                                              float sortDepth, unsigned long flags)
{
    if (m_SelectedBin->OrderKey < 0)
    {
        IBatchedMaterial* batched = nullptr;
        if (material->QueryInterface(IID_IBatchedMaterial,
                                     (void**)&batched) >= 0)
        {
            batched->Bind(context);
            batched->Submit(context, primType, start, count, ibStart, indexSpan, flags);
            const Genresult result = batched->Teardown(context);
            batched->Release();
            return result;
        }
        return material->Submit(context, primType, start, count, ibStart, indexSpan, flags);
    }

    BatchRecord& record = m_SelectedBin->AddRecord(material);
    record.PrimType = primType;
    record.Flags = flags;
    record.SortDepth = sortDepth;
    record.IBStart = ibStart;
    record.IndexSpan = indexSpan;
    record.Start = start;
    record.Count = count;
    record.RecordTagContext = m_RecordTagContext;
    record.RecordTag = m_RecordTag;
    record.Context.Inst = context->Inst;
    record.Context.MaterialContext = context->MaterialContext;
    record.Context.ReplacedMaterial = context->ReplacedMaterial;
    const Transform* world = context->World;
    const Transform* view = context->View;
    const Transform combined = MultiplyTransforms(*view, *world);
    const unsigned long queuedFlags = record.Flags;
    record.Combined = combined;
    record.World = *context->World;
    record.View = *context->View;
    if ((queuedFlags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        const VBListing* listing = context->VertexListing;
        const IBScratch* scratch = context->IndexScratch;
        record.VertexBufferListing = *listing;
        record.IndexBufferScratch = *scratch;
        record.Context.VertexListing = &record.VertexBufferListing;
        record.Context.IndexScratch = &record.IndexBufferScratch;
    }
    else
        record.Context.VertexListing = nullptr;
    const RpVertexSrcDesc* vertexSource = context->SourceVertices;
    if ((queuedFlags & MATERIAL_SUBMIT_KEEP_VERTICES) != 0)
        record.Context.SourceVertices = vertexSource;
    else
        record.Context.SourceVertices = CloneVertexSource(*vertexSource);
    unsigned short* indexSource = context->Indices;
    if ((record.Flags & MATERIAL_SUBMIT_KEEP_INDICES) != 0)
        record.Context.Indices = indexSource;
    else
    {
        record.Context.Indices = CloneIndices(indexSource + ibStart, indexSpan);
        record.IndicesCopiedOnSubmit = true;
        record.IBStart = 0;
    }
    return GR_OK;
}

// Retail: 0x06ec9480
Genresult DACOM_API CMaterialBatcher::ClearBins()
{
    for (unsigned long index = 0; index < BATCH_BIN_COUNT; ++index)
        ClearBin(m_Bins[index].get());
    m_ScratchOffset = m_ScratchResetOffset;
    m_ExtraScratch.clear();
    return GR_OK;
}

// Retail: 0x06ec99f0
Genresult DACOM_API CMaterialBatcher::SetEvents(IMaterialBatcherEvents* events)
{
    IMaterialBatcherEvents* const old = m_Events;
    m_Events = events;
    if (events != nullptr)
        events->AddRef();
    if (old != nullptr)
        old->Release();
    return GR_OK;
}

// Retail: 0x06ec9a20
Genresult DACOM_API CMaterialBatcher::GetEvents(IMaterialBatcherEvents** out) const
{
    *out = m_Events;
    if (m_Events != nullptr)
        m_Events->AddRef();
    return GR_OK;
}

// Retail: 0x06ec9a40
Genresult DACOM_API CMaterialBatcher::SetRecordTag(void* value)
{
    m_RecordTag = value;
    return GR_OK;
}

// Retail: 0x06ec9a50
Genresult DACOM_API CMaterialBatcher::GetRecordTag(void** out) const
{
    if (out == nullptr)
        return GR_GENERIC;
    *out = m_RecordTag;
    return GR_OK;
}

// Retail: 0x06ec9a70
Genresult DACOM_API CMaterialBatcher::SetRecordTagContext(void* value)
{
    m_RecordTagContext = value;
    return GR_OK;
}

// Retail: 0x06ec9a80
Genresult DACOM_API CMaterialBatcher::GetRecordTagContext(void** out) const
{
    if (out == nullptr)
        return GR_GENERIC;
    *out = m_RecordTagContext;
    return GR_OK;
}
