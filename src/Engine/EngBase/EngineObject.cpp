// The Engine component (CEngineObject, IEngine): construction and teardown, engine component
// loading from [Engine] and the component lists, the search path, the IEngine methods that
// read and set the values of single instances, and the factory.
//
// Archetypes are in EngineArchetype.cpp, the instance tree and joints in EngineInstance.cpp,
// the engine-owned transforms and the free list in InstanceTransform.cpp.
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

Transform g_IdentityTransform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                 {0.0f, 0.0f, 0.0f}};

// Helpers local to this file.
namespace
{
    void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count);
    void DestroyChildNodeValue(EngineChildNode* node);

    // The list sentinel Construct builds for both component lists.
    EngineChildNode* CreateListSentinel()
    {
        EngineChildNode* sentinel =
            new EngineChildNode;
        sentinel->Next = sentinel;
        sentinel->Prev = sentinel;
        return sentinel;
    }
} // namespace

// Construct the engine in place with separate lists for aggregates and engine components.
// Retail: 0x0661f550
void CEngineObject::Construct()
{
    new (this) CEngineObject();
    m_SearchPath = nullptr;
    m_InstanceCacheValid = 0;
    m_ComponentList = CreateListSentinel();
    m_ComponentCount = 0;
    m_EngineComponentList = CreateListSentinel();
    m_EngineComponentCount = 0;
    m_Initialized = 0;
}

// Retail: 0x0661f750
void CEngineObject::Destruct()
{
    g_ArchetypeHandlePool.Drain();
    g_InstancePool.Drain();
    g_TransformPool.Drain();
    if (m_SearchPath != nullptr)
    {
        m_SearchPath->Release();
        m_SearchPath = nullptr;
    }
    m_InstanceCacheValid = 0;
    m_Instances.clear();
    m_Archetypes.clear();

    EngineChildNode* sentinel = m_ComponentList;
    EngineChildNode* node = sentinel->Next;
    while (node != sentinel)
    {
        node->Object->Release();
        EngineChildNode* next = node->Next;
        node->Prev->Next = next;
        next->Prev = node->Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = next;
    }

    EraseChildNodes(m_EngineComponentList->Next, m_EngineComponentList,
                    &m_EngineComponentCount);
    m_Initialized = 0;
    delete m_EngineComponentList;
    m_EngineComponentList = nullptr;
    m_EngineComponentCount = 0;
    EraseChildNodes(m_ComponentList->Next, m_ComponentList, &m_ComponentCount);
    delete m_ComponentList;
    m_ComponentList = nullptr;
    m_ComponentCount = 0;
    this->~CEngineObject();
}

// Helpers local to this file.
namespace
{
    // The status word of the load_engine_components aggregation NOTICE.
    const char* const STATUS_OK_TEXT = "[OK]";
    const char* const STATUS_FAILED_TEXT = "[FAILED]";

    // Node names occupy 0x30 bytes; preserve the existing bounded-copy policy.
    void BuildNodeName(char* buffer, const char* source)
    {
        if (source == nullptr)
        {
            buffer[0] = '\0';
            return;
        }
        const size_t length = std::strlen(source) + 1;
        std::memcpy(buffer, source, length < 0x30 ? length : 0x30);
    }

    // Keep the first token as the name and the last token after '=' as the value.
    // A token starting with a semicolon ends the line.
    void ParseEngineProfileLine(char* line, char** nameOut, const char** valueOut)
    {
        *nameOut = nullptr;
        *valueOut = nullptr;
        char* name = nullptr;
        const char* value = nullptr;
        unsigned char sawEquals = 0;
        char* token = std::strtok(line, " \t");
        while (token != nullptr)
        {
            if (token[0] == ';')
                break;
            if (name == nullptr)
                name = token;
            else if (sawEquals != 0)
                value = token;
            else if (token[0] == '=')
                sawEquals = 1;
            token = std::strtok(nullptr, " \t");
        }
        if (name != nullptr)
        {
            char* space = std::strchr(name, ' ');
            if (space != nullptr)
                *space = '\0';
            char* tab = std::strchr(name, '\t');
            if (tab != nullptr)
                *tab = '\0';
        }
        *nameOut = name;
        *valueOut = value;
    }
} // namespace

