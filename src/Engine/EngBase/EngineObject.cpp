// The Engine component (CEngineObject, IEngine): construction and teardown, engine component
// loading from [Engine] and the component lists, the search path, and the IEngine methods that
// read and set the values of single instances.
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
#include "Decomp/TextBuffer.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

// Variables local to this file.
namespace
{
    // The answer for an instance that does not exist.
    Transform s_IdentityTransform = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                     {0.0f, 0.0f, 0.0f}};
} // namespace

// Retail: 0x0661f550
CEngineObject::CEngineObject()
{
}

// Retail: 0x0661f750
CEngineObject::~CEngineObject()
{
    g_ArchetypeHandlePool.Drain();
    g_InstancePool.Drain();
    g_TransformPool.Drain();
    if (m_SearchPath != nullptr)
        m_SearchPath->Release();
    m_Instances.clear();
    m_Archetypes.clear();

    // A component is still in the list while it is released.
    while (!m_Components.empty())
    {
        m_Components.front().Object->Release();
        m_Components.pop_front();
    }
    m_EngineComponents.clear();
}

// Helpers local to this file.
namespace
{
    const char* const STATUS_OK_TEXT = "[OK]";
    const char* const STATUS_FAILED_TEXT = "[FAILED]";

    // The name is the first word and the value the last word after '='. A word that starts with a
    // semicolon ends the line.
    void ParseEngineProfileLine(char* line, char** nameOut, const char** valueOut)
    {
        char* name = nullptr;
        const char* value = nullptr;
        bool sawEquals = false;
        char* token = std::strtok(line, " \t");
        while (token != nullptr)
        {
            if (token[0] == ';')
                break;
            if (name == nullptr)
                name = token;
            else if (sawEquals)
                value = token;
            else if (token[0] == '=')
                sawEquals = true;
            token = std::strtok(nullptr, " \t");
        }
        *nameOut = name;
        *valueOut = value;
    }
} // namespace

// Each "name = value" line of [Engine] creates a component aggregated into the engine and logs the
// result.
void CEngineObject::AggregateEngineSection(ICOManager* dacom, IProfileParser* parser,
                                           void* section, IDAComponent* systemContainer)
{
    char line[0x100];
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
        desc.Size = sizeof(desc);
        desc.InterfaceName = name;
        desc.Outer = this;
        desc.InnerOut = &componentInner;
        desc.Value = value;
        desc.SystemContainer = systemContainer;

        const char* status = STATUS_FAILED_TEXT;
        if (dacom->CreateInstance(&desc, &created) >= 0)
        {
            status = STATUS_OK_TEXT;
            m_Components.push_back({name, componentInner});
        }

        char notice[FDUMP_TEXT_SIZE];
        FormatToBuffer(notice, "ENGINE::load_engine_components: aggregation of '%s' [%s] returned %s\n",
                       name, TextOrEmpty(value), status);
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, notice);
    }
}

// A component that fails is taken off the list but not released, and the loop starts again at the
// first component.
void CEngineObject::InitializeAggregates()
{
    IAggregateComponent* aggregate = nullptr;
    std::list<EngineComponentEntry>::iterator node = m_Components.begin();
    while (node != m_Components.end())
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
            ++node;
            continue;
        }

        char warning[FDUMP_TEXT_SIZE];
        FormatToBuffer(warning, "ENGINE::load_engine_components: initialization of '%s' failed, "
                       "removing from aggregate\n",
                       node->Name.c_str());
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, warning);
        m_Components.erase(node);
        node = m_Components.begin();
    }
    if (aggregate != nullptr)
        aggregate->Release();
}

// The list holds borrowed facets; m_Components keeps the components alive.
void CEngineObject::CollectEngineComponents()
{
    for (EngineComponentEntry& entry : m_Components)
    {
        IDAComponent* engineComponent = nullptr;
        if (entry.Object->QueryInterface(IID_IEngineComponent,
                                         (void**)(&engineComponent)) < 0)
            continue;
        engineComponent->Release();
        m_EngineComponents.push_back({entry.Name, engineComponent});
    }
}

// Every component exists before the first one is initialised.
// Retail: 0x0661f930
Genresult DACOM_API CEngineObject::LoadEngineComponents(IDAComponent* systemContainer)
{
    if (m_Initialized)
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
    if (section != nullptr)
    {
        AggregateEngineSection(dacom, parser, section, systemContainer);
        InitializeAggregates();
        CollectEngineComponents();
    }
    m_Initialized = true;
    parser->Release();
    return GR_OK;
}

