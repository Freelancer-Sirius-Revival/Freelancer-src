// Declarations of the material library service: CMaterialLibrary (IMaterialLibrary)
// and the global material record helpers.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialLibrary.cpp.

#pragma once

#include "ShadingInternal.h"
#include "DACOM/AggregatedComponent.h"

#include <map>

// The record indices are MaterialGlobalRecord (Shading/Shading.h).
unsigned long GetMaterialGlobalRecordValue(unsigned long index);
void ActivateMaterialGlobalRecord(unsigned long index);

class CMaterialLibrary final
    : public CAggregatedComponent<CMaterialLibrary, IMaterialLibrary, IAggregateComponent>
{
public:
    CMaterialLibrary();

    // IMaterialLibrary and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Initialize() override;

    Genresult DACOM_API AddMapRule(int key, const char* pattern, const char* typeName) override;
    Genresult DACOM_API FindMapRule(int key, const char* pattern, void* param3,
                                    char* outType) override;
    Genresult DACOM_API RemapType(const char* name, const char* type, void* param3,
                                  char* outType) override;
    Genresult DACOM_API RemoveMapRule(int key, const char* pattern) override;
    Genresult DACOM_API AllocateGroup(unsigned long* outID) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem, void* groupIDOut) override;
    Genresult DACOM_API DeleteGroup(int groupID) override;
    Genresult DACOM_API ApplyVerifyGroup(int groupID, void* context, float extra) override;
    Genresult DACOM_API ResolveTexturesGroup(int groupID, float delta) override;
    Genresult DACOM_API SetGroupName(int groupID, const char* name) override;
    Genresult DACOM_API GetGroupName(int groupID, char* buffer, unsigned long size) override;
    Genresult DACOM_API FindOrCreate(const char* name, const char* type, IDAComponent* aggregateOuter,
                                     IMaterial** out) override;
    Genresult DACOM_API FindMaterialByCRC(const NameKey* query, IMaterial** out) override;
    Genresult DACOM_API AddMaterial(int groupID, const NameKey* record, IMaterial* material) override;
    Genresult DACOM_API RemoveMaterial(unsigned long groupID, const NameKey* record) override;
    Genresult DACOM_API GetGroupCount(unsigned long* outCount) override;
    Genresult DACOM_API EnumGroup(unsigned long index, unsigned long* outID) override;
    Genresult DACOM_API GetGroupMaterialCount(unsigned long groupID, int* outCount) override;
    Genresult DACOM_API EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                           IMaterial** out) override;
    Genresult DACOM_API SetGlobalRecord(unsigned long index,
                                         const unsigned long* value) override;
    Genresult DACOM_API SetGlobalRecordValue(unsigned long index,
                                              const unsigned long* value) override;
    Genresult DACOM_API GetGlobalRecordValue(unsigned long index,
                                              unsigned long* outValue) override;
    MaterialLibraryRecord* DACOM_API CreateAfterMap(const char* name, const char* type,
                                       bool remap, IDAComponent* aggregateOuter) override;
    MaterialLibraryRecord* CreateGenericRecord(const char* name, const char* type,
                                       bool remap, IDAComponent* aggregateOuter);

    // For the library inside a batcher: a reference to the library is one to the batcher.
    void SetOwnerBatcher(class CMaterialBatcher* batcher);

private:
    MaterialLibraryRecord* LoadMaterial(IFileSystem* fileSystem, const char* name, const char* type);
    void ParseMapLine(char* line);

    IDAComponent* m_Outer; // the creation descriptor's Outer, null without one
    class CMaterialBatcher* m_OwnerBatcher;
    std::vector<MaterialMapRule> m_MapRules;
    std::map<unsigned long, CRCSlot> m_CRCMap; // the library does not release these materials when destroyed
    std::map<unsigned long, MaterialGroup> m_Groups;
    unsigned long m_NextGroupID;
    char m_RemapScratch[64];

public:
    Genresult ClearRuntime();
    Genresult InitializeBase(IDAComponent* outer);
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);
    Genresult ParseMaterialMap();
    CRCSlot* FindByCRC(unsigned long crc);
    MaterialGroup* FindGroup(unsigned long id);
    void StoreCRC(unsigned long crc, IMaterial* material);
};
