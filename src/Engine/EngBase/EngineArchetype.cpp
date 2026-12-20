// The archetypes of the Engine component: ArchetypeHandle, compound archetype loading with
// its Cmpnd parts and Cons joint records, and the IEngine archetype methods.
//
// Retail: EngBase.dll, Src\EngBase\Engine\engine.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/BitCast.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/TextOrEmpty.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

EngBaseFreeList g_ArchetypeHandlePool = {sizeof(ArchetypeHandle), nullptr, FREE_BLOCK_LIMIT, 0};

// Helpers local to this file.
namespace
{
    unsigned long JointUTFRecordSize(unsigned long type);
} // namespace

// Built on a block from g_ArchetypeHandlePool.
// Retail: 0x0661ea00
ArchetypeHandle::ArchetypeHandle(const ArchetypeName* source)
    : Name(TextOrEmpty(source->Name))
    , CRC(source->CRC)
    , RefCount(0)
{
}

// Every child's handle goes through IEngine::AddRefHandle. No tests.
// Retail: 0x0661eab0
unsigned long ArchetypeHandle::AddRef(CEngineObject* engine)
{
    RefCount += 1;
    for (ArchetypeChild const& child : Children)
        engine->AddRefHandle(ToIndex(child.Handle));
    return RefCount;
}

// Retail: 0x0661eaf0
unsigned long ArchetypeHandle::Release(CEngineObject* engine)
{
    RefCount -= 1;
    for (ArchetypeChild const& child : Children)
        engine->ReleaseHandle(ToIndex(child.Handle));
    return RefCount;
}

// Retail: 0x0661eb30
ArchetypeChild* ArchetypeHandle::FindChildByCRC(unsigned long childCRC)
{
    for (ArchetypeChild& child : Children)
    {
        if (child.CRC == childCRC)
            return &child;
    }
    return nullptr;
}

// Find by CRC in m_Archetypes.
// Retail: 0x0661f8b0
ArchetypeHandle* CEngineObject::LookupArchetype(ArchetypeName* name)
{
    if (name->CRC == 0)
        return INVALID_ARCHETYPE;
    ArchetypeMap::iterator it = m_Archetypes.find(name->CRC);
    if (it == m_Archetypes.end())
        return INVALID_ARCHETYPE;
    return it->second;
}

// Helpers local to this file.
namespace
{
    const char* const ANONYMOUS_FORMAT = "anonymous-%d";
    unsigned long s_AnonymousIndex = 0;
} // namespace

// A zero CRC requests a generated name whose CRC is still available.
// Retail: 0x066200c0
ArchetypeIndex DACOM_API CEngineObject::CreateCompoundArchetype(NameKey* nameKey)
{
    ArchetypeName* name = nameKey;
    ArchetypeName local;
    char anonymous[0x100];
    if (name->CRC != 0)
    {
        local.Name = name->Name;
        local.CRC = name->CRC;
    }
    else
    {
        local.Name = anonymous;
        do
        {
            wsprintfA(anonymous, ANONYMOUS_FORMAT, s_AnonymousIndex++);
            local.CRC = DACOM_CRC::GetCRC32(anonymous);
        } while (LookupArchetype(&local) != INVALID_ARCHETYPE);
        local.CRC = DACOM_CRC::GetCRC32(anonymous);
    }

    void* block = g_ArchetypeHandlePool.Alloc();
    ArchetypeHandle* handle = nullptr;
    if (block != nullptr)
        handle = new (block) ArchetypeHandle(&local);
    m_Archetypes.insert(ArchetypeMap::value_type(local.CRC, handle));
    AddRefHandle(ToIndex(handle));
    return ToIndex(handle);
}

// Helpers local to this file.
namespace
{
    // Shrink back to the size before a failed LinkCmpndPartHandle.
    void ShrinkArchetypeChildren(ArchetypeHandle* handle, std::size_t count)
    {
        handle->Children.erase(handle->Children.begin() + count, handle->Children.end());
    }

