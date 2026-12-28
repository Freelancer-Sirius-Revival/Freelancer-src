// The material batcher. It contains the material library.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#pragma once

#include "MaterialLibrary.h"
#include "ShadingInternal.h"

#include <list>
#include <unordered_map>
#include <memory>

// One draw. Context points to other members, so a record is never moved.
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
    float SortDepth;  // only with MATERIAL_SUBMIT_SORT_DEPTH

    BatchRecord();
};

// The draws of one material, in the order of their Submit calls.
struct BatchGroup
{
    IMaterial* Material = nullptr;  // borrowed
    std::list<BatchRecord> Records;
};

struct BatchBin
{
    long OrderKey;
    unsigned long SortKind;
    // In the order of the first Submit of each material, so that parts of equal depth are drawn in
    // the same order in every run.
    std::list<BatchGroup> Groups;
    std::unordered_map<IMaterial*, BatchGroup*> GroupOfMaterial;
    unsigned long RecordCount;

    BatchBin();
    BatchRecord& AddRecord(IMaterial* material);
    void Clear();
};

class CMaterialBatcher;
struct BatchDispatch;

class CMaterialBatcher final : public CAggregatedComponent<CMaterialBatcher, IMaterialBatcher2>
{
public:
    CMaterialBatcher();
    ~CMaterialBatcher();

    // The batcher's own interfaces and those of the library it holds.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API ClearRules() override;
    Genresult DACOM_API AddRule(BatchRuleKind kind, const char* pattern) override;
    Genresult DACOM_API RemoveRule(BatchRuleKind kind, const char* pattern) override;
    Genresult DACOM_API SelectBin(unsigned long index) override;
    Genresult DACOM_API SetBinSortKind(unsigned long index, void const* value) override;
    Genresult DACOM_API SetBinOrder(unsigned long index, long key) override;
    Genresult DACOM_API FlushBin(unsigned long index, bool clear) override;
    Genresult DACOM_API FlushAll(bool clear) override;
    Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                               unsigned long start, unsigned long count,
                               unsigned long ibStart, unsigned long indexSpan,
                               float sortDepth, unsigned long flags) override;
    Genresult DACOM_API ClearBins() override;
    Genresult DACOM_API SetEvents(IMaterialBatcherEvents* events) override;
    Genresult DACOM_API GetEvents(IMaterialBatcherEvents** out) const override;
    Genresult DACOM_API SetRecordTag(void* value) override;
    Genresult DACOM_API GetRecordTag(void** out) const override;
    Genresult DACOM_API SetRecordTagContext(void* value) override;
    Genresult DACOM_API GetRecordTagContext(void** out) const override;

    const std::vector<BatchRule>& GetRuleList() const { return m_RuleList; }

private:
    CMaterialLibrary m_Library; // the IMaterialLibrary face
    std::vector<BatchRule> m_RuleList; // ClearRules, AddRule, RemoveRule
    IDAComponent* m_Outer; // the creation descriptor's Outer, null without one
    IRenderPipeline* m_Pipeline;
    IRPVertexBuffer* m_RpVertexBuffer;
    IRPIndexBuffer* m_RpIndexBuffer;
    std::unique_ptr<unsigned char[]> m_ScratchBuffer; // the copied vertices and indices
    unsigned long m_BufferSize;
    unsigned long m_Bin1SortOrder;
    std::unique_ptr<BatchBin> m_Bins[BATCH_BIN_COUNT];
    unsigned long m_BinOrder[BATCH_BIN_COUNT];
    BatchBin* m_SelectedBin;
    IMaterialBatcherEvents* m_Events; // holds a reference
    void* m_RecordTag;                 // borrowed
    void* m_RecordTagContext;                 // borrowed
    unsigned long m_ScratchOffset;
    unsigned long m_ScratchResetOffset;
    // What does not fit in m_ScratchBuffer until the next flush.
    std::vector<std::unique_ptr<unsigned char[]>> m_ExtraScratch;
    bool m_ExtraScratchReported;

public:
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);
    Genresult StartupFromOuter();
    void ResetScratch();
    void InitializeScratch(unsigned long size);
    void* AllocateScratch(unsigned long size);
    void* AllocateExtraScratch(unsigned long size);
    unsigned short* CloneIndices(const unsigned short* source, unsigned long count);
    void CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest, unsigned long indexCount);
    void CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest);
    RpVertexSrcDesc* CloneVertexSource(const RpVertexSrcDesc& source);
    void ParseBatchedMaterials();
    void FlushOne(BatchBin* bin, bool clear);
    void ProcessQueuedBin(BatchBin* bin);
    void BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch);
    void ClearBin(BatchBin* bin);

private:
    void SortRecordTriangles(BatchRecord& record, const BatchBin* bin);
    void PrepareBatchDraw(BatchRecord& record);
};
