// The SystemContainer component: creates the components listed in the [System] section of DACOM.INI
// and passes interface queries on to them. docs/re/system.md describes it.
//
// Retail: system.dll, Src\System\SysContainer.cpp.

#include "DACOM/DACOM.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "LuaProfile/LuaProfile.h"
#include "System/System.h"

#include <new>
#include <stddef.h>
#include <stdint.h>
#include <string.h>


// Constants local to this file.
namespace
{
    const char COMPONENT_NAME[] = "SystemContainer";
    const char SYSTEM_SECTION[] = "System";
    const char STATUS_OK_TEXT[] = "[OK]";
    const char STATUS_FAILED_TEXT[] = "[FAILED]";
    const char EMPTY_EXTRA[] = "";
    const char LOAD_FORMAT[] = "SystemContainer: LoadSystemComponents: Loading '%s' [%s] returned %s";
    const char FDUMP_PREFIX[] = "%s(%d) : NOTICE:General:%s";
    const unsigned int FDUMP_SCRATCH_SIZE = 0x2000;
    const unsigned int LINE_BUFFER_SIZE = 0x100;
} // namespace

// A component that wants to know about the shutdown.
struct ISystemComponent : IDAComponent
{
    virtual Genresult DACOM_API Initialize() = 0; // not called by the container
    virtual Genresult DACOM_API Shutdown() = 0;
};

// A component. Object, SystemComponent and Aggregate hold no reference; Inner keeps the component
// alive.
struct ComponentNode
{
    ComponentNode* Next;
    IDAComponent* Inner;
    IDAComponent* Object;
    ISystemComponent* SystemComponent;
    IAggregateComponent* Aggregate;
};

class CSystemContainer final : public CAggregatedComponent<CSystemContainer, ISystemContainer>
{
public:
    CSystemContainer();
    ~CSystemContainer();

    // ISystemContainer, also as IAggregateComponent and as ISystemComponent.
    IDAComponent* FindInterface(const char* iid);

    // The container's own interfaces, then those of the children in insertion order.
    Genresult NonDelegatingQueryInterface(const char* iid, void** out);

    Genresult DACOM_API Initialize() override;
    Genresult DACOM_API Shutdown() override;
    Genresult DACOM_API LoadSystemComponents() override;
    Genresult DACOM_API UnloadSystemComponents() override;
    Genresult DACOM_API AddComponent(ComponentDesc* desc) override;

    // Appends the node to the component list and probes its system and aggregate faces.
    void LinkAndProbeNode(ComponentNode* node);

private:
    void LoadComponentLine(char* line);

    ComponentNode* m_Head;
    ComponentNode* m_Tail;
    bool m_Loaded;
};

class CSystemContainerFactory final : public CComponentFactoryOf<CSystemContainer, ISystemContainer>
{
public:
    using CComponentFactoryOf::CComponentFactoryOf;

    // Refuses a descriptor whose Value is "SystemContainer".
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

ICOManager* g_Dacom = nullptr;
HMODULE g_Module = nullptr;

// Helpers local to this file.
namespace
{
    void ReleaseNodeInner(ComponentNode* node)
    {
        if (node->Inner != nullptr)
        {
            node->Inner->Release();
            node->Inner = nullptr;
        }
    }

} // namespace

void CSystemContainer::LinkAndProbeNode(ComponentNode* node)
{
    if (m_Tail != nullptr)
        m_Tail->Next = node;
    else
        m_Head = node;
    m_Tail = node;

    if (node->Inner->QueryInterface(IID_ISystemComponent,
                                    reinterpret_cast<void**>(&node->SystemComponent)) == GR_OK)
        node->SystemComponent->Release();

    if (node->Inner->QueryInterface(IID_IAggregateComponent,
                                    reinterpret_cast<void**>(&node->Aggregate)) == GR_OK)
        node->Aggregate->Release();
}

IDAComponent* CSystemContainer::FindInterface(const char* iid)
{
    if (strcmp(iid, IID_ISystemContainer) == 0 || strcmp(iid, IID_IAggregateComponent) == 0 ||
        strcmp(iid, IID_ISystemComponent) == 0)
        return this;
    return nullptr;
}

Genresult CSystemContainer::NonDelegatingQueryInterface(const char* iid, void** out)
{
    if (CAggregatedComponent::NonDelegatingQueryInterface(iid, out) == GR_OK)
        return GR_OK;

    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        Genresult result = node->Inner->QueryInterface(iid, out);
        if (result == GR_OK)
            return result;
        node = node->Next;
    }
    return GR_INTERFACE_UNSUPPORTED;
}

CSystemContainer::CSystemContainer()
    : m_Head(nullptr), m_Tail(nullptr), m_Loaded(false)
{
}

// Retail: 0x06f11130
CSystemContainer::~CSystemContainer()
{
    AddRef();
    UnloadSystemComponents();
}

// A component that fails is removed. An aggregated container reports the error at once; a
// standalone one starts again and initializes the earlier components once more.
Genresult DACOM_API CSystemContainer::Initialize()
{
    Genresult result = GR_OK;
    ComponentNode* previous = nullptr;
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        if (node->Aggregate != nullptr)
        {
            result = node->Aggregate->Initialize();
            if (result != GR_OK)
            {
                if (previous != nullptr)
                    previous->Next = node->Next;
                else
                    m_Head = node->Next;
                if (node == m_Tail)
                    m_Tail = previous;
                ReleaseNodeInner(node);
                delete node;
                if (HasOuter())
                    return result;
                node = m_Head;
                previous = nullptr;
                continue;
            }
        }
        previous = node;
        node = node->Next;
    }
    return result;
}

