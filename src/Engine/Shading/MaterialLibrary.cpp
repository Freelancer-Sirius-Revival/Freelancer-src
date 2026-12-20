// The material library service: loads the "Material library" node of a file, creates each
// material by type name (after the [MaterialMap] renaming and regex rules), and finds materials
// by name CRC. Declared in MaterialLibrary.h.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialLibrary.cpp.

#include "MaterialLibrary.h"

#include "Material.h"
#include "MaterialBatcher.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Constants local to this file.
namespace
{
    // The group id LoadFromFileSystem hands out when the file has no material library; no
    // group has it.
    constexpr int NO_MATERIAL_GROUP = -1;

    // The global material records: five exist from the start, a record that was never set
    // holds GLOBAL_RECORD_UNSET, and growing the table reserves GLOBAL_RECORD_RESERVE_EXTRA
    // records beyond the requested index.
    constexpr unsigned long GLOBAL_RECORD_INITIAL_COUNT = 5;
    constexpr unsigned long GLOBAL_RECORD_UNSET = 0xFFFFFFFF;
    constexpr unsigned long GLOBAL_RECORD_RESERVE_EXTRA = 6;
} // namespace

CMaterialLibraryController::CMaterialLibraryController(CMaterialLibrary* owner)
    : m_Owner(owner)
{
}

// Retail: 0x06ecf100
Genresult DACOM_API CMaterialLibraryController::QueryInterface(const char* iid, void** out)
{
    IDAComponent* face;
    if (std::strcmp(iid, IID_IMaterialLibrary) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        face = &m_Owner->m_Aggregate;
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

// Retail: 0x06ecb930
unsigned long DACOM_API CMaterialLibraryController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

// Retail: 0x06ecf1c0
unsigned long DACOM_API CMaterialLibraryController::Release()
{
    // The count saturates at 0; the destructor sees 1.
    if (m_Owner->m_RefCount > 0)
        --m_Owner->m_RefCount;
    const unsigned long result = m_Owner->m_RefCount;
    if (result == 0)
    {
        m_Owner->m_RefCount = 1;
        delete m_Owner;
        return 0;
    }
    return result;
}

CFLibraryAggregate::CFLibraryAggregate() : m_Owner(nullptr) {}

Genresult DACOM_API CFLibraryAggregate::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CFLibraryAggregate::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFLibraryAggregate::Release()
{
    return m_Owner->Release();
}

// An embedded library starts its owning batcher, which calls InitializeBase after scratch allocation.
Genresult DACOM_API CFLibraryAggregate::Initialize()
{
    if (m_Owner->m_OwnerBatcher != nullptr)
        return m_Owner->m_OwnerBatcher->StartupFromOuter();
    return m_Owner->InitializeBase(m_Owner->m_Outer);
}

// Retail: 0x06ecbfb0
Genresult CMaterialLibrary::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    // desc's Outer becomes m_Outer.
    m_Outer = desc->Outer;
    return GR_OK;
}

// Retail: 0x06ecc1f0
Genresult CMaterialLibrary::InitializeBase(IDAComponent* outer)
{
    // This path is separate from the batcher startup.
    m_Outer = outer;
    IProfileParser* parser = nullptr;
    const Genresult result = DACOM_Acquire()->QueryInterface(
        IID_IProfileParser, (void**)&parser);
    if (result < 0)
    {
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }
    ParseMaterialMap();
    parser->Release();
    return GR_OK;
}

void CMaterialLibrary::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_ControllingUnknown = outer != nullptr
        ? outer : static_cast<IDAComponent*>(&m_Controller);
    if (outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CMaterialLibrary::CMaterialLibrary()
    : m_RefCount(1), m_Outer(nullptr), m_OwnerBatcher(nullptr), m_NextGroupID(1), m_Controller(this), m_ControllingUnknown(&m_Controller)
{
    m_Aggregate.SetOwner(this);
    m_RemapScratch[0] = '\0';
}

// Discard groups and rules but leave the CRC map intact. Returns failure.
// Retail: 0x06ecc270
Genresult CMaterialLibrary::ClearRuntime()
{
    m_MapRules.clear();
    m_Groups.clear();
    return GR_GENERIC;
}

Genresult DACOM_API CMaterialLibrary::QueryInterface(const char* iid, void** out)
{
    // m_ControllingUnknown is m_Controller, or the batcher when the library is embedded in one.
    return m_ControllingUnknown->QueryInterface(iid, out);
}

unsigned long DACOM_API CMaterialLibrary::AddRef()
{
    return m_ControllingUnknown->AddRef();
}

unsigned long DACOM_API CMaterialLibrary::Release()
{
    return m_ControllingUnknown->Release();
}

// Insert at the front so later rules take precedence.
// Retail: 0x06ecd1d0
Genresult DACOM_API CMaterialLibrary::AddMapRule(int key, const char* pattern, const char* typeName)
{
    // MAP_RULE_NAME matches the material name, MAP_RULE_TYPE the type name.
    char message[0x2000];
    _snprintf(message, sizeof(message), "Adding material map: %s:%s:%s",
              key == MAP_RULE_TYPE ? "Type" : "Name", pattern, typeName);
    g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
          __FILE__, __LINE__, message);
    MaterialMapRule rule;
    char typeCopy[MATERIAL_NAME_SIZE];
    std::strncpy(typeCopy, typeName, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    rule.Key = key;
    rule.NamePattern = (key == MAP_RULE_NAME);
    rule.Expression = MaterialRegex::Compile(pattern);
    rule.Pattern.assign(pattern);
    rule.Type.assign(typeCopy);
    m_MapRules.insert(m_MapRules.begin(), std::move(rule));
    return GR_OK;
}

// Match the stored pattern text exactly. RemapType evaluates the regular expression.
// Retail: 0x06ecd360
Genresult DACOM_API CMaterialLibrary::FindMapRule(int key, const char* pattern, void* /*param3*/,
                                                  char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key == key && std::strcmp(rule.Pattern.c_str(), pattern) == 0)
        {
            std::strcpy(outType, rule.Type.c_str());
            return GR_OK;
        }
    }
    return GR_GENERIC;
}