    constexpr unsigned long PART_NAME_MAX = sizeof(ArchetypeChild::Name) - 1;

    // Leave room for the terminator in both the object name and the file name.
    bool ReadPartNameField(IFileSystem* fs, const char* field, char* buffer)
    {
        FileSystemDesc desc;
        desc.Init(field, NAME_FILE_SYSTEM);
        const int handle = fs->OpenByDesc(&desc);
        if (handle == (int)NO_FILE_HANDLE)
            return false;
        unsigned long size = fs->GetSize((unsigned long)handle, 0);
        if (!(size < PART_NAME_MAX))
            size = PART_NAME_MAX;
        bool read = false;
        unsigned long bytesRead = 0;
        if (fs->Read((unsigned long)handle, buffer, size, &bytesRead, 0) != 0 &&
            bytesRead == size)
        {
            read = true;
            buffer[bytesRead] = '\0';
        }
        fs->CloseFile((unsigned long)handle);
        return read;
    }
} // namespace

// Retries CreateFileSystem without the parent FS when the first attempt fails.
// Retail: 0x066201b0
Genresult CEngineObject::LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs,
                                             unsigned long findHandle, IFileSystem* parentFs,
                                             ArchetypeChild* child)
{
    FileSystemDesc partDesc;
    partDesc.Init(name, NAME_FILE_SYSTEM);
    partDesc.FindHandle = findHandle;
    IFileSystem* fileFs = nullptr;
    IFileSystem* partFs = nullptr;
    Genresult objectResult = GR_GENERIC;
    Genresult fileResult = GR_GENERIC;
    char fileName[sizeof(ArchetypeChild::Name)];
    if (cmpndFs->CreateInstance(&partDesc, (void**)&partFs) == 0)
    {
        IFileSystem* fs = partFs;
        objectResult = ReadPartNameField(fs, NAME_OBJECT_NAME, child->Name) ? GR_OK : GR_E_FAIL;
        fileResult = ReadPartNameField(fs, NAME_FILE_NAME, fileName) ? GR_OK : GR_E_FAIL;
    }
    if (partFs != nullptr)
    {
        partFs->Release();
        partFs = nullptr;
    }
    if (objectResult < 0 || fileResult < 0)
        return GR_E_FAIL;

    if (CreateFileSystem(fileName, &fileFs, parentFs) != 0)
    {
        if (fileFs != nullptr)
        {
            fileFs->Release();
            fileFs = nullptr;
        }
        if (CreateFileSystem(fileName, &fileFs, nullptr) != 0)
        {
            if (fileFs != nullptr)
                fileFs->Release();
            return GR_E_FAIL;
        }
    }

    ArchetypeName nested;
    nested.Name = fileName;
    nested.CRC = DACOM_CRC::GetCRC32(fileName);
    ArchetypeIndex partHandle = CreateArchetypeHandle(&nested, fileFs);
    if (partHandle == INVALID_ARCHETYPE_INDEX)
    {
        if (fileFs != nullptr)
            fileFs->Release();
        return GR_E_FAIL;
    }
    child->Handle = ArchetypeFromIndex(partHandle);
    child->CRC = DACOM_CRC::GetCRC32(child->Name);
    if (fileFs != nullptr)
        fileFs->Release();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The child vector's resize(size + 1, element) in ParseCmpndChildren.
    ArchetypeChild* AppendArchetypeChild(ArchetypeHandle* handle)
    {
        const std::size_t count = handle->Children.size();
        handle->Children.resize(count + 1, ArchetypeChild());
        return handle->Children.data() + count;
    }

    // A record of a Cmpnd\Cons\<Type> file: the two part names, then the joint fields as stored.
    struct ConsRecordHeader
    {
        char ParentName[0x40];
        char ChildName[0x40];
    };

    // Fix, Trans and Loose joints.
    struct ConsFixRecord : ConsRecordHeader
    {
        Vector ChildPos;
        Matrix Orient;
    };

    // Pris and Rev joints.
    struct ConsRevRecord : ConsRecordHeader
    {
        Vector ParentPos;
        Vector ChildPos;
        Matrix Orient;
        Vector Axis;
        float Minimum;
        float Maximum;
    };

    // Cyl joints: the Rev fields and the second limit pair.
    struct ConsCylRecord : ConsRevRecord
    {
        unsigned long Min2;
        unsigned long Max2;
    };

    struct ConsSphereRecord : ConsRecordHeader
    {
        Vector ParentPos;
        Vector ChildPos;
        Matrix Orient;
        float YawMin;
        float YawMax;
        float PitchMin;
        float PitchMax;
        float RollMin;
        float RollMax;
    };

    static_assert(sizeof(ConsFixRecord) == 0xB0, "Cons Fix record");
    static_assert(sizeof(ConsRevRecord) == 0xD0, "Cons Rev record");
    static_assert(sizeof(ConsCylRecord) == 0xD8, "Cons Cyl record");
    static_assert(sizeof(ConsSphereRecord) == 0xD4, "Cons Sphere record");

    // One record of any joint type, as read from the file.
    union ConsRecord
    {
        ConsRecordHeader Header;
        ConsFixRecord Fix;
        ConsRevRecord Rev;
        ConsCylRecord Cyl;
        ConsSphereRecord Sphere;
    };

    // The fields Pris, Rev and Cyl records share.
    void ReadRevFields(const ConsRevRecord& record, EngineJointBlock& joint)
    {
        joint.ParentPos = record.ParentPos;
        joint.ChildPos = record.ChildPos;
        joint.Orient = record.Orient;
        joint.Axis = record.Axis;
        BitCopy(joint.Minimum, record.Minimum);
        BitCopy(joint.Maximum, record.Maximum);
    }

    // The joint block of a record of the given type. Fields the type does not store stay zero.
    void ReadJointBlock(unsigned long type, const ConsRecord& record, EngineJointBlock& joint)
    {
        switch (type)
        {
        case JOINT_TYPE_FIX:
        case JOINT_TYPE_TRANS:
        case JOINT_TYPE_LOOSE:
            joint.ChildPos = record.Fix.ChildPos;
            joint.Orient = record.Fix.Orient;
            break;
        case JOINT_TYPE_PRIS:
        case JOINT_TYPE_REV:
            ReadRevFields(record.Rev, joint);
            break;
        case JOINT_TYPE_CYL:
            ReadRevFields(record.Cyl, joint);
            joint.Min2 = record.Cyl.Min2;
            joint.Max2 = record.Cyl.Max2;
            break;
        case JOINT_TYPE_SPHERE:
            joint.ParentPos = record.Sphere.ParentPos;
            joint.ChildPos = record.Sphere.ChildPos;
            joint.Orient = record.Sphere.Orient;
            BitCopy(joint.YawMin, record.Sphere.YawMin);
            BitCopy(joint.YawMax, record.Sphere.YawMax);
            BitCopy(joint.PitchMin, record.Sphere.PitchMin);
            BitCopy(joint.PitchMax, record.Sphere.PitchMax);
            BitCopy(joint.RollMin, record.Sphere.RollMin);
            BitCopy(joint.RollMax, record.Sphere.RollMax);
            break;
        default:
            break;
        }
    }

    // The record loop of ParseCmpndChildren for one open Cons file.
    void ApplyConsFileRecords(ArchetypeHandle* handle, IFileSystem* fs, int file,
                              unsigned long type, unsigned long recordSize, unsigned long fileSize)
    {
        unsigned long left = fileSize / recordSize;
        while (left != 0)
        {
            ConsRecord record;
            unsigned long bytesRead = 0;
            if (fs->Read((unsigned long)file, &record, recordSize, &bytesRead, 0) != 0 &&
                bytesRead == recordSize)
            {
                const char* parentName = record.Header.ParentName;
                const char* childName = record.Header.ChildName;
                ArchetypeChild* parentPart =
                    handle->FindChildByCRC(DACOM_CRC::GetCRC32(parentName));
                ArchetypeChild* childPart =
                    handle->FindChildByCRC(DACOM_CRC::GetCRC32(childName));
                if (parentPart == nullptr || childPart == nullptr)
                {
                    char message[0x2000];
                    _snprintf(message, sizeof(message), "Joint %s<->%s not found!", parentName,
                              childName);
                    FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
                }
                else
                {
                    ConstraintRecord constraint = {};
                    constraint.ChildPart = childPart;
                    constraint.ParentPart = parentPart;
                    constraint.Joint.Type = type;
                    ReadJointBlock(type, record, constraint.Joint);
                    handle->Constraints.push_back(constraint);
                }
            }
            left -= 1;
        }
    }

    unsigned long JointTypeFromName(const char* name)
    {
        if (name == nullptr)
            return JOINT_TYPE_NONE;
        if (DACOM_CRC::CompareStringsI(name, NAME_FIX) == 0)
            return JOINT_TYPE_FIX;
        if (DACOM_CRC::CompareStringsI(name, NAME_PRIS) == 0)
            return JOINT_TYPE_PRIS;
        if (DACOM_CRC::CompareStringsI(name, NAME_REV) == 0)
            return JOINT_TYPE_REV;
        if (DACOM_CRC::CompareStringsI(name, NAME_CYL) == 0)
            return JOINT_TYPE_CYL;
        if (DACOM_CRC::CompareStringsI(name, NAME_SPHERE) == 0)
            return JOINT_TYPE_SPHERE;
        if (DACOM_CRC::CompareStringsI(name, NAME_TRANS) == 0)
            return JOINT_TYPE_TRANS;
        if (DACOM_CRC::CompareStringsI(name, NAME_LOOSE) == 0)
            return JOINT_TYPE_LOOSE;
        return JOINT_TYPE_NONE;
    }

    // The Cons pass of ParseCmpndChildren.
    void ParseConsConstraints(ArchetypeHandle* handle, IFileSystem* fs)
    {
        if (fs->OpenNode(NAME_CONS) == 0)
            return;
        WIN32_FIND_DATAA findData;
        const int findHandle = fs->FindFirst(NAME_STAR, &findData);
        if (findHandle != (int)NO_FILE_HANDLE)
        {
            do
            {
                if (findData.cFileName[0] == '.')
                    continue;
                FileSystemDesc desc;
                desc.Init(findData.cFileName, NAME_FILE_SYSTEM);
                desc.FindHandle = (unsigned long)findHandle;
                const int file = fs->OpenByDesc(&desc);
                if (file == (int)NO_FILE_HANDLE)
                    continue;
                const unsigned long fileSize = fs->GetSize((unsigned long)file, 0);
                const unsigned long type = JointTypeFromName(findData.cFileName);
                const unsigned long recordSize = JointUTFRecordSize(type);
                if (type == JOINT_TYPE_NONE)
                {
                    FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                            "Engine: unknown joint type, probably random garbage");
                    // The file is skipped after the warning. The original goes on with
                    // RecordSize 0 and divides the file size by it.
                    fs->CloseFile((unsigned long)file);
                    continue;
                }
                ApplyConsFileRecords(handle, fs, file, type, recordSize, fileSize);
                fs->CloseFile((unsigned long)file);
            } while (fs->FindNext((unsigned long)findHandle, &findData) != 0);
            fs->FindClose((unsigned long)findHandle);
        }
        fs->OpenNode(NAME_PARENT_DOT);
    }

    // The text both part failures of ParseCmpndChildren report.
    const char* const CMPND_PART_FAIL_TEXT =
        "Engine: create_compound_archetype: unable to create part archetype, ignoring...";
} // namespace

