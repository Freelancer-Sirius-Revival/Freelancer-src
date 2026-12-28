// The material library: creates the materials of a file, with the rules of [MaterialMap], and finds
// them by the CRC of their name.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialLibrary.cpp.

#include "MaterialLibrary.h"

#include "Material.h"
#include "MaterialBatcher.h"
#include "ReadFile/UtfNode.h"
#include "Decomp/TextBuffer.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Constants local to this file.
namespace
{
    // The group of a file without materials.
    constexpr int NO_MATERIAL_GROUP = -1;

    // The table of the MaterialGlobalRecord values. GLOBAL_RECORD_UNSET is the value of a record
    // that was never set.
    constexpr unsigned long GLOBAL_RECORD_INITIAL_COUNT = 5;
    constexpr unsigned long GLOBAL_RECORD_UNSET = 0xFFFFFFFF;
} // namespace

// Retail: 0x06ecf100
IDAComponent* CMaterialLibrary::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_IMaterialLibrary) == 0)
        return static_cast<IMaterialLibrary*>(this);
    if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        return static_cast<IAggregateComponent*>(this);
    return nullptr;
}

// A library inside a batcher starts the batcher, which calls InitializeBase after the scratch allocation.
Genresult DACOM_API CMaterialLibrary::Initialize()
{
    if (m_OwnerBatcher != nullptr)
        return m_OwnerBatcher->StartupFromOuter();
    return InitializeBase(m_Outer);
}

void CMaterialLibrary::SetOwnerBatcher(CMaterialBatcher* batcher)
{
    m_OwnerBatcher = batcher;
    SetController(batcher);
}

// Retail: 0x06ecbfb0
Genresult CMaterialLibrary::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    m_Outer = desc->Outer;
    return GR_OK;
}

// Retail: 0x06ecc1f0
Genresult CMaterialLibrary::InitializeBase(IDAComponent* outer)
{
    m_Outer = outer;
    ForEachProfileLine("MaterialMap", [this](char* line) { ParseMapLine(line); });
    return GR_OK;
}

CMaterialLibrary::CMaterialLibrary()
    : m_Outer(nullptr), m_OwnerBatcher(nullptr), m_NextGroupID(1)
{
    m_RemapScratch[0] = '\0';
}

// Leaves the materials. Returns an error.
// Retail: 0x06ecc270
Genresult CMaterialLibrary::ClearRuntime()
{
    m_MapRules.clear();
    m_Groups.clear();
    return GR_GENERIC;
}

// Insert at the front so later rules take precedence.
// Retail: 0x06ecd1d0
Genresult DACOM_API CMaterialLibrary::AddMapRule(int key, const char* pattern, const char* typeName)
{
    char message[0x2000];
    FormatToBuffer(message, "Adding material map: %s:%s:%s",
                   key == MAP_RULE_TYPE ? "Type" : "Name", pattern, typeName);
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
          __FILE__, __LINE__, message);
    MaterialMapRule rule;
    char typeCopy[MATERIAL_NAME_SIZE];
    CopyToBuffer(typeCopy, typeName);
    rule.Key = key;
    rule.NamePattern = (key == MAP_RULE_NAME);
    rule.Expression = MaterialRegex::Compile(pattern);
    rule.Pattern.assign(pattern);
    rule.Type.assign(typeCopy);
    m_MapRules.insert(m_MapRules.begin(), std::move(rule));
    return GR_OK;
}

// Retail: 0x06ecd360
Genresult DACOM_API CMaterialLibrary::FindMapRule(int key, const char* pattern, unsigned long outTypeSize,
                                                  char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key == key && std::strcmp(rule.Pattern.c_str(), pattern) == 0)
        {
            CopyToBuffer(outType, outTypeSize, rule.Type.c_str());
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::RemapType(const char* name, const char* type,
                                                unsigned long outTypeSize, char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key != MAP_RULE_NAME && rule.Key != MAP_RULE_TYPE)
            continue;
        const char* candidate = rule.NamePattern ? name : type;
        if (!MaterialRegex::Search(rule.Expression.get(), candidate))
            continue;
        CopyToBuffer(outType, outTypeSize, rule.Type.c_str());
        return GR_OK;
    }
    return GR_GENERIC;
}

