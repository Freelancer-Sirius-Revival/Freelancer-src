// Declarations of the material batcher: queued batch records, the two bins and the
// CMaterialBatcher component (IMaterialBatcher2) with the material library nested in it.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#pragma once

#include "MaterialLibrary.h"
#include "ShadingInternal.h"

#include <list>
#include <map>
#include <memory>

// Constructed in place so the context can point at the record's transforms and buffer listings.
struct BatchRecord
{
    bool IndicesCopiedOnSubmit;
    MaterialSubmitContext Context;
    Transform World;
    Transform View;
    Transform Combined;
    unsigned long PrimType;
    unsigned long Start;
    unsigned long Count;
    unsigned long IBStart;
    unsigned long IndexSpan;
    VBListing VertexBufferListing;
    IBScratch IndexBufferScratch;
    unsigned long Flags;
    void* RecordTag;
    void* RecordTagContext;
    float SortDepth;  // Used only with MATERIAL_SUBMIT_SORT_DEPTH.

    BatchRecord();
};

static_assert(sizeof(MaterialSubmitContext) == 0x24, "queued context is nine words");
static_assert(offsetof(BatchRecord, Context) + offsetof(MaterialSubmitContext, VertexListing) == 0x18, "queued VB view +0x18");
static_assert(offsetof(BatchRecord, Context) + offsetof(MaterialSubmitContext, IndexScratch) == 0x1C, "queued IB view +0x1C");

struct BatchBin
{
    long OrderKey;
    unsigned long SortKind;
    std::map<IMaterial*, std::list<BatchRecord>> Queue;  // Material pointers are borrowed until flush.
    unsigned long RecordCount;

    BatchBin();
};

class CMaterialBatcher;
struct BatchDispatch;

class CMaterialBatcherController final : public IDAComponent
{
public:
    explicit CMaterialBatcherController(CMaterialBatcher* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    CMaterialBatcher* m_Owner;
};

class CMaterialBatcher final : public IMaterialBatcher2
{
public:
    CMaterialBatcher();
    ~CMaterialBatcher();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API ClearRules() override;
    Genresult DACOM_API AddRule(unsigned long kind, const char* pattern) override;
    Genresult DACOM_API RemoveRule(unsigned long kind, const char* pattern) override;
    Genresult DACOM_API SelectBin(unsigned long index) override;
    Genresult DACOM_API SetBinSortKind(unsigned long index, void* value) override;
    Genresult DACOM_API SetBinOrder(unsigned long index, long key) override;
    Genresult DACOM_API FlushBin(unsigned long index, unsigned char clear) override;
    Genresult DACOM_API FlushAll(unsigned char clear) override;
    Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                               unsigned long start, unsigned long count,
                               unsigned long ibStart, unsigned long indexSpan,
                               float sortDepth, unsigned long flags) override;
    Genresult DACOM_API ClearBins() override;
    Genresult DACOM_API NoOp(void* arg) override;
    Genresult DACOM_API SetEvents(IMaterialBatcherEvents* events) override;
    Genresult DACOM_API GetEvents(IMaterialBatcherEvents** out) override;
    Genresult DACOM_API SetRecordTag(void* value) override;
    Genresult DACOM_API GetRecordTag(void** out) override;
    Genresult DACOM_API SetRecordTagContext(void* value) override;
    Genresult DACOM_API GetRecordTagContext(void** out) override;

    const std::vector<BatchRule>& GetRuleList() const { return m_RuleList; }
    // The aggregate wiring: the controlling unknown is the outer, else the non-delegating
    // unknown; with an outer, the outer receives the non-delegating unknown.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut);

private:
    // The non-delegating unknown works on the batcher's own state.
    friend class CMaterialBatcherController;

    CMaterialLibrary m_Library; // the IMaterialLibrary face
    std::vector<BatchRule> m_RuleList; // ClearRules, AddRule, RemoveRule
    unsigned long m_RefCount;
    IDAComponent* m_Outer;
    IRenderPipeline* m_Pipeline;
    IRPVertexBuffer* m_RpVertexBuffer;
    IRPIndexBuffer* m_RpIndexBuffer;
    unsigned char* m_ScratchBuffer; // Owned byte arena for copied streams.
    unsigned long m_BufferSize;      // capacity of m_ScratchBuffer
    unsigned long m_Bin1SortOrder;
    std::unique_ptr<BatchBin> m_Bins[2];
    unsigned long m_BinOrder[2];
    BatchBin* m_SelectedBin;
    IMaterialBatcherEvents* m_Events; // SetEvents, GetEvents; reference counted
    void* m_RecordTag;                 // not reference counted
    void* m_RecordTagContext;                 // not reference counted
    unsigned long m_ScratchOffset;
    unsigned long m_ScratchResetOffset;
    CMaterialBatcherController m_Controller; // non-delegating unknown
    IDAComponent* m_ControllingUnknown; // the outer, else m_Controller; separate from m_Outer

public:
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);
    Genresult StartupFromOuter();
    void ResetScratch();
    void InitializeScratch(unsigned long size);
    void* AllocateScratch(unsigned long size);
    unsigned short* CloneIndices(const unsigned short* source, unsigned long count);
    void CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest, unsigned long indexCount);
    void CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest);
    RpVertexSrcDesc* CloneVertexSource(const RpVertexSrcDesc& source);
    void ParseBatchedMaterials();
    void FlushOne(BatchBin* bin, unsigned char clear);
    void ProcessQueuedBin(BatchBin* bin);
    void BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch);
    void ClearBin(BatchBin* bin);

private:
    void SortRecordTriangles(BatchRecord& record, const BatchBin* bin);
    void PrepareBatchDraw(BatchRecord& record);
};