// Load all parts before resolving constraints, which store pointers into the child array.
// Retail: 0x06620500
Genresult CEngineObject::ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs,
                                            IFileSystem* parentFs)
{
    if (!IsValidArchetype(handle))
        return GR_E_FAIL;

    std::size_t count = handle->Children.size();
    ArchetypeChild* child = AppendArchetypeChild(handle);
    if (LinkCmpndPartHandle(NAME_ROOT, cmpndFs, NO_FILE_HANDLE, parentFs, child) < 0)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, CMPND_PART_FAIL_TEXT);
        ShrinkArchetypeChildren(handle, count);
    }

    WIN32_FIND_DATAA findData;
    const int findHandle = cmpndFs->FindFirst(NAME_PART_STAR, &findData);
    if (findHandle != (int)NO_FILE_HANDLE)
    {
        do
        {
            count = handle->Children.size();
            child = AppendArchetypeChild(handle);
            if (LinkCmpndPartHandle(findData.cFileName, cmpndFs,
                                    (unsigned long)findHandle, parentFs, child) < 0)
            {
                ShrinkArchetypeChildren(handle, count);
                FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, CMPND_PART_FAIL_TEXT);
            }
        } while (cmpndFs->FindNext((unsigned long)findHandle, &findData) != 0);
        cmpndFs->FindClose((unsigned long)findHandle);
    }

    ParseConsConstraints(handle, cmpndFs);
    return GR_OK;
}