// Use the first matching name or type pattern and leave the output untouched on a miss.
Genresult DACOM_API CMaterialLibrary::RemapType(const char* name, const char* type,
                                                void* /*param3*/, char* outType)
{
    for (size_t index = 0; index < m_MapRules.size(); ++index)
    {
        const MaterialMapRule& rule = m_MapRules[index];
        if (rule.Key != MAP_RULE_NAME && rule.Key != MAP_RULE_TYPE)
            continue;
        const char* candidate = rule.NamePattern ? name : type;
        if (!MaterialRegex::Search(rule.Expression.get(), candidate))
            continue;
        std::strcpy(outType, rule.Type.c_str());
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

// Enumerate the child nodes regardless of the stored count. Only a requested group retains members.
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

    FileSystemDesc desc;
    desc.Init("Material count", "FileSystem");
    const int countHandle = files->OpenByDesc(&desc);
    if (countHandle != NO_FILE_HANDLE)
    {
        unsigned long materialCount;
        unsigned long bytesRead;
        files->Read((unsigned long)countHandle, &materialCount, sizeof(materialCount), &bytesRead, 0);
        files->CloseFile((unsigned long)countHandle);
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
                {
                    ++slot->RefCount;
                    slot->Material->AddRef();
                    loadedMembers.push_back(crc);
                }
                continue;
            }
            if (files->OpenNode(childName) == 0)
                continue;

            desc.Path = "Type";
            const int typeHandle = files->OpenByDesc(&desc);
            char type[0x104];
            bool typeRead = false;
            if (typeHandle != NO_FILE_HANDLE)
            {
                unsigned long size = files->GetSize((unsigned long)typeHandle, 0);
                if (size >= sizeof(type) - 1)
                    size = sizeof(type) - 1;
                unsigned long bytesRead;
                const int readResult =
                    files->Read((unsigned long)typeHandle, type, size, &bytesRead, 0);
                if (readResult != 0 && bytesRead == size)
                {
                    type[bytesRead] = '\0';
                    typeRead = true;
                }
                files->CloseFile((unsigned long)typeHandle);
            }
            if (typeRead)
            {
                slot = CreateAfterMap(childName, type, 1, nullptr);
                if (slot != nullptr)
                {
                    if (slot->Material->LoadFromFileSystem(fileSystem) >= 0)
                    {
                        slot->Material->SetName(childName);
                        if (outGroupID != nullptr)
                        {
                            ++slot->RefCount;
                            slot->Material->AddRef();
                            loadedMembers.push_back(crc);
                        }
                    }
                    else
                    {
                        char message[0x2000];
                        std::snprintf(message, sizeof(message),
                            "Unable to load material '%s' as type '%s'\n", childName, type);
                        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
                              __FILE__, __LINE__, message);
                        NameKey record = {childName, crc};
                        RemoveMaterial(0, &record);
                    }
                }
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

// Retail: 0x06eccce0
Genresult DACOM_API CMaterialLibrary::UnsupportedOperation(void* /*param1*/, void* /*param2*/)
{
    return GR_NOT_IMPLEMENTED;
}

// Group zero removes entries held only by the library. Other groups release each membership first.
// Retail: 0x06ecccf0
Genresult DACOM_API CMaterialLibrary::DeleteGroup(int groupID)
{
    if (groupID == NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID == 0)
    {
        std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
        while (it != m_CRCMap.end())
        {
            CRCSlot& slot = it->second;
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
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    for (size_t index = 0; index < group->Members.size(); ++index)
    {
        CRCSlot* slot = FindByCRC(group->Members[index]);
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

// Group zero visits the whole CRC map. Individual verification failures are ignored.
Genresult DACOM_API CMaterialLibrary::ApplyVerifyGroup(int groupID, void* context, float extra)
{
    if (groupID == NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_OK;
        for (size_t index = 0; index < group->Members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->Members[index]);
            if (slot != nullptr)
                slot->Material->ApplyVerify(context, extra);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.Material->ApplyVerify(context, extra);
    }
    return GR_OK;
}

// Group zero visits the whole CRC map. Other groups resolve in membership order.
Genresult DACOM_API CMaterialLibrary::ResolveTexturesGroup(int groupID, float delta)
{
    if (groupID == NO_MATERIAL_GROUP)
        return GR_GENERIC;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_OK;
        for (size_t index = 0; index < group->Members.size(); ++index)
        {
            CRCSlot* slot = FindByCRC(group->Members[index]);
            if (slot != nullptr)
                slot->Material->ResolveTextures(delta);
        }
        return GR_OK;
    }
    for (std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
         it != m_CRCMap.end(); ++it)
    {
        it->second.Material->ResolveTextures(delta);
    }
    return GR_OK;
}

// Retail: 0x06ecd080
Genresult DACOM_API CMaterialLibrary::SetGroupName(int groupID, const char* name)
{
    if (groupID == NO_MATERIAL_GROUP || groupID == 0)
        return GR_GENERIC;
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    group->HasName = name != nullptr;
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
    MaterialGroup* group = FindGroup((unsigned long)groupID);
    if (group == nullptr)
        return GR_GENERIC;
    if (group->HasName)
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

CRCSlot* CMaterialLibrary::FindByCRC(unsigned long crc)
{
    const std::map<unsigned long, CRCSlot>::iterator found = m_CRCMap.find(crc);
    return found == m_CRCMap.end() ? nullptr : &found->second;
}

void CMaterialLibrary::StoreCRC(unsigned long crc, IMaterial* material)
{
    CRCSlot& slot = m_CRCMap[crc];
    slot.CRC = crc;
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

// An existing name CRC wins regardless of type. The caller receives a reference.
Genresult DACOM_API CMaterialLibrary::FindOrCreate(const char* name, const char* type,
                                                  IDAComponent* aggregateOuter, IMaterial** out)
{
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    MaterialLibraryRecord* record = FindByCRC(crc);
    if (record == nullptr)
    {
        record = CreateAfterMap(name, type, 1, aggregateOuter);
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
    // A miss leaves *out untouched.
    const unsigned long crc = query->CRC;
    CRCSlot* slot = FindByCRC(crc);
    if (slot == nullptr)
        return GR_GENERIC;
    *out = slot->Material;
    slot->Material->AddRef();
    return GR_OK;
}

// A group retains the registered material when the CRC already exists.
Genresult DACOM_API CMaterialLibrary::AddMaterial(int groupID, const NameKey* record, IMaterial* material)
{
    const unsigned long crc = record->CRC;
    MaterialGroup* group = nullptr;
    if (groupID != 0)
    {
        group = FindGroup((unsigned long)groupID);
        if (group == nullptr)
            return GR_GENERIC;
        // The group append precedes the master lookup and its error path.
        group->Members.push_back(crc);
    }
    CRCSlot* slot = FindByCRC(crc);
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

// Group zero drops the library reference. A nonzero group removes only its first matching membership.
Genresult DACOM_API CMaterialLibrary::RemoveMaterial(unsigned long groupID, const NameKey* record)
{
    const unsigned long crc = record->CRC;
    CRCSlot* slot = FindByCRC(crc);
    Genresult result = GR_OK;
    if (groupID != 0)
    {
        MaterialGroup* group = FindGroup(groupID);
        if (group == nullptr)
        {
            result = GR_GENERIC;
        }
        else
        {
            for (size_t index = 0; index < group->Members.size(); ++index)
            {
                if (group->Members[index] != crc)
                    continue;
                group->Members.erase(group->Members.begin() + index);
                if (slot == nullptr)
                    break;

                if ((int)slot->RefCount <= 1)
                {
                    m_CRCMap.erase(crc);
                    return result;
                }
                --slot->RefCount;
                slot->Material->Release();
                break;
            }
        }
    }
    else if (slot != nullptr)
    {
        --slot->RefCount;
        slot->Material->Release();
        slot->Material = nullptr;
    }
    // The slot is tested first (erasing an absent key would change nothing).
    if (slot != nullptr && (int)slot->RefCount <= 1)
        m_CRCMap.erase(crc);
    return result;
}

// Retail: 0x06ecd830
Genresult DACOM_API CMaterialLibrary::GetGroupCount(unsigned long* outCount)
{
    // Includes the reserved all-materials group at ordinal zero.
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
    MaterialGroup* group = FindGroup(groupID);
    if (group == nullptr)
        return GR_GENERIC;
    *outCount = (int)group->Members.size();
    return GR_OK;
}

// Return a retained material in CRC order for group zero or membership order otherwise.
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
        std::map<unsigned long, CRCSlot>::iterator it = m_CRCMap.begin();
        for (unsigned long ordinal = 0; ordinal < index; ++ordinal)
            ++it;
        *out = it->second.Material;
        it->second.Material->AddRef();
        return GR_OK;
    }
    MaterialGroup* group = FindGroup(groupID);
    if (group == nullptr || index >= group->Members.size())
        return GR_GENERIC;
    CRCSlot* slot = FindByCRC(group->Members[index]);
    if (slot == nullptr)
        return GR_GENERIC;
    *out = slot->Material;
    if (slot->Material != nullptr)
        slot->Material->AddRef();
    return GR_OK;
}

struct GlobalMaterialRecord
{
    unsigned char Active;
    unsigned long Value;
};

// Helpers local to this file.
namespace
{
    // The table, built with its five unset records at the first use.
    // Retail: 0x06ecf670
    std::vector<GlobalMaterialRecord>& GlobalMaterialRecords()
    {
        static std::vector<GlobalMaterialRecord> s_Records(GLOBAL_RECORD_INITIAL_COUNT,
                                                           GlobalMaterialRecord{0, GLOBAL_RECORD_UNSET});
        return s_Records;
    }

    // Grows the table to hold index: room for GLOBAL_RECORD_RESERVE_EXTRA more records is
    // reserved beyond it, and the new records are unset.
    GlobalMaterialRecord& GrowGlobalMaterialRecords(unsigned long index)
    {
        std::vector<GlobalMaterialRecord>& records = GlobalMaterialRecords();
        if (records.size() <= index)
        {
            if (records.capacity() <= index)
                records.reserve(index + GLOBAL_RECORD_RESERVE_EXTRA);
            records.resize(index + 1, GlobalMaterialRecord{0, GLOBAL_RECORD_UNSET});
        }
        return records[index];
    }
} // namespace

void ActivateMaterialGlobalRecord(unsigned long index)
{
    GlobalMaterialRecord& record = GrowGlobalMaterialRecords(index);
    record.Value = 1;
    record.Active = 1;
}

unsigned long GetMaterialGlobalRecordValue(unsigned long index)
{
    return GlobalMaterialRecords()[index].Value;
}

// Grow the table if necessary and mark the record active.
// Retail: 0x06ecdaa0
Genresult DACOM_API CMaterialLibrary::SetGlobalRecord(unsigned long index,
                                                       const unsigned long* value)
{
    // No range or input check.
    GlobalMaterialRecord& record = GrowGlobalMaterialRecords(index);
    record.Value = *value;
    record.Active = 1;
    return GR_OK;
}

// Change the value alone, leaving the active flag and table size unchanged.
// Retail: 0x06ecdc10
Genresult DACOM_API CMaterialLibrary::SetGlobalRecordValue(unsigned long index,
                                                            const unsigned long* value)
{
    // index is not range-checked.
    GlobalMaterialRecords()[index].Value = *value;
    return GR_OK;
}

// Retail: 0x06ecdc40
Genresult DACOM_API CMaterialLibrary::GetGlobalRecordValue(unsigned long index,
                                                            unsigned long* outValue)
{
    // As above; outValue is not null-checked.
    *outValue = GlobalMaterialRecords()[index].Value;
    return GR_OK;
}

// Retail: 0x06ecc2d0
MaterialLibraryRecord* CMaterialLibrary::CreateGenericRecord(const char* name, const char* type,
                                                               unsigned char remap,
                                                               IDAComponent* aggregateOuter)
{
    // The CRC is taken before the name is truncated and lowercased.
    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[MATERIAL_NAME_SIZE];
    std::strncpy(nameCopy, name, sizeof(nameCopy));
    nameCopy[sizeof(nameCopy) - 1] = '\0';
    _strlwr(nameCopy);
    char typeCopy[MATERIAL_NAME_SIZE];
    std::strncpy(typeCopy, type, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    char selectedType[0x104];
    if (remap == 0 ||
        RemapType(nameCopy, typeCopy, (void*)sizeof(selectedType), selectedType) < 0)
        std::strcpy(selectedType, typeCopy);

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
        std::snprintf(message, sizeof(message),
            "Unable to create material '%s' ('%s', '%s')\n", nameCopy, typeCopy, selectedType);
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

// Apply batch rules to the remapped type. The unwrapped fallback recalculates the CRC from nameCopy.
// Retail: 0x06ec9aa0
MaterialLibraryRecord* DACOM_API CMaterialLibrary::CreateAfterMap(const char* name, const char* type,
                                                                unsigned char remap,
                                                                IDAComponent* aggregateOuter)
{
    if (m_OwnerBatcher == nullptr)
        return CreateGenericRecord(name, type, remap, aggregateOuter);

    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    char nameCopy[MATERIAL_NAME_SIZE];
    std::strncpy(nameCopy, name, sizeof(nameCopy));
    nameCopy[sizeof(nameCopy) - 1] = '\0';
    _strlwr(nameCopy);
    char typeCopy[MATERIAL_NAME_SIZE];
    std::strncpy(typeCopy, type, sizeof(typeCopy));
    typeCopy[sizeof(typeCopy) - 1] = '\0';
    char selectedType[0x104];
    if (remap == 0 ||
        RemapType(nameCopy, typeCopy, (void*)sizeof(selectedType), selectedType) < 0)
        std::strcpy(selectedType, typeCopy);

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
        return CreateGenericRecord(nameCopy, selectedType, 0, aggregateOuter);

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
                std::snprintf(message, sizeof(message),
                    "Unable to set super type for '%s' (%s) [%s]\n",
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

// The last equals sign starts the replacement type. A separate first one ends the optional selector.
// Retail: 0x06ecbfe0
Genresult CMaterialLibrary::ParseMaterialMap()
{
    // Acquires its own profile parser.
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
                char* lastEq = std::strrchr(line, '=');
                if (lastEq != nullptr)
                {
                    char* firstEq = std::strchr(line, '=');
                    int mode = MAP_RULE_TYPE;
                    char* pattern = line;
                    if (firstEq != nullptr && firstEq != lastEq)
                    {
                        char* selector = line;
                        while (*selector == ' ' || *selector == '\t')
                            ++selector;
                        char* selectorEnd = firstEq;
                        while (*selectorEnd != '\0' &&
                               (*selectorEnd == '=' || *selectorEnd == ';' ||
                                *selectorEnd == ' ' || *selectorEnd == '\t'))
                            --selectorEnd;
                        selectorEnd[1] = '\0';
                        mode = _stricmp(selector, "name") != 0 ? MAP_RULE_TYPE : MAP_RULE_NAME;
                        pattern = firstEq + 1;
                    }
                    while (*pattern == ' ' || *pattern == '\t')
                        ++pattern;
                    char* patternEnd = lastEq;
                    while (*patternEnd != '\0' &&
                           (*patternEnd == '=' || *patternEnd == ';' ||
                            *patternEnd == ' ' || *patternEnd == '\t'))
                        --patternEnd;
                    patternEnd[1] = '\0';
                    char* type = lastEq + 1;
                    while (*type == ' ' || *type == '\t')
                        ++type;
                    char* typeEnd = type + std::strlen(type) - 1;
                    while (*typeEnd != '\0' &&
                           (*typeEnd == ';' || *typeEnd == ' ' || *typeEnd == '\t'))
                        --typeEnd;
                    typeEnd[1] = '\0';
                    AddMapRule(mode, pattern, type);
                }
                ++lineIndex;
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}