// Returns the result of the last component. Without components it is not a valid result.
// Retail: 0x06f115e0
Genresult DACOM_API CSystemContainer::Shutdown()
{
    Genresult result = (Genresult)((intptr_t)(static_cast<ISystemContainer*>(this)));
    ComponentNode* node = m_Head;
    while (node != nullptr)
    {
        result = (Genresult)((intptr_t)node->SystemComponent);
        if (node->SystemComponent != nullptr)
            result = node->SystemComponent->Shutdown();
        node = node->Next;
    }
    return result;
}

// A line is "Name" or "Name = Value"; a comment or an empty line is skipped. Changes line.
void CSystemContainer::LoadComponentLine(char* line)
{
    char* name = line;
    while (*name == ' ' || *name == '\t')
        ++name;
    if (*name == ';' || *name == '\0')
        return;

    AggregatedComponentDesc desc;
    desc.Size = sizeof(AggregatedComponentDesc);

    char* extra = strchr(name, '=');
    if (extra != nullptr)
    {
        *extra = '\0';
        do
        {
            ++extra;
        } while (*extra == ' ' || *extra == '\t');
    }

    ComponentNode* node = new ComponentNode;
    node->Inner = nullptr;
    node->Next = nullptr;

    desc.InterfaceName = name;
    desc.Outer = static_cast<ISystemContainer*>(this);
    desc.InnerOut = &node->Inner;
    desc.Value = extra;

    char* token = strchr(name, ' ');
    if (token != nullptr)
        *token = '\0';
    token = strchr(name, '\t');
    if (token != nullptr)
        *token = '\0';

    const char* status = nullptr;
    if (g_Dacom->CreateInstance(&desc,
                               reinterpret_cast<void**>(&node->Object)) != GR_OK)
    {
        status = STATUS_FAILED_TEXT;
        ReleaseNodeInner(node);
        delete node;
    }
    else
    {
        status = STATUS_OK_TEXT;
        LinkAndProbeNode(node);
    }

    char scratch[FDUMP_SCRATCH_SIZE];
    g_Fdump((int)FDUMP_NOTICE, FDUMP_PREFIX, __FILE__, __LINE__,
          FormatFdumpText(scratch, LOAD_FORMAT, desc.InterfaceName,
                       desc.Value != nullptr ? desc.Value : EMPTY_EXTRA, status));
}

// Retail: 0x06f111e0
Genresult DACOM_API CSystemContainer::LoadSystemComponents()
{
    if (m_Loaded)
        return GR_OK;

    IProfileParser* parser = nullptr;
    if (g_Dacom->QueryInterface(IID_IProfileParser, reinterpret_cast<void**>(&parser)) == GR_OK)
    {
        void* section = parser->OpenSection(SYSTEM_SECTION, IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            char line[LINE_BUFFER_SIZE];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex++, line, LINE_BUFFER_SIZE) != 0)
                LoadComponentLine(line);

            if (!HasOuter())
                Initialize();
            m_Loaded = true;
        }
    }

    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// Retail: 0x06f11190
Genresult DACOM_API CSystemContainer::UnloadSystemComponents()
{
    while (m_Head != nullptr)
    {
        ComponentNode* node = m_Head;
        ComponentNode* next = node->Next;
        ReleaseNodeInner(node);
        delete node;
        m_Head = next;
    }
    m_Tail = nullptr;
    m_Loaded = false;
    return GR_OK;
}

// Retail: 0x06f114b0
Genresult DACOM_API CSystemContainer::AddComponent(ComponentDesc* desc)
{
    if (desc == nullptr)
        return GR_INVALID_PARMS;

    AggregatedComponentDesc* systemDesc = static_cast<AggregatedComponentDesc*>(desc);
    IDAComponent* savedOuter = systemDesc->Outer;
    IDAComponent** savedInnerOut = systemDesc->InnerOut;

    ComponentNode* node = new (std::nothrow) ComponentNode;
    if (node == nullptr)
        return GR_OUT_OF_MEMORY;
    node->Inner = nullptr;
    node->Next = nullptr;

    systemDesc->Outer = static_cast<ISystemContainer*>(this);
    systemDesc->InnerOut = &node->Inner;
    Genresult result = g_Dacom->CreateInstance(desc, reinterpret_cast<void**>(&node->Object));
    if (result != GR_OK)
    {
        systemDesc->Outer = savedOuter;
        systemDesc->InnerOut = savedInnerOut;
        ReleaseNodeInner(node);
        delete node;
        return result;
    }

    LinkAndProbeNode(node);
    systemDesc->Outer = savedOuter;
    systemDesc->InnerOut = savedInnerOut;
    return result;
}

// Retail: 0x06f118a0
Genresult DACOM_API CSystemContainerFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    if (Accepts<AggregatedComponentDesc>(desc))
    {
        const char* const value = static_cast<AggregatedComponentDesc*>(desc)->Value;
        if (value != nullptr && strcmp(value, COMPONENT_NAME) == 0)
        {
            *instance = nullptr;
            return GR_GENERIC;
        }
    }
    return CComponentFactoryOf::CreateInstance(desc, instance);
}

// Retail: 0x06f117f0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    g_Module = instance;
    DisableThreadLibraryCalls(instance);
    g_Dacom = DACOM_Acquire();
    RegisterComponentFactory<CSystemContainerFactory>(COMPONENT_NAME, DACOM_REGISTER_PRIORITY_LOWER);
    return TRUE;
}