// The engine-component walk of CreateArchetypeHandle: CreateArchetype on every engine
// component. No checks.
void CEngineObject::FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem)
{
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->CreateArchetype(ToIndex(handle), fileSystem); });
}

// Reuse a known CRC. For new names, try compound parts before calling the components.
// Retail: 0x06621150
ArchetypeIndex DACOM_API CEngineObject::CreateArchetypeHandle(NameKey* name, IFileSystem* fileSystem)
{
    FileSystemDesc desc;
    desc.Init(NAME_CMPND, NAME_FILE_SYSTEM);
    IFileSystem* cmpndFs = nullptr;
    if (name->CRC == 0)
        return INVALID_ARCHETYPE_INDEX;

    ArchetypeHandle* existing = LookupArchetype(name);
    if (existing != INVALID_ARCHETYPE)
    {
        AddRefHandle(ToIndex(existing));
        return ToIndex(existing);
    }
    if (fileSystem == nullptr)
        return INVALID_ARCHETYPE_INDEX;

    ArchetypeHandle* handle = ArchetypeFromIndex(CreateCompoundArchetype(name));
    if (fileSystem->CreateInstance(&desc, (void**)&cmpndFs) < 0 ||
        ParseCmpndChildren(handle, cmpndFs, fileSystem) < 0)
        FanoutCreateArchetype(handle, fileSystem);

    if (cmpndFs != nullptr)
        cmpndFs->Release();
    return ToIndex(handle);
}

