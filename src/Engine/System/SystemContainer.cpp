// The SystemContainer component: creates the components listed in the [System] section of DACOM.INI
// and passes interface queries on to them. docs/re/dacom.md describes it.
//
// Retail: system.dll, Src\System\SysContainer.cpp.

#include "DACOM/DACOM.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "LuaProfile/LuaProfile.h"
#include "System/System.h"

#include <list>
#include <stddef.h>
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
struct SystemComponentEntry
{
    IDAComponent* Inner = nullptr;
    IDAComponent* Object = nullptr;
    ISystemComponent* SystemComponent = nullptr;
    IAggregateComponent* Aggregate = nullptr;
};

class CSystemContainer final : public CAggregatedComponent<CSystemContainer, ISystemContainer>
{
public:
    CSystemContainer() = default;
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

private:
    void LoadComponentLine(char* line);
    // Creates the component of desc and adds it to the list. Changes Outer and InnerOut of desc.
    Genresult CreateComponent(AggregatedComponentDesc* desc);

    std::list<SystemComponentEntry> m_Components;
    bool m_Loaded = false;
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

Genresult CSystemContainer::CreateComponent(AggregatedComponentDesc* desc)
{
    SystemComponentEntry entry;
    desc->Outer = static_cast<ISystemContainer*>(this);
    desc->InnerOut = &entry.Inner;
    const Genresult result = g_Dacom->CreateInstance(desc, reinterpret_cast<void**>(&entry.Object));
    if (result != GR_OK)
    {
        if (entry.Inner != nullptr)
            entry.Inner->Release();
        return result;
    }

    m_Components.push_back(entry);
    SystemComponentEntry& added = m_Components.back();
    if (added.Inner->QueryInterface(IID_ISystemComponent,
                                    reinterpret_cast<void**>(&added.SystemComponent)) == GR_OK)
        added.SystemComponent->Release();
    if (added.Inner->QueryInterface(IID_IAggregateComponent,
                                    reinterpret_cast<void**>(&added.Aggregate)) == GR_OK)
        added.Aggregate->Release();
    return GR_OK;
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

    for (const SystemComponentEntry& entry : m_Components)
    {
        if (entry.Inner->QueryInterface(iid, out) == GR_OK)
            return GR_OK;
    }
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x06f11130
CSystemContainer::~CSystemContainer()
{
    AddRef();
    UnloadSystemComponents();
}

// Remove a failed child before reporting the error to the outer aggregate. A standalone container
// starts over, so earlier children can be initialized again.
Genresult DACOM_API CSystemContainer::Initialize()
{
    Genresult result = GR_OK;
    std::list<SystemComponentEntry>::iterator it = m_Components.begin();
    while (it != m_Components.end())
    {
        if (it->Aggregate != nullptr)
        {
            result = it->Aggregate->Initialize();
            if (result != GR_OK)
            {
                IDAComponent* const failed = it->Inner;
                m_Components.erase(it);
                failed->Release();
                if (HasOuter())
                    return result;
                it = m_Components.begin();
                continue;
            }
        }
        ++it;
    }
    return result;
}

// Returns the result of the last component with an ISystemComponent, GR_OK without one.
// Retail: 0x06f115e0
Genresult DACOM_API CSystemContainer::Shutdown()
{
    Genresult result = GR_OK;
    for (const SystemComponentEntry& entry : m_Components)
    {
        if (entry.SystemComponent != nullptr)
            result = entry.SystemComponent->Shutdown();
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

    desc.InterfaceName = name;
    desc.Value = extra;

    char* token = strchr(name, ' ');
    if (token != nullptr)
        *token = '\0';
    token = strchr(name, '\t');
    if (token != nullptr)
        *token = '\0';

    const char* const status = CreateComponent(&desc) == GR_OK ? STATUS_OK_TEXT : STATUS_FAILED_TEXT;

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
    while (!m_Components.empty())
    {
        m_Components.front().Inner->Release();
        m_Components.pop_front();
    }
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

    const Genresult result = CreateComponent(systemDesc);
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