// The callback's result is tested as a byte.
// Retail: 0x0661fda0
unsigned long DACOM_API CEngineObject::EnumerateEngineComponents(
    int(__cdecl* callback)(const char*, void*))
{
    if (callback != nullptr)
    {
        for (EngineComponentEntry const& entry : m_EngineComponents)
        {
            if ((unsigned char)(callback(entry.Name.c_str(), entry.Object)) == 0)
                break;
        }
    }
    return (unsigned long)m_EngineComponents.size();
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
        desc.Size = sizeof(desc);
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

// The search path with a new reference, or the component manager when there is none.
// Retail: 0x0661ff90
Genresult DACOM_API CEngineObject::GetSearchPath(IDAComponent** out) const
{
    *out = m_SearchPath;
    if (*out == nullptr)
        *out = DACOM_Acquire();
    return (Genresult)(static_cast<IDAComponent*>(*out)->AddRef());
}

// Helpers local to this file.
namespace
{
    bool IsAbsoluteFilePath(const char* path)
    {
        if (path[1] == ':')
            return true;
        if (path[0] == '\\' && path[1] == '\\')
            return true;
        return false;
    }
} // namespace

// A factory from the caller is used first. An absolute path does not use the search path.
// Retail: 0x0661ffc0
Genresult DACOM_API CEngineObject::CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory)
{
    if (path == nullptr || out == nullptr)
        return GR_INVALID_PARMS;

    FileSystemDesc desc;
    desc.Init(path, NAME_FILE_SYSTEM);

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

// The first component that answers wins.
// Retail: 0x06621560
Genresult DACOM_API CEngineObject::QueryEngineComponent(ArchetypeIndex archetype,
                                                         const char* iid, void** out)
{
    *out = nullptr;
    if (archetype == INVALID_ARCHETYPE_INDEX || iid == nullptr)
        return GR_INVALID_PARMS;

    for (EngineComponentEntry const& entry : m_EngineComponents)
    {
        const Genresult result = AsEngineComponent(entry.Object)->QueryArchetype(
            archetype, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return GR_GENERIC;
}

// With a new reference.
// Retail: 0x066218a0
ArchetypeIndex DACOM_API CEngineObject::GetInstanceArchetype(InstanceIndex instanceIndex)
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return INVALID_ARCHETYPE_INDEX;
    AddRefHandle(ToIndex(instance->Archetype));
    return ToIndex(instance->Archetype);
}

// Retail: 0x066219b0
Genresult DACOM_API CEngineObject::GetInstanceTransformObject(InstanceIndex instanceIndex,
                                                              IEngineInstance** out) const
{
    *out = nullptr;
    if (instanceIndex != INVALID_INSTANCE_INDEX)
        *out = InstanceFromIndex(instanceIndex)->Callbacks;
    return GR_OK;
}

// Retail: 0x066219d0
Genresult DACOM_API CEngineObject::QueryInstance(InstanceIndex instanceIndex, const char* iid,
                                                 void** out)
{
    *out = nullptr;
    if (instanceIndex == INVALID_INSTANCE_INDEX || iid == nullptr)
        return GR_INVALID_PARMS;
    for (EngineComponentEntry const& entry : m_EngineComponents)
    {
        const Genresult result = AsEngineComponent(entry.Object)->QueryInstance(instanceIndex, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return GR_GENERIC;
}

// Retail: 0x06621a40
Genresult DACOM_API CEngineObject::SetInstanceUserData(InstanceIndex instanceIndex, void* value)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance != nullptr)
        instance->UserData = value;
    return GR_OK;
}

// Retail: 0x06621a60
void* DACOM_API CEngineObject::GetInstanceUserData(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return nullptr;
    return instance->UserData;
}

// Retail: 0x06621a80
Genresult DACOM_API CEngineObject::SetInstanceExtent(InstanceIndex instanceIndex,
                                                     unsigned long flags, float extent,
                                                      const Vector* center)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return GR_OK;
    instance->SetExtentAndInvalidate(extent, center, (flags & INSTANCE_EXTENT_SELF) != 0);
    return GR_OK;
}

// Bit 0 of flags asks for the instance alone; otherwise the sphere includes its descendants.
// Retail: 0x06621ab0
Genresult DACOM_API CEngineObject::GetInstanceExtent(InstanceIndex instanceIndex,
                                                     unsigned long flags,
                                                      float* outExtent, Vector* outCenter)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
    {
        *outExtent = INVALID_EXTENT;
        *outCenter = {0.0f, 0.0f, 0.0f};
        return GR_OK;
    }
    if ((flags & INSTANCE_EXTENT_SELF) != 0)
    {
        instance->ComputeInstanceExtent(false, outExtent, outCenter);
        return GR_OK;
    }
    instance->ComputeInstanceExtent(true, outExtent, outCenter);
    return GR_OK;
}

void DACOM_API CEngineObject::SetInstancePosition(InstanceIndex instanceIndex,
                                                  const Vector* position)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return;
    instance->Callbacks->SetPosition(ToIndex(instance), *position);
}

// Retail: 0x06621b40
const Vector* DACOM_API CEngineObject::GetInstancePosition(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return &s_IdentityTransform.translation;
    return &instance->Callbacks->GetPosition(ToIndex(instance));
}