// Retail: 0x06ecd480
Genresult DACOM_API CMaterialLibrary::RemoveMapRule(int key, const char* pattern)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key != key || std::strcmp(rule.Pattern.c_str(), pattern) != 0)
            continue;
        m_MapRules.erase(m_MapRules.begin() + (long)index);
        return GR_OK;
    }
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::AllocateGroup(unsigned long* outID)
{
    MaterialGroup& group = m_Groups[m_NextGroupID];
    group.ID = m_NextGroupID;
    *outID = m_NextGroupID;
    ++m_NextGroupID;
    return GR_OK;
}

// Constants and helpers local to this file.
namespace
{
    constexpr unsigned long MATERIAL_TYPE_NAME_SIZE = 0x104;

    // The group gets a reference to the material.
    void AddLoadedMember(MaterialLibraryRecord* slot, unsigned long crc, std::vector<unsigned long>& members)
    {
        ++slot->RefCount;
        slot->Material->AddRef();
        members.push_back(crc);
    }
} // namespace

// Reads the material from the open node. Null when it cannot be created or read.
MaterialLibraryRecord* CMaterialLibrary::LoadMaterial(IFileSystem* fileSystem, const char* name, const char* type)
{
    MaterialLibraryRecord* slot = CreateAfterMap(name, type, true, nullptr);
    if (slot == nullptr)
        return nullptr;
    if (slot->Material->LoadFromFileSystem(fileSystem) >= 0)
    {
        slot->Material->SetName(name);
        return slot;
    }
    char message[0x2000];
    FormatToBuffer(message, "Unable to load material '%s' as type '%s'\n", name, type);
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
          __FILE__, __LINE__, message);
    NameKey record = {name, DACOM_CRC::GetCRC32(name)};
    RemoveMaterial(0, &record);
    return nullptr;
}