// Aggregate all entries before initialization, then collect the engine component interfaces.
// Retail: 0x0661f930
Genresult DACOM_API CEngineObject::LoadEngineComponents(IDAComponent* systemContainer)
{
    if (m_Initialized != 0)
        return GR_OK;

    if (systemContainer == nullptr)
    {
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__,
                "Engine: load_engine_components: system parameter is NULL, continuing with "
                "complete faith in the client...");
    }

    ICOManager* dacom = DACOM_Acquire();
    IProfileParser* parser = nullptr;
    if (dacom->QueryInterface(IID_IProfileParser, (void**)(&parser)) < 0)
    {
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                "Engine: load_engine_components: unable to acquire IID_IProfileParser");
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }

    void* section = parser->OpenSection(NAME_ENGINE, IProfileParser::OPEN_SECTION_FLAGS);
    if (section == nullptr)
    {
        m_Initialized = 1;
        if (parser != nullptr)
            parser->Release();
        return GR_OK;
    }

    char line[0x100];
    char nodeName[0x30];
    int lineIndex = 0;
    while (parser->ReadLine(section, lineIndex++, line, sizeof(line)) != 0)
    {
        char* name = nullptr;
        const char* value = nullptr;
        ParseEngineProfileLine(line, &name, &value);
        if (name == nullptr)
            continue;

        IDAComponent* componentInner = nullptr;
        void* created = nullptr;
        EngineComponentDesc desc;
        desc.Size = AGG_DESC_SIZE_ANIMATION;
        desc.InterfaceName = name;
        desc.Outer = this;
        desc.InnerOut = &componentInner;
        desc.Value = value;
        desc.SystemContainer = systemContainer;

        const char* status = STATUS_FAILED_TEXT;
        if (dacom->CreateInstance(&desc, &created) >= 0)
        {
            status = STATUS_OK_TEXT;
            BuildNodeName(nodeName, name);
            m_ComponentList->Insert(&m_ComponentCount, nodeName,
                                        componentInner);
        }

        char notice[0x1FF0];
        std::sprintf(notice, "ENGINE::load_engine_components: aggregation of '%s' [%s] returned %s\n",
                     name, TextOrEmpty(value), status);
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, notice);
    }

    // Restart initialization at the head after removing a failed component.
    EngineChildNode* sentinel = m_ComponentList;
    IAggregateComponent* aggregate = nullptr;
    EngineChildNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (aggregate != nullptr)
        {
            aggregate->Release();
            aggregate = nullptr;
        }
        if (node->Object->QueryInterface(IID_IAggregateComponent,
                                         (void**)(&aggregate)) >= 0 &&
            aggregate->Initialize() >= 0)
        {
            node = node->Next;
            continue;
        }

        char warning[0x1FF0];
        std::sprintf(warning,
                     "ENGINE::load_engine_components: initialization of '%s' failed, removing "
                     "from aggregate\n",
                     node->Name);
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, warning);
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = m_ComponentList->Next;
    }
    if (aggregate != nullptr)
    {
        aggregate->Release();
        aggregate = nullptr;
    }

    // The aggregate keeps each component alive after the query reference is released.
    sentinel = m_ComponentList;
    for (node = sentinel->Next; node != sentinel; node = node->Next)
    {
        IDAComponent* engineComponent = nullptr;
        if (node->Object->QueryInterface(IID_IEngineComponent,
                                         (void**)(&engineComponent)) < 0)
            continue;
        engineComponent->Release();
        BuildNodeName(nodeName, node->Name);
        m_EngineComponentList->Insert(&m_EngineComponentCount, nodeName,
                                          engineComponent);
    }

    m_Initialized = 1;
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// Only the callback's low byte is tested.
// Retail: 0x0661fda0
unsigned long DACOM_API CEngineObject::EnumerateEngineComponents(
    int(__cdecl* callback)(const char*, void*))
{
    if (callback == nullptr)
        return m_EngineComponentCount;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if ((unsigned char)(callback(node->Name, node->Object)) == 0)
            break;
    }
    return m_EngineComponentCount;
}