// Retail: 0x06621b70
void DACOM_API CEngineObject::SetInstanceOrientation(InstanceIndex instanceIndex,
                                                     const Matrix* rows)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return;
    instance->Callbacks->SetOrientation(ToIndex(instance), *rows);
}

// Retail: 0x06621ba0
const Matrix* DACOM_API CEngineObject::GetInstanceOrientation(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return &s_IdentityTransform.rotation;
    return &instance->Callbacks->GetOrientation(ToIndex(instance));
}

// Retail: 0x06621bd0
void DACOM_API CEngineObject::SetInstanceMatrix(InstanceIndex instanceIndex, const Transform* xform)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return;
    instance->Callbacks->SetTransform(ToIndex(instance), *xform);
}

// Retail: 0x06621c00
const Transform* DACOM_API CEngineObject::GetInstanceTransform(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return &s_IdentityTransform;
    return &instance->Callbacks->GetTransform(ToIndex(instance));
}

// Returns the translation of the identity transform, not its matrix.
// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix(void* unused) const
{
    (void)unused;
    return &s_IdentityTransform.translation.x;
}

// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix2(void* unused) const
{
    (void)unused;
    return &s_IdentityTransform.translation.x;
}

// Retail: 0x06621c40
void DACOM_API CEngineObject::SetTransformUser(InstanceIndex instanceIndex, unsigned long userValue)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return;
    instance->Callbacks->SetInstanceFlags(ToIndex(instance), userValue);
}

// Retail: 0x06621c70
unsigned long DACOM_API CEngineObject::GetTransformUser(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return 0;
    return instance->Callbacks->GetInstanceFlags(ToIndex(instance));
}

IDAComponent* CEngineObject::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_IEngine) == 0 || std::strcmp(iid, IID_IEngine2) == 0)
        return this;
    return nullptr;
}

// Retail: 0x06621ca0
Genresult DACOM_API CEngineObject::QueryInterface(const char* iid, void** out)
{
    if (CCountedComponent::QueryInterface(iid, out) == GR_OK)
        return GR_OK;

    for (EngineComponentEntry const& entry : m_Components)
    {
        if (entry.Object->QueryInterface(iid, out) >= 0)
            return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x06622480
InstanceIndex DACOM_API CEngineObject::GetInstanceRoot(InstanceIndex instanceIndex)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return INVALID_INSTANCE_INDEX;
    return ToIndex(instance->Root());
}

// Retail: 0x066224b0
InstanceIndex DACOM_API CEngineObject::GetInstanceParent(InstanceIndex instanceIndex) const
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr || instance->Parent == nullptr)
        return INVALID_INSTANCE_INDEX;
    return ToIndex(instance->Parent);
}

// Starts at the first child. RELATED_CHILDREN visits the children only, otherwise the walk visits
// all descendants depth first.
// Retail: 0x066224d0
InstanceIndex DACOM_API CEngineObject::GetRelatedInstance(InstanceIndex fromIndex,
                                                          unsigned long flags,
                                                          InstanceIndex cursorIndex) const
{
    EngineInstance const* root = InstanceFromIndex(fromIndex);
    EngineInstance const* node = InstanceFromIndex(cursorIndex);
    if (root == nullptr)
        return INVALID_INSTANCE_INDEX;
    if (node == nullptr)
        return root->FirstChild != nullptr ? ToIndex(root->FirstChild) : INVALID_INSTANCE_INDEX;
    if ((flags & RELATED_CHILDREN) != 0)
        return node->NextSibling != nullptr ? ToIndex(node->NextSibling) : INVALID_INSTANCE_INDEX;
    if (node->FirstChild != nullptr)
        return ToIndex(node->FirstChild);
    while (node != nullptr)
    {
        if (node->NextSibling != nullptr)
            return ToIndex(node->NextSibling);
        node = node->Parent;
        if (node == root)
            break;
    }
    return INVALID_INSTANCE_INDEX;
}

// A root has no part and gets an empty name.
// Retail: 0x06622530
NameKey* DACOM_API CEngineObject::GetInstanceName(NameKey* out, InstanceIndex instanceIndex)
{
    EngineInstance const* instance = InstanceFromIndex(instanceIndex);
    if (out == nullptr)
        return nullptr;
    if (instance == nullptr || instance->ParentArchetype == nullptr ||
        instance->PartChild == nullptr)
    {
        out->Name = nullptr;
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->Name = instance->PartChild->Name;
    out->CRC = instance->PartChild->CRC;
    return out;
}

// Null for a root.
// Retail: 0x06622580
EngineJointBlock* DACOM_API CEngineObject::GetInstanceRelative(InstanceIndex instanceIndex)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr || instance->Parent == nullptr)
        return nullptr;
    return &instance->Relative;
}