Genresult DACOM_API CMaterialLibrary::LoadFromFileSystem(IFileSystem* fileSystem, void* groupIDOut)
{
    unsigned long* outGroupID = static_cast<unsigned long*>(groupIDOut);
    IFileSystem* files = fileSystem;
    if (fileSystem == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", __FILE__, __LINE__,
              "IFileSystem argument is NULL in MaterialLibrary::load_library");
        return GR_GENERIC;
    }
    if (files->OpenNode("Material library") == 0)
    {
        if (outGroupID != nullptr)
            *outGroupID = (unsigned long)NO_MATERIAL_GROUP;
        return GR_GENERIC;
    }

    std::vector<unsigned long> loadedMembers;
    WIN32_FIND_DATAA findData;
    const int findHandle = files->FindFirst("*.*", &findData);
    if (findHandle != NO_FILE_HANDLE)
    {
        do
        {
            const char* childName = findData.cFileName;
            if (childName[0] == '.' ||
                (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
                continue;
            const unsigned long crc = DACOM_CRC::GetCRC32(childName);
            MaterialLibraryRecord* slot = FindByCRC(crc);
            if (slot != nullptr)
            {
                if (outGroupID != nullptr)
                    AddLoadedMember(slot, crc, loadedMembers);
                continue;
            }
            if (files->OpenNode(childName) == 0)
                continue;

            char type[MATERIAL_TYPE_NAME_SIZE];
            if (ReadUtfText(files, "Type", type, sizeof(type)))
            {
                slot = LoadMaterial(fileSystem, childName, type);
                if (slot != nullptr && outGroupID != nullptr)
                    AddLoadedMember(slot, crc, loadedMembers);
            }
            files->OpenNode("..");
        }
        while (files->FindNext((unsigned long)findHandle, &findData) != 0);
        files->FindClose((unsigned long)findHandle);
    }
    files->OpenNode("..");
    if (outGroupID == nullptr)
        return GR_OK;

    MaterialGroup* group = &m_Groups[m_NextGroupID];
    group->ID = m_NextGroupID;
    group->Members = loadedMembers;
    *outGroupID = m_NextGroupID;
    ++m_NextGroupID;
    return GR_OK;
}

// Retail: 0x06ecccf0
Genresult DACOM_API CMaterialLibrary::DeleteGroup(int groupID)
{
    if (groupID == NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID == 0)
    {
        std::map<unsigned long, MaterialLibraryRecord>::iterator it = m_CRCMap.begin();
        while (it != m_CRCMap.end())
        {
            MaterialLibraryRecord& slot = it->second;
            if ((int)slot.RefCount <= 1)
            {
                slot.Material->Release();
                it = m_CRCMap.erase(it);
            }
            else
            {
                ++it;
            }
        }
        return GR_OK;
    }
    MaterialGroup const* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    for (size_t index = 0; index < group->Members.size(); ++index)
    {
        MaterialLibraryRecord* slot = FindByCRC(group->Members[index]);
        if (slot == nullptr)
            continue;
        if ((int)slot->RefCount > 1)
        {
            --slot->RefCount;
            slot->Material->Release();
        }
        if ((int)slot->RefCount > 1)
            continue;

        slot->Material->Release();
        m_CRCMap.erase(group->Members[index]);
    }
    m_Groups.erase((unsigned long)groupID);
    return GR_OK;
}

// Calls visit for each material of a group; group 0 stands for all materials.
template <class Visitor>
Genresult CMaterialLibrary::ForEachMaterial(int groupID, Visitor visit)
{
    if (groupID == NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID == 0)
    {
        for (auto& [crc, record] : m_CRCMap)
            visit(record.Material);
        return GR_OK;
    }
    MaterialGroup const* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_OK;
    for (size_t index = 0; index < group->Members.size(); ++index)
    {
        MaterialLibraryRecord const* record = FindByCRC(group->Members[index]);
        if (record != nullptr)
            visit(record->Material);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::ApplyVerifyGroup(int groupID, void const* context, float extra)
{
    return ForEachMaterial(groupID, [context, extra](IMaterial* material) { material->ApplyVerify(context, extra); });
}

Genresult DACOM_API CMaterialLibrary::ResolveTexturesGroup(int groupID, float delta)
{
    return ForEachMaterial(groupID, [delta](IMaterial* material) { material->ResolveTextures(delta); });
}

// Retail: 0x06ecd080
Genresult DACOM_API CMaterialLibrary::SetGroupName(int groupID, const char* name)
{
    if (groupID == NO_MATERIAL_GROUP || groupID == 0)
        return GR_GENERIC;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    group->Named = name != nullptr;
    if (name != nullptr)
        group->Name = name;
    else
        group->Name.clear();
    return GR_OK;
}

// Retail: 0x06ecd130
Genresult DACOM_API CMaterialLibrary::GetGroupName(int groupID, char* buffer, unsigned long size)
{
    if (groupID == NO_MATERIAL_GROUP || groupID == 0)
        return GR_GENERIC;
    MaterialGroup const* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    if (group->Named)
    {
        std::strncpy(buffer, group->Name.c_str(), size);
        buffer[size - 1] = '\0';
    }
    else
    {
        buffer[0] = '\0';
    }
    return GR_OK;
}

MaterialLibraryRecord* CMaterialLibrary::FindByCRC(unsigned long crc)
{
    const std::map<unsigned long, MaterialLibraryRecord>::iterator found = m_CRCMap.find(crc);
    return found == m_CRCMap.end() ? nullptr : &found->second;
}

void CMaterialLibrary::StoreCRC(unsigned long crc, IMaterial* material)
{
    MaterialLibraryRecord& slot = m_CRCMap[crc];
    slot.Material = material;
    if (material != nullptr)
        material->AddRef();
    slot.RefCount = 1;
}

MaterialGroup* CMaterialLibrary::FindGroup(unsigned long id)
{
    const std::map<unsigned long, MaterialGroup>::iterator it = m_Groups.find(id);
    return it == m_Groups.end() ? nullptr : &it->second;
}

Genresult DACOM_API CMaterialLibrary::FindOrCreate(const char* name, const char* type,
                                                  IDAComponent* aggregateOuter, IMaterial** out)
{
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    MaterialLibraryRecord* record = FindByCRC(crc);
    if (record == nullptr)
    {
        record = CreateAfterMap(name, type, true, aggregateOuter);
        if (record == nullptr)
            return GR_GENERIC;
    }
    *out = record->Material;
    if (record->Material != nullptr)
        record->Material->AddRef();
    return GR_OK;
}

// Retail: 0x06ecd5c0
Genresult DACOM_API CMaterialLibrary::FindMaterialByCRC(const NameKey* query, IMaterial** out)
{
    const unsigned long crc = query->CRC;
    MaterialLibraryRecord* slot = FindByCRC(crc);
    if (slot == nullptr)
        return GR_GENERIC;
    *out = slot->Material;
    slot->Material->AddRef();
    return GR_OK;
}

// A material with the same name stays, and the group gets that one.
Genresult DACOM_API CMaterialLibrary::AddMaterial(int groupID, const NameKey* record, IMaterial* material)
{
    const unsigned long crc = record->CRC;
    MaterialGroup* group = nullptr;
    if (groupID != 0)
    {
        group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_GENERIC;
        group->Members.push_back(crc);
    }
    MaterialLibraryRecord* slot = FindByCRC(crc);
    if (slot != nullptr)
    {
        if (group == nullptr)
            return GR_GENERIC;
        ++slot->RefCount;
        slot->Material->AddRef();
        return GR_OK;
    }
    StoreCRC(crc, material);
    if (group != nullptr)
    {
        slot = FindByCRC(crc);
        slot->RefCount = 2;
        slot->Material->AddRef();
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::RemoveMaterial(unsigned long groupID, const NameKey* record)
{
    const unsigned long crc = record->CRC;
    MaterialLibraryRecord* slot = FindByCRC(crc);
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup(groupID);
        if (group == nullptr)
            return GR_GENERIC;
        size_t index = 0;
        while (index < group->Members.size() && group->Members[index] != crc)
            ++index;
        if (index == group->Members.size())
            return GR_OK;
        group->Members.erase(group->Members.begin() + index);
        if (slot != nullptr && slot->RefCount > 1)
        {
            --slot->RefCount;
            slot->Material->Release();
        }
    }
    if (slot != nullptr && slot->RefCount == 1)
    {
        slot->Material->Release();
        m_CRCMap.erase(crc);
    }
    return GR_OK;
}

// Retail: 0x06ecd830
Genresult DACOM_API CMaterialLibrary::GetGroupCount(unsigned long* outCount)
{
    *outCount = (unsigned long)m_Groups.size() + 1;
    return GR_OK;
}

Genresult DACOM_API CMaterialLibrary::EnumGroup(unsigned long index, unsigned long* outID)
{
    const unsigned long count = (unsigned long)m_Groups.size() + 1;
    if (index >= count)
        return GR_GENERIC;
    if (index == 0)
    {
        *outID = 0;
        return GR_OK;
    }
    std::map<unsigned long, MaterialGroup>::iterator it = m_Groups.begin();
    for (unsigned long ordinal = 1; ordinal < index; ++ordinal)
        ++it;
    *outID = it->second.ID;
    return GR_OK;
}

// Retail: 0x06ecd8f0
Genresult DACOM_API CMaterialLibrary::GetGroupMaterialCount(unsigned long groupID, int* outCount)
{
    if (groupID == (unsigned long)NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID == 0)
    {
        *outCount = (int)m_CRCMap.size();
        return GR_OK;
    }
    MaterialGroup const* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    *outCount = (int)group->Members.size();
    return GR_OK;
}

// The group 0 lists all materials, sorted by CRC.
// Retail: 0x06ecd990
Genresult DACOM_API CMaterialLibrary::EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                                         IMaterial** out)
{
    if (groupID == (unsigned long)NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID == 0)
    {
        if (index >= m_CRCMap.size())
            return GR_GENERIC;
        std::map<unsigned long, MaterialLibraryRecord>::iterator it = m_CRCMap.begin();
        for (unsigned long ordinal = 0; ordinal < index; ++ordinal)
            ++it;
        *out = it->second.Material;
        it->second.Material->AddRef();
        return GR_OK;
    }
    MaterialGroup const* group = FindGroup(groupID);
    if (group == nullptr || index >= group->Members.size())
        return GR_GENERIC;
    MaterialLibraryRecord* slot = FindByCRC(group->Members[index]);
    if (slot == nullptr)
        return GR_GENERIC;
    *out = slot->Material;
    if (slot->Material != nullptr)
        slot->Material->AddRef();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // By MaterialGlobalRecord.
    // Retail: 0x06ecf670
    std::vector<unsigned long>& GlobalMaterialRecords()
    {
        static std::vector<unsigned long> s_Records(GLOBAL_RECORD_INITIAL_COUNT, GLOBAL_RECORD_UNSET);
        return s_Records;
    }

    void StoreGlobalMaterialRecord(unsigned long index, unsigned long value)
    {
        std::vector<unsigned long>& records = GlobalMaterialRecords();
        if (records.size() <= index)
            records.resize(index + 1, GLOBAL_RECORD_UNSET);
        records[index] = value;
    }
} // namespace

void ActivateMaterialGlobalRecord(unsigned long index)
{
    StoreGlobalMaterialRecord(index, 1);
}

unsigned long GetMaterialGlobalRecordValue(unsigned long index)
{
    return GlobalMaterialRecords()[index];
}

// Retail: 0x06ecdaa0
Genresult DACOM_API CMaterialLibrary::SetGlobalRecord(unsigned long index,
                                                       const unsigned long* value)
{
    StoreGlobalMaterialRecord(index, *value);
    return GR_OK;
}

// The record must exist.
// Retail: 0x06ecdc10
Genresult DACOM_API CMaterialLibrary::SetGlobalRecordValue(unsigned long index,
                                                            const unsigned long* value)
{
    GlobalMaterialRecords()[index] = *value;
    return GR_OK;
}

// Retail: 0x06ecdc40
Genresult DACOM_API CMaterialLibrary::GetGlobalRecordValue(unsigned long index,
                                                            unsigned long* outValue)
{
    *outValue = GlobalMaterialRecords()[index];
    return GR_OK;
}

// Retail: 0x06ecc2d0
MaterialLibraryRecord* CMaterialLibrary::CreateGenericRecord(const char* name, const char* type,
                                                               bool remap,
                                                               IDAComponent* aggregateOuter)
{
    // The CRC is that of the full name.
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[MATERIAL_NAME_SIZE];
    CopyToBuffer(nameCopy, name);
    _strlwr(nameCopy);
    char typeCopy[MATERIAL_NAME_SIZE];
    CopyToBuffer(typeCopy, type);
    char selectedType[MATERIAL_NAME_SIZE];
    if (!remap || RemapType(nameCopy, typeCopy, sizeof(selectedType), selectedType) < 0)
        CopyToBuffer(selectedType, typeCopy);

    AggregatedComponentDesc desc = {};
    IDAComponent* inner;
    desc.Size = sizeof(desc);
    desc.InterfaceName = selectedType;
    desc.Outer = aggregateOuter;
    desc.InnerOut = &inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    MaterialLibraryRecord* record = nullptr;
    const Genresult result = DACOM_Acquire()->CreateInstance(
        &desc, (void**)&created);
    if (result < 0)
    {
        char message[0x2000];
        FormatToBuffer(message, "Unable to create material '%s' ('%s', '%s')\n", nameCopy, typeCopy, selectedType);
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
            __FILE__, __LINE__, message);
        return nullptr;
    }
    if (created->QueryInterface(IID_IMaterial, (void**)&material) >= 0)
    {
        if (material->Initialize(m_Outer) >= 0)
        {
            material->SetName(nameCopy);
            StoreCRC(crc, material);
            record = FindByCRC(crc);
        }
        if (material != nullptr)
            material->Release();
    }
    if (created != nullptr)
        created->Release();
    return record;
}

// When a rule of [BatchedMaterials] matches, the material becomes the inner material of a
// BatchedMaterial.
// Retail: 0x06ec9aa0
MaterialLibraryRecord* DACOM_API CMaterialLibrary::CreateAfterMap(const char* name, const char* type,
                                                                bool remap,
                                                                IDAComponent* aggregateOuter)
{
    if (m_OwnerBatcher == nullptr)
        return CreateGenericRecord(name, type, remap, aggregateOuter);

    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[MATERIAL_NAME_SIZE];
    CopyToBuffer(nameCopy, name);
    _strlwr(nameCopy);
    char typeCopy[MATERIAL_NAME_SIZE];
    CopyToBuffer(typeCopy, type);
    char selectedType[MATERIAL_NAME_SIZE];
    if (!remap || RemapType(nameCopy, typeCopy, sizeof(selectedType), selectedType) < 0)
        CopyToBuffer(selectedType, typeCopy);

    bool wrap = false;
    for (size_t index = 0; index < m_OwnerBatcher->GetRuleList().size(); ++index)
    {
        const BatchRule& rule = m_OwnerBatcher->GetRuleList()[index];
        const char* candidate = nullptr;
        if (rule.Kind == BATCH_RULE_TYPE)
            candidate = selectedType;
        else if (rule.Kind == BATCH_RULE_NAME)
            candidate = nameCopy;
        if (MaterialRegex::Search(rule.Expression.get(), candidate))
        {
            wrap = true;
            break;
        }
    }
    if (!wrap)
        return CreateGenericRecord(name, selectedType, false, aggregateOuter);

    AggregatedComponentDesc desc = {};
    IDAComponent* inner;
    desc.Size = sizeof(desc);
    desc.InterfaceName = "BatchedMaterial";
    desc.Outer = aggregateOuter;
    desc.InnerOut = &inner;
    IDAComponent* created = nullptr;
    IMaterial* material = nullptr;
    IBatchedMaterial* batched = nullptr;
    MaterialLibraryRecord* record = nullptr;
    if (DACOM_Acquire()->CreateInstance(&desc,
                                      (void**)&created) < 0)
        return record;

    if (created->QueryInterface(IID_IMaterial, (void**)&material) >= 0)
    {
        if (created->QueryInterface(IID_IBatchedMaterial,
                                    (void**)&batched) >= 0)
        {
            if (batched->CreateInnerMaterial(selectedType) >= 0)
            {
                if (material->Initialize(m_Outer) >= 0)
                {
                    material->SetName(nameCopy);
                    StoreCRC(crc, material);
                    record = FindByCRC(crc);
                }
            }
            else
            {
                char message[0x2000];
                FormatToBuffer(message, "Unable to set super type for '%s' (%s) [%s]\n",
                               nameCopy, typeCopy, selectedType);
                g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                    __FILE__, __LINE__, message);
            }
            batched->Release();
        }
        material->Release();
    }
    created->Release();
    return record;
}

// A line is "pattern = type", "name = pattern = type" or "type = pattern = type".
void CMaterialLibrary::ParseMapLine(char* line)
{
    char* lastEq = std::strrchr(line, '=');
    if (lastEq == nullptr)
        return;

    char* firstEq = std::strchr(line, '=');
    int mode = MAP_RULE_TYPE;
    char* pattern = line;
    if (firstEq != lastEq)
    {
        const char* selector = SkipBlanks(line);
        CutFieldEnd(selector, firstEq, "=; \t");
        mode = _stricmp(selector, "name") != 0 ? MAP_RULE_TYPE : MAP_RULE_NAME;
        pattern = firstEq + 1;
    }
    pattern = SkipBlanks(pattern);
    CutFieldEnd(pattern, lastEq, "=; \t");
    char* type = SkipBlanks(lastEq + 1);
    CutFieldEnd(type, type + std::strlen(type), "=; \t");
    AddMapRule(mode, pattern, type);
}

// Retail: 0x06ecbfe0
Genresult CMaterialLibrary::ParseMaterialMap()
{
    IProfileParser* parser = nullptr;
    const Genresult result = DACOM_Acquire()->QueryInterface(
        IID_IProfileParser, (void**)&parser);
    if (result >= 0)
    {
        void* section = parser->OpenSection("MaterialMap", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            char line[0x400];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
            {
                ParseMapLine(line);
                ++lineIndex;
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}