void CEngineObject::FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle)
{
    // DuplicateArchetype on every engine component, no tests.
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->DuplicateArchetype(ToIndex(newHandle), ToIndex(oldHandle)); });
}

// Only a leaf can be duplicated, and the destination name must be unused.
// Retail: 0x066212c0
ArchetypeIndex DACOM_API CEngineObject::DuplicateArchetype(ArchetypeIndex archetypeIndex,
                                                           NameKey* nameKey)
{
    if (archetypeIndex == INVALID_ARCHETYPE_INDEX)
        return INVALID_ARCHETYPE_INDEX;
    ArchetypeHandle* archIn = ArchetypeFromIndex(archetypeIndex);
    ArchetypeName* name = nameKey;
    if (archIn != nullptr && archIn->Children.size() != 0)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                "Engine: duplicate_archetype: arch_index is a compound archetype (not valid).");
        return INVALID_ARCHETYPE_INDEX;
    }
    if (LookupArchetype(name) != INVALID_ARCHETYPE)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                "Engine: duplicate_archetype: archetype name already exists in duplicate_archetype().");
        return INVALID_ARCHETYPE_INDEX;
    }

    ArchetypeHandle* newHandle = ArchetypeFromIndex(CreateCompoundArchetype(name));
    FanoutDuplicateArchetype(newHandle, archIn);
    return ToIndex(newHandle);
}

// An invalid handle returns 0.
// Retail: 0x066213b0
unsigned long DACOM_API CEngineObject::AddRefHandle(ArchetypeIndex archetypeIndex)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
        return 0;
    return handle->AddRef(this);
}