// Retail: 0x0661fdf0
Genresult DACOM_API CEngineObject::SetSearchPath(const char* path)
{
    IDAComponent* created = nullptr;
    if (path == nullptr)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "Engine: set_search_path: path is NULL");
    }
    else
    {
        ComponentDesc desc;
        desc.Size = AGG_DESC_SIZE_SEARCH_PATH;
        desc.InterfaceName = NAME_SEARCH_PATH;
        if (DACOM_Acquire()->CreateInstance(&desc,
                                            (void**)(&created)) >= 0)
        {
            (static_cast<ISearchPath*>((void*)created))->SetPath(path);
            ReplaceSearchPath(created);
            if (created != nullptr)
                return (Genresult)(created->Release());
            return GR_OK;
        }
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                "Engine: set_search_path: unable to create search path");
    }
    if (created != nullptr)
        return (Genresult)(created->Release());
    return GR_OK;
}

// The smart-pointer assignment into m_SearchPath that SetFilesystem, SetSearchPath and
// CreateFileSystem share.
void CEngineObject::ReplaceSearchPath(IDAComponent* newPath)
{
    if (m_SearchPath == newPath)
        return;
    if (m_SearchPath != nullptr)
    {
        m_SearchPath->Release();
        m_SearchPath = nullptr;
    }
    m_SearchPath = newPath;
    if (newPath != nullptr)
        newPath->AddRef();
}

// Returns 0.
// Retail: 0x0661fee0
Genresult DACOM_API CEngineObject::SetFilesystem(IDAComponent* newPath)
{
    ReplaceSearchPath(newPath);
    return GR_OK;
}

// Retail: 0x0661ff20
Genresult DACOM_API CEngineObject::QuerySearchPath(char* dest, unsigned long maxChars)
{
    ISearchPath* searchPathIface = nullptr;
    if (m_SearchPath != nullptr &&
        m_SearchPath->QueryInterface(IID_ISearchPath,
                                         (void**)(&searchPathIface)) >= 0)
    {
        const Genresult result = searchPathIface->GetPath(dest, maxChars);
        if (searchPathIface != nullptr)
            searchPathIface->Release();
        return result;
    }
    *dest = 0;
    if (searchPathIface != nullptr)
        searchPathIface->Release();
    return GR_OK;
}

// Return a reference to the search path or to the component manager as a fallback.
// Retail: 0x0661ff90
Genresult DACOM_API CEngineObject::GetSearchPath(IDAComponent** out)
{
    *out = m_SearchPath;
    if (*out == nullptr)
        *out = DACOM_Acquire();
    return (Genresult)(static_cast<IDAComponent*>(*out)->AddRef());
}

// Helpers local to this file.
namespace
{
    // Only these two forms count.
    bool IsAbsoluteFilePath(const char* path)
    {
        if (path[1] == ':')
            return true;
        if (path[0] == '\\' && path[1] == '\\')
            return true;
        return false;
    }
} // namespace

// An explicit factory takes precedence. Otherwise absolute paths bypass the search path.
// Retail: 0x0661ffc0
Genresult DACOM_API CEngineObject::CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory)
{
    if (path == nullptr || out == nullptr)
        return GR_INVALID_PARMS;

    FileSystemDesc desc;
    desc.Init(path, NAME_FILE_SYSTEM);

    // Every candidate is called through CreateInstance: a component factory, the COManager, or
    // whatever m_SearchPath holds.
    IComponentFactory* creator = factory;
    if (creator == nullptr)
    {
        if (IsAbsoluteFilePath(path))
        {
            creator = static_cast<IComponentFactory*>((void*)(DACOM_Acquire()));
        }
        else
        {
            if (m_SearchPath == nullptr)
                ReplaceSearchPath(DACOM_Acquire());
            creator = static_cast<IComponentFactory*>((void*)(m_SearchPath));
        }
    }
    return creator->CreateInstance(&desc, (void**)out);
}

// QueryArchetype on every engine component; the first result >= 0 wins.
// Retail: 0x06621560
Genresult DACOM_API CEngineObject::QueryEngineComponent(ArchetypeIndex archetype,
                                                         const char* iid, void** out)
{
    *out = nullptr;
    if (archetype == INVALID_ARCHETYPE_INDEX || iid == nullptr)
        return GR_INVALID_PARMS;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        const Genresult result = AsEngineComponent(node->Object)->QueryArchetype(
            archetype, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

// The instance's Archetype, AddRef'd.
// Retail: 0x066218a0
ArchetypeIndex DACOM_API CEngineObject::GetInstanceArchetype(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    AddRefHandle((ArchetypeIndex)instance->Archetype);
    return (ArchetypeIndex)instance->Archetype;
}

// Only INVALID_INSTANCE is tested. Returns 0.
// Retail: 0x066219b0
Genresult DACOM_API CEngineObject::GetInstanceTransformObject(InstanceIndex instanceIndex,
                                                              IEngineInstance** out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    *out = nullptr;
    if (instance != INVALID_INSTANCE)
        *out = instance->Callbacks;
    return GR_OK;
}

// QueryInstance on every engine component. Only INVALID_INSTANCE is rejected.
// Retail: 0x066219d0
Genresult DACOM_API CEngineObject::QueryInstance(InstanceIndex instanceIndex, const char* iid,
                                                 void** out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    *out = nullptr;
    if (instance == INVALID_INSTANCE || iid == nullptr)
        return GR_INVALID_PARMS;
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        const Genresult result = AsEngineComponent(node->Object)->QueryInstance((InstanceIndex)instance, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

// Returns 0.
// Retail: 0x06621a40
Genresult DACOM_API CEngineObject::SetInstanceUserData(InstanceIndex instanceIndex, void* value)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (IsValidInstance(instance))
        instance->UserData = value;
    return GR_OK;
}

// Retail: 0x06621a60
void* DACOM_API CEngineObject::GetInstanceUserData(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return nullptr;
    return instance->UserData;
}

// SetExtentAndInvalidate. Returns 0.
// Retail: 0x06621a80
Genresult DACOM_API CEngineObject::SetInstanceExtent(InstanceIndex instanceIndex,
                                                     unsigned long flags, float extent,
                                                      const Vector* center)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return GR_OK;
    instance->SetExtentAndInvalidate(extent, center, (unsigned char)(flags & INSTANCE_EXTENT_SELF));
    return GR_OK;
}

// Bit 0 requests the instance alone. Otherwise include its descendants in the sphere.
// Retail: 0x06621ab0
Genresult DACOM_API CEngineObject::GetInstanceExtent(InstanceIndex instanceIndex,
                                                     unsigned long flags,
                                                      float* outExtent, Vector* outCenter)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
    {
        *outExtent = -1.0f;
        outCenter->z = 0.0f;
        outCenter->y = 0.0f;
        outCenter->x = 0.0f;
        return GR_OK;
    }
    if ((flags & INSTANCE_EXTENT_SELF) != 0)
    {
        instance->ComputeInstanceExtent(0, outExtent, outCenter);
        return GR_OK;
    }
    instance->ComputeInstanceExtent(1, outExtent, outCenter);
    return GR_OK;
}

void DACOM_API CEngineObject::SetInstancePosition(InstanceIndex instanceIndex,
                                                  const Vector* position)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetPosition((long)instance, *position);
}