// Release child handles before notifying components of the final release.
// Retail: 0x066213d0
unsigned long DACOM_API CEngineObject::ReleaseHandle(ArchetypeIndex archetypeIndex)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
        return 0;
    const unsigned long count = handle->Release(this);
    if (count != 0)
        return count;

    ForEachEngineComponent([&](IEngineComponent* component)
    { component->DestroyArchetype(ToIndex(handle)); });

    if (m_Archetypes.erase(handle->CRC) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "Failed to find %s in archetype name map\n", handle->Name.c_str());
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, message);
    }

    // Destroy the handle and return its block to the pool.
    handle->~ArchetypeHandle();
    g_ArchetypeHandlePool.Free(handle);
    return 0;
}

// LookupArchetype, then AddRefHandle.
// Retail: 0x06621530
ArchetypeIndex DACOM_API CEngineObject::FindArchetype(NameKey* nameKey)
{
    ArchetypeName* name = nameKey;
    ArchetypeHandle* handle = LookupArchetype(name);
    if (handle != INVALID_ARCHETYPE)
        AddRefHandle(ToIndex(handle));
    return ToIndex(handle);
}

// Retail: 0x06621850
NameKey* DACOM_API CEngineObject::GetArchetypeName(NameKey* out, ArchetypeIndex archetypeIndex)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
    {
        out->Name = nullptr;
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->Name = handle->Name.c_str();
    out->CRC = handle->CRC;
    return out;
}

// The argument is an archetype handle; only INVALID_ARCHETYPE is tested.
// Retail: 0x06622360
Genresult DACOM_API CEngineObject::EnumerateArchetypeConstraints(
    ArchetypeIndex archetypeIndex, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*,
                                                          void*), void* context)
{
    if (archetypeIndex == INVALID_ARCHETYPE_INDEX)
        return GR_GENERIC;
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    for (ConstraintRecord& constraint : handle->Constraints)
    {
        if ((unsigned char)callback(ToIndex(constraint.ParentPart->Handle),
                                    ToIndex(constraint.ChildPart->Handle), &constraint.Joint, context) == 0)
            break;
    }
    return GR_OK;
}

// Only INVALID_ARCHETYPE is tested.
// Retail: 0x066223b0
Genresult DACOM_API CEngineObject::EnumerateArchetypeChildren(
    ArchetypeIndex archetypeIndex, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int,
                                                          void*), void* context)
{
    if (archetypeIndex == INVALID_ARCHETYPE_INDEX)
        return GR_GENERIC;
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    for (ArchetypeChild const& child : handle->Children)
    {
        if ((unsigned char)callback(archetypeIndex, ToIndex(child.Handle), 0, context) == 0)
            break;
    }
    return GR_OK;
}

// Retail: 0x06622400
unsigned long DACOM_API CEngineObject::IsCompoundArchetype(ArchetypeIndex archetypeIndex)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
        return 0;
    return handle->Children.size() != 0 ? 1 : 0;
}

// Find the archetype child record by nested handle.
// Retail: 0x06622450
void* DACOM_API CEngineObject::FindArchetypeChild(ArchetypeIndex archetypeIndex,
                                                  ArchetypeIndex childArchetypeIndex)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
        return nullptr;
    for (ArchetypeChild& child : handle->Children)
    {
        if (ToIndex(child.Handle) == childArchetypeIndex)
            return &child;
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    // Joint type to Cons record size.
    unsigned long JointUTFRecordSize(unsigned long type)
    {
        if (type == JOINT_TYPE_FIX || type == JOINT_TYPE_TRANS || type == JOINT_TYPE_LOOSE)
            return sizeof(ConsFixRecord);
        if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
            return sizeof(ConsRevRecord);
        if (type == JOINT_TYPE_CYL)
            return sizeof(ConsCylRecord);
        if (type == JOINT_TYPE_SPHERE)
            return sizeof(ConsSphereRecord);
        return 0;
    }
} // namespace