// The transform's GetPosition; the identity's translation for an invalid instance.
// Retail: 0x06621b40
const Vector* DACOM_API CEngineObject::GetInstancePosition(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return &g_IdentityTransform.translation;
    return &instance->Callbacks->GetPosition((long)instance);
}

// The transform's SetOrientation.
// Retail: 0x06621b70
void DACOM_API CEngineObject::SetInstanceOrientation(InstanceIndex instanceIndex,
                                                     const Matrix* rows)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetOrientation((long)instance, *rows);
}

// The transform's GetOrientation; the identity rotation for an invalid instance.
// Retail: 0x06621ba0
const Matrix* DACOM_API CEngineObject::GetInstanceOrientation(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return &g_IdentityTransform.rotation;
    return &instance->Callbacks->GetOrientation((long)instance);
}

// The transform's SetTransform.
// Retail: 0x06621bd0
void DACOM_API CEngineObject::SetInstanceMatrix(InstanceIndex instanceIndex, const Transform* xform)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetTransform((long)instance, *xform);
}

// The transform's GetTransform; the identity itself for an invalid instance.
// Retail: 0x06621c00
const Transform* DACOM_API CEngineObject::GetInstanceTransform(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return &g_IdentityTransform;
    return &instance->Callbacks->GetTransform((long)instance);
}

// Returns the zero translation of the identity, not the matrix. GetIdentityMatrix2 has the
// same body and shares its address.
// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix(void* param1)
{
    (void)param1;
    return &g_IdentityTransform.translation.x;
}

// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix2(void* param1)
{
    (void)param1;
    return &g_IdentityTransform.translation.x;
}

// The transform's SetInstanceFlags.
// Retail: 0x06621c40
void DACOM_API CEngineObject::SetTransformUser(InstanceIndex instanceIndex, unsigned long userValue)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    void* user = (void*)userValue;
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetInstanceFlags((long)instance, (unsigned long)user);
}

// The transform's GetInstanceFlags.
// Retail: 0x06621c70
unsigned long DACOM_API CEngineObject::GetTransformUser(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return 0;
    return instance->Callbacks->GetInstanceFlags((long)instance);
}

// IEngine and IEngine2 first, then each aggregated component.
// Retail: 0x06621ca0
Genresult DACOM_API CEngineObject::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(IID_IEngine, iid) == 0 || std::strcmp(IID_IEngine2, iid) == 0)
    {
        AddRef();
        *out = this;
        return GR_OK;
    }

    *out = nullptr;
    EngineChildNode* sentinel = m_ComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if (node->Object->QueryInterface(iid, out) >= 0)
            return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Always -1.
// Retail: 0x06612df0
unsigned long DACOM_API CEngineObject::RejectOperation(void* param1, void* param2)
{
    (void)param1;
    (void)param2;
    return 0xFFFFFFFF;
}

// Retail: 0x06622480
InstanceIndex DACOM_API CEngineObject::GetInstanceRoot(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return (InstanceIndex)INVALID_INSTANCE;
    return (InstanceIndex)instance->Root();
}

// Retail: 0x066224b0
InstanceIndex DACOM_API CEngineObject::GetInstanceParent(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance) || instance->Parent == nullptr)
        return (InstanceIndex)INVALID_INSTANCE;
    return (InstanceIndex)instance->Parent;
}

// Start at the first child. RELATED_CHILDREN follows siblings only. Otherwise walk depth first.
// Retail: 0x066224d0
InstanceIndex DACOM_API CEngineObject::GetRelatedInstance(InstanceIndex fromIndex,
                                                          unsigned long flags,
                                                          InstanceIndex cursorIndex)
{
    EngineInstance* from = reinterpret_cast<EngineInstance*>(fromIndex);
    EngineInstance* cursor = reinterpret_cast<EngineInstance*>(cursorIndex);
    EngineInstance* root = IsValidInstance(from) ? from : nullptr;
    EngineInstance* node = IsValidInstance(cursor) ? cursor : nullptr;
    if (root == nullptr)
        return (InstanceIndex)INVALID_INSTANCE;
    if (node == nullptr)
        return (InstanceIndex)(root->FirstChild != nullptr ? root->FirstChild : INVALID_INSTANCE);
    if ((flags & RELATED_CHILDREN) != 0)
        return (InstanceIndex)(node->NextSibling != nullptr ? node->NextSibling : INVALID_INSTANCE);
    if (node->FirstChild != nullptr)
        return (InstanceIndex)node->FirstChild;
    while (node != nullptr)
    {
        if (node->NextSibling != nullptr)
            return (InstanceIndex)node->NextSibling;
        node = node->Parent;
        if (node == root)
            break;
    }
    return (InstanceIndex)INVALID_INSTANCE;
}

// Name is the part child (PartChild, whose name leads the record), CRC its CRC. A root
// instance (no ParentArchetype) gets the empty name.
// Retail: 0x06622530
NameKey* DACOM_API CEngineObject::GetInstanceName(NameKey* out, InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (out == nullptr)
        return nullptr;
    if (!IsValidInstance(instance) || instance->ParentArchetype == nullptr)
    {
        out->Name = nullptr;
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->Name = (char*)(instance->PartChild);
    if (instance->PartChild != nullptr)
        out->CRC = instance->PartChild->CRC;
    else
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
    return out;
}

// Relative, or null for a root.
// Retail: 0x06622580
EngineJointBlock* DACOM_API CEngineObject::GetInstanceRelative(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance) || instance->Parent == nullptr)
        return nullptr;
    return &instance->Relative;
}

// List insert before this node: a new node with a copy of the name and the object.
// Retail: 0x066235d0
void EngineChildNode::Insert(unsigned long* count, const char* childName, IDAComponent* childObject)
{
    EngineChildNode* node = new EngineChildNode;
    node->Next = this;
    node->Prev = Prev != nullptr ? Prev : node;
    Prev = node;
    node->Prev->Next = node;
    std::memcpy(node->Name, childName, sizeof(node->Name));
    node->Object = childObject;
    *count += 1;
}

// Helpers local to this file.
namespace
{
    // List erase of [First, Last).
    // Retail: 0x06623620
    void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count)
    {
        EngineChildNode* node = first;
        while (node != last)
        {
            EngineChildNode* next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            DestroyChildNodeValue(node);
            delete node;
            *count -= 1;
            node = next;
        }
    }
} // namespace

// Retail: 0x06625380
Genresult DACOM_API CEngineFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != AGG_DESC_SIZE_ENGINE || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CEngineObject* object = static_cast<CEngineObject*>(std::calloc(1, sizeof(CEngineObject)));
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->Construct();
    object->SetRefCount(1);
    *out = object;
    return GR_OK;
}

// Retail: 0x06625460
unsigned long DACOM_API CEngineObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// At zero the count is pinned to 1 before the dtor runs.
// Retail: 0x06625470
unsigned long DACOM_API CEngineObject::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    Destruct();
    std::free(this);
    return 0;
}

// Helpers local to this file.
namespace
{
    // The node value's destructor: zeroes Name[0] and Object.
    void DestroyChildNodeValue(EngineChildNode* node)
    {
        node->Name[0] = '\0';
        node->Object = nullptr;
    }
} // namespace

// Empty; returns GR_GENERIC. NoOp43 and the hardpoint's UpdateInstance share the address.
// Retail: 0x06626ce0
Genresult DACOM_API CEngineObject::NoOp41(void* param1, void* param2)
{
    (void)param1;
    (void)param2;
    return GR_GENERIC;
}

// Retail: 0x06626ce0
Genresult DACOM_API CEngineObject::NoOp43(void* param1, void* param2)
{
    (void)param1;
    (void)param2;
    return GR_GENERIC;
}
