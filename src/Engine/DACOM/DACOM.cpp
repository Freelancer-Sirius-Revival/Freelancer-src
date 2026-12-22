// The component manager of DACOM, the loader of the libraries that DACOM.INI lists, and the
// exports of dacom.dll: the default FDUMP handler, the CRC-32 functions, string comparison, the
// version queries and the decomp-only DACOM_FatalError. The INI parser is in INIParser.cpp, the
// RegExp component in RegExp.cpp. docs/re/dacom.md describes the whole module.
//
// Retail: dacom.dll, Src\DACOM\Dacom.cpp.

#include "DACOMInternal.h"
#include "DACOM/LogSource.h"
#include "LuaProfile/LuaProfile.h"
#include "Decomp/MsvcrtCompat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "user32.lib")

// Exported as data. DllMain sets it to DefaultDump.
extern "C" void(__cdecl* g_Fdump)(int flags, const char* fmt, ...) = nullptr;

// Types and helpers local to this file.
namespace
{
    // DACOM's own table, not the one of the usual CRC-32. The mesh and material CRCs in the data
    // files are made with it.
    static const unsigned int CRC32_TABLE[256] = {
        0x00000000u, 0x09073096u, 0x120E612Cu, 0x1B0951BAu, 0xFF6DC419, 0xF66AF48F, 0xED63A535, 0xE46495A3,
        0xFEDB8832, 0xF7DCB8A4, 0xECD5E91E, 0xE5D2D988, 0x01B64C2Bu, 0x08B17CBDu, 0x13B82D07u, 0x1ABF1D91u,
        0xFDB71064, 0xF4B020F2, 0xEFB97148, 0xE6BE41DE, 0x02DAD47Du, 0x0BDDE4EBu, 0x10D4B551u, 0x19D385C7u,
        0x036C9856u, 0x0A6BA8C0u, 0x1162F97Au, 0x1865C9ECu, 0xFC015C4F, 0xF5066CD9, 0xEE0F3D63, 0xE7080DF5,
        0xFB6E20C8, 0xF269105E, 0xE96041E4, 0xE0677172, 0x0403E4D1u, 0x0D04D447u, 0x160D85FDu, 0x1F0AB56Bu,
        0x05B5A8FAu, 0x0CB2986Cu, 0x17BBC9D6u, 0x1EBCF940u, 0xFAD86CE3, 0xF3DF5C75, 0xE8D60DCF, 0xE1D13D59,
        0x06D930ACu, 0x0FDE003Au, 0x14D75180u, 0x1DD06116u, 0xF9B4F4B5, 0xF0B3C423, 0xEBBA9599, 0xE2BDA50F,
        0xF802B89E, 0xF1058808, 0xEA0CD9B2, 0xE30BE924, 0x076F7C87u, 0x0E684C11u, 0x15611DABu, 0x1C662D3Du,
        0xF6DC4190, 0xFFDB7106, 0xE4D220BC, 0xEDD5102A, 0x09B18589u, 0x00B6B51Fu, 0x1BBFE4A5u, 0x12B8D433u,
        0x0807C9A2u, 0x0100F934u, 0x1A09A88Eu, 0x130E9818u, 0xF76A0DBB, 0xFE6D3D2D, 0xE5646C97, 0xEC635C01,
        0x0B6B51F4u, 0x026C6162u, 0x196530D8u, 0x1062004Eu, 0xF40695ED, 0xFD01A57B, 0xE608F4C1, 0xEF0FC457,
        0xF5B0D9C6, 0xFCB7E950, 0xE7BEB8EA, 0xEEB9887C, 0x0ADD1DDFu, 0x03DA2D49u, 0x18D37CF3u, 0x11D44C65u,
        0x0DB26158u, 0x04B551CEu, 0x1FBC0074u, 0x16BB30E2u, 0xF2DFA541, 0xFBD895D7, 0xE0D1C46D, 0xE9D6F4FB,
        0xF369E96A, 0xFA6ED9FC, 0xE1678846, 0xE860B8D0, 0x0C042D73u, 0x05031DE5u, 0x1E0A4C5Fu, 0x170D7CC9u,
        0xF005713C, 0xF90241AA, 0xE20B1010, 0xEB0C2086, 0x0F68B525u, 0x066F85B3u, 0x1D66D409u, 0x1461E49Fu,
        0x0EDEF90Eu, 0x07D9C998u, 0x1CD09822u, 0x15D7A8B4u, 0xF1B33D17, 0xF8B40D81, 0xE3BD5C3B, 0xEABA6CAD,
        0xEDB88320, 0xE4BFB3B6, 0xFFB6E20C, 0xF6B1D29A, 0x12D54739u, 0x1BD277AFu, 0x00DB2615u, 0x09DC1683u,
        0x13630B12u, 0x1A643B84u, 0x016D6A3Eu, 0x086A5AA8u, 0xEC0ECF0B, 0xE509FF9D, 0xFE00AE27, 0xF7079EB1,
        0x100F9344u, 0x1908A3D2u, 0x0201F268u, 0x0B06C2FEu, 0xEF62575D, 0xE66567CB, 0xFD6C3671, 0xF46B06E7,
        0xEED41B76, 0xE7D32BE0, 0xFCDA7A5A, 0xF5DD4ACC, 0x11B9DF6Fu, 0x18BEEFF9u, 0x03B7BE43u, 0x0AB08ED5u,
        0x16D6A3E8u, 0x1FD1937Eu, 0x04D8C2C4u, 0x0DDFF252u, 0xE9BB67F1, 0xE0BC5767, 0xFBB506DD, 0xF2B2364B,
        0xE80D2BDA, 0xE10A1B4C, 0xFA034AF6, 0xF3047A60, 0x1760EFC3u, 0x1E67DF55u, 0x056E8EEFu, 0x0C69BE79u,
        0xEB61B38C, 0xE266831A, 0xF96FD2A0, 0xF068E236, 0x140C7795u, 0x1D0B4703u, 0x060216B9u, 0x0F05262Fu,
        0x15BA3BBEu, 0x1CBD0B28u, 0x07B45A92u, 0x0EB36A04u, 0xEAD7FFA7, 0xE3D0CF31, 0xF8D99E8B, 0xF1DEAE1D,
        0x1B64C2B0u, 0x1263F226u, 0x096AA39Cu, 0x006D930Au, 0xE40906A9, 0xED0E363F, 0xF6076785, 0xFF005713,
        0xE5BF4A82, 0xECB87A14, 0xF7B12BAE, 0xFEB61B38, 0x1AD28E9Bu, 0x13D5BE0Du, 0x08DCEFB7u, 0x01DBDF21u,
        0xE6D3D2D4, 0xEFD4E242, 0xF4DDB3F8, 0xFDDA836E, 0x19BE16CDu, 0x10B9265Bu, 0x0BB077E1u, 0x02B74777u,
        0x18085AE6u, 0x110F6A70u, 0x0A063BCAu, 0x03010B5Cu, 0xE7659EFF, 0xEE62AE69, 0xF56BFFD3, 0xFC6CCF45,
        0xE00AE278, 0xE90DD2EE, 0xF2048354, 0xFB03B3C2, 0x1F672661u, 0x166016F7u, 0x0D69474Du, 0x046E77DBu,
        0x1ED16A4Au, 0x17D65ADCu, 0x0CDF0B66u, 0x05D83BF0u, 0xE1BCAE53, 0xE8BB9EC5, 0xF3B2CF7F, 0xFAB5FFE9,
        0x1DBDF21Cu, 0x14BAC28Au, 0x0FB39330u, 0x06B4A3A6u, 0xE2D03605, 0xEBD70693, 0xF0DE5729, 0xF9D967BF,
        0xE3667A2E, 0xEA614AB8, 0xF1681B02, 0xF86F2B94, 0x1C0BBE37u, 0x150C8EA1u, 0x0E05DF1Bu, 0x0702EF8Du,
    };

    constexpr unsigned int CRC_SEED = 0xFFFFFFFFu;

    // Lower case for the CRC. Characters from 0x80 up are negative and read the end of the CRC
    // table in front of the fold table: the hashes in the data files depend on it.
    unsigned int FoldCRCChar(char ch)
    {
        const int index = (int)((signed char)ch);
        if (index < 0)
        {
            const unsigned int offset = (unsigned int)sizeof(CRC32_TABLE) + (unsigned int)index;
            return (CRC32_TABLE[offset >> 2] >> ((offset & 3) * 8u)) & 0xFF;
        }
        if (index >= 'A' && index <= 'Z')
            return (unsigned int)(index + ('a' - 'A'));
        return (unsigned int)index;
    }

    unsigned int StepCRCByte(unsigned int crc, unsigned int byte)
    {
        return CRC32_TABLE[byte ^ (crc & 0xFF)] ^ (crc >> 8);
    }

    unsigned int StepCRC(unsigned int crc, char ch)
    {
        return StepCRCByte(crc, FoldCRCChar(ch));
    }

    unsigned char FoldStricmpChar(unsigned char ch)
    {
        if (ch >= 'A' && ch <= 'Z')
            return (unsigned char)(ch + ('a' - 'A'));
        return ch;
    }

    // ---------------------------------------------------------------------------------------
    // FDUMP helpers


    const char ERROR_FORMAT[] = "%s(%d) : ERROR:General:%s";
    const char WARNING_FORMAT[] = "%s(%d) : WARNING:General:%s";
    const char NOTICE_FORMAT[] = "%s(%d) : NOTICE:General:%s";

    // The severity in the low four bits of the FDUMP flags.
    enum DumpLevel : int
    {
        DUMP_LEVEL_FATAL = 0,
        DUMP_LEVEL_ERROR = 1,
        DUMP_LEVEL_WARNING = 2,
        DUMP_LEVEL_NOTICE = 3,
    };

    bool s_IgnoreWarnings = false;

    // Writes every message to the debugger. Errors and warnings also open a dialog: Ignore on a
    // warning ends the warning dialogs, Retry breaks into the debugger, Abort ends the process.
    // Retail: 0x065b30e0
    void __cdecl DefaultDump(int flags, const char* format, ...)
    {
        char text[0x1000];
        va_list args;
        va_start(args, format);
        vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        TrimLogSourcePath(text);
        OutputDebugStringA(text);

        const int severity = (int)((unsigned int)flags << 28) >> 28;
        if ((unsigned int)severity < DUMP_LEVEL_NOTICE)
            OutputDebugStringA("\n");

        if (!(severity == DUMP_LEVEL_FATAL || severity == DUMP_LEVEL_ERROR ||
              (!s_IgnoreWarnings && severity == DUMP_LEVEL_WARNING)))
            return;

        const int answer = MessageBoxA(nullptr, text, "DACOM::STANDARD_DUMP", MB_ABORTRETRYIGNORE | MB_ICONERROR | MB_TOPMOST);
        if (answer == IDABORT)
        {
            PostQuitMessage(-1);
            abort();
        }
        if (answer == IDRETRY)
        {
            __debugbreak();
            return;
        }
        if (answer == IDIGNORE && severity == DUMP_LEVEL_WARNING)
            s_IgnoreWarnings = true;
    }

    // The version that DACOM_GetVersion logs as the one the module was built against.
    constexpr int COMPILED_VERSION_MAJOR = 1;
    constexpr int COMPILED_VERSION_MINOR = 11;
    constexpr int COMPILED_VERSION_BUILD = 173;

    // ---------------------------------------------------------------------------------------
    // DACOM_FatalError

    constexpr UINT FATAL_ERROR_EXIT_CODE = 1;
    // A longer message is cut.
    constexpr int FATAL_ERROR_TEXT_CHARS = 0x400;

    FatalErrorDisplayFn s_FatalErrorDisplay = nullptr;
    volatile LONG s_FatalErrorEntered = 0;

    // ---------------------------------------------------------------------------------------
    // COManager

    // A registered factory. LibraryName is the library that was loading at the time.
    struct FactoryLink
    {
        IComponentFactory* Factory;
        char* Name;
        unsigned long Priority;
        char* LibraryName;

        // Retail: 0x065b2490
        void Destroy()
        {
            Factory->Release();
            FreeString(Name);
            FreeString(LibraryName);
        }
    };

    // Name is the file name without its extension.
    struct FLibraryRecord
    {
        HMODULE Module;
        char* Name;
    };

    typedef std::list<FactoryLink> FactoryLinkList;
    // The key is DACOM_CRC::GetCRC32 of the name.
    typedef std::map<unsigned long, FactoryLinkList> ComponentRegistry;

    class CFCOManager final : public ICOManager
    {
    public:
        CFCOManager();

        CFCOManager(const CFCOManager&) = delete;
        CFCOManager& operator=(const CFCOManager&) = delete;

        // The parser answers every other interface id.
        // Retail: 0x065b2090
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            *out = nullptr;
            if (std::strcmp(iid, IID_ICOManager) == 0)
            {
                AddRef();
                *out = static_cast<ICOManager*>(this);
                return GR_OK;
            }
            if (m_ParserInner != nullptr)
                return m_ParserInner->QueryInterface(iid, out);
            return GR_INTERFACE_UNSUPPORTED;
        }

        // The manager is never deleted.
        // Retail: 0x065b20f0
        unsigned long DACOM_API AddRef() override { return 1; }
        unsigned long DACOM_API Release() override { return 1; }

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
        Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name,
                                              unsigned long priority) override;
        Genresult DACOM_API UnregisterComponent(IDAComponent* factory, const char* name) override;
        Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                void* context) override;
        Genresult DACOM_API AddLibrary(const char* dllName) override;
        Genresult DACOM_API RemoveLibrary(const char* dllName) override;
        Genresult DACOM_API Shutdown() override;
        Genresult DACOM_API SetINIConfig(const char* iniFile, unsigned int flags) override;

        // Runs at exit.
        void TearDown();

    private:
        bool LoadConfiguration();
        bool LoadLibraries();
        void UnregisterLibraryComponents(const char* libraryName);

        bool m_Initialized;
        ComponentRegistry m_Registry;
        std::list<FLibraryRecord> m_Libraries;
        IProfileParser* m_Parser;
        IDAComponent* m_ParserInner;
        char m_CurrentLibrary[MAX_PATH];
        char* m_DllPath;
    };

    // Retail: 0x065b1f80
    CFCOManager::CFCOManager()
        : m_Initialized(false)
        , m_Parser(nullptr)
        , m_ParserInner(nullptr)
        , m_DllPath(nullptr)
    {
        m_CurrentLibrary[0] = '\0';

        IComponentFactory* factory = CreateProfileParserFactory("ProfileParser");
        RegisterComponent(factory, "ProfileParser", DACOM_REGISTER_PRIORITY_HIGHER);
        factory->Release();

        factory = CreateProfileParserFactory("ProfileParser2");
        RegisterComponent(factory, "ProfileParser2", DACOM_REGISTER_PRIORITY_HIGHER);

        // The parser is aggregated into the manager.
        AggregatedComponentDesc desc = {};
        desc.Size = sizeof(AggregatedComponentDesc);
        desc.InterfaceName = "ProfileParser2";
        desc.Outer = static_cast<ICOManager*>(this);
        desc.InnerOut = &m_ParserInner;
        factory->CreateInstance(&desc, reinterpret_cast<void**>(&m_Parser));
        factory->Release();
    }

    // Retail: 0x065b2100
    Genresult DACOM_API CFCOManager::CreateInstance(ComponentDesc* desc, void** instance)
    {
        *instance = nullptr;
        if (desc == nullptr || desc->InterfaceName == nullptr || std::strcmp(desc->InterfaceName, "COManager") == 0)
        {
            *instance = static_cast<ICOManager*>(this);
            AddRef();
            return GR_OK;
        }

        ComponentRegistry::iterator bucket = m_Registry.find(DACOM_CRC::GetCRC32(desc->InterfaceName));
        if (bucket == m_Registry.end())
            return GR_INTERFACE_UNSUPPORTED;
        FactoryLinkList& links = bucket->second;
        if (links.empty())
            return GR_INTERFACE_UNSUPPORTED;

        Genresult result = GR_INTERFACE_UNSUPPORTED;
        for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
        {
            result = it->Factory->CreateInstance(desc, instance);
            if (result == GR_OK)
                return GR_OK;
        }
        return result;
    }

    // A new factory goes in front of those with the same priority.
    // Retail: 0x065b21e0
    Genresult DACOM_API CFCOManager::RegisterComponent(IDAComponent* factory, const char* name,
                                                       unsigned long priority)
    {
        if (factory == nullptr || name == nullptr)
            return GR_INVALID_PARMS;

        FactoryLinkList& links = m_Registry[DACOM_CRC::GetCRC32(name)];
        FactoryLinkList::iterator position = links.begin();
        while (position != links.end() && priority < position->Priority)
            ++position;

        FactoryLink link;
        link.Factory = static_cast<IComponentFactory*>(factory);
        link.Name = DuplicateString(name);
        link.Priority = priority;
        link.LibraryName = DuplicateString(m_CurrentLibrary);
        factory->AddRef();
        links.insert(position, link);
        return GR_OK;
    }

    // Retail: 0x065b23a0
    Genresult DACOM_API CFCOManager::UnregisterComponent(IDAComponent* factory, const char* name)
    {
        ComponentRegistry::iterator first = m_Registry.begin();
        ComponentRegistry::iterator last = m_Registry.end();
        if (name != nullptr)
        {
            first = m_Registry.find(DACOM_CRC::GetCRC32(name));
            if (first == m_Registry.end())
                return GR_INVALID_PARMS;
            last = first;
            ++last;
        }

        for (ComponentRegistry::iterator bucket = first; bucket != last; ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
            {
                if (static_cast<IDAComponent*>(it->Factory) != factory)
                    continue;
                it->Destroy();
                links.erase(it);
                if (links.empty())
                    m_Registry.erase(bucket);
                return GR_OK;
            }
        }
        return GR_INVALID_PARMS;
    }

    // Retail: 0x065b24e0
    Genresult DACOM_API CFCOManager::EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                        void* context)
    {
        if (callback == nullptr)
            return GR_INVALID_PARMS;

        ComponentRegistry::iterator first = m_Registry.begin();
        ComponentRegistry::iterator last = m_Registry.end();
        if (name != nullptr)
        {
            first = m_Registry.find(DACOM_CRC::GetCRC32(name));
            if (first == m_Registry.end())
                return GR_OK;
            last = first;
            ++last;
        }

        for (ComponentRegistry::iterator bucket = first; bucket != last; ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            for (FactoryLinkList::iterator it = links.begin(); it != links.end(); ++it)
            {
                if (callback(it->Factory, it->Name, it->Priority, context) == 0)
                    return GR_OK;
            }
        }
        return GR_OK;
    }

    // Only the folders in m_DllPath are searched.
    // Retail: 0x065b25b0
    Genresult DACOM_API CFCOManager::AddLibrary(const char* dllName)
    {
        if (dllName == nullptr)
            return GR_INVALID_PARMS;

        char foundPath[MAX_PATH];
        char fileName[MAX_PATH];
        char message[FDUMP_TEXT_SIZE];
        if (SearchPathA(m_DllPath, dllName, nullptr, MAX_PATH, foundPath, nullptr) == 0)
        {
            g_Fdump(FDUMP_ERROR, ERROR_FORMAT, __FILE__, __LINE__,
                  FormatFdumpText(message, "DACOM: AddLibrary: unable to find dll '%s' in path\n", dllName));
            return GR_GENERIC;
        }

        // The name for the factories that the library registers in its DllMain.
        _splitpath(foundPath, nullptr, nullptr, fileName, nullptr);
        std::strcpy(m_CurrentLibrary, fileName);

        HMODULE module = LoadLibraryA(foundPath);
        if (module == nullptr)
        {
            g_Fdump(FDUMP_ERROR, ERROR_FORMAT, __FILE__, __LINE__,
                  FormatFdumpText(message, "DACOM: AddLibrary: unable to load dll '%s', ignoring...\n", dllName));
            return GR_INVALID_PARMS;
        }

        unsigned int major;
        unsigned int minor;
        unsigned int build;
        DACOM_GetDllVersion(foundPath, &major, &minor, &build);
        g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, __LINE__,
              FormatFdumpText(message, "DACOM: AddLibrary: DLL '%s' [%d.%d.%d]\n", foundPath, major, minor, build));

        FLibraryRecord record;
        record.Module = module;
        record.Name = DuplicateString(fileName);
        m_Libraries.push_back(record);
        m_CurrentLibrary[0] = '\0';
        return GR_OK;
    }

    // Compares the file name without its extension. The factories must be released before the
    // library is unloaded.
    // Retail: 0x065b2870
    Genresult DACOM_API CFCOManager::RemoveLibrary(const char* dllName)
    {
        if (dllName == nullptr)
            return GR_INVALID_PARMS;

        char fileName[MAX_PATH];
        _splitpath(dllName, nullptr, nullptr, fileName, nullptr);
        for (std::list<FLibraryRecord>::iterator it = m_Libraries.begin(); it != m_Libraries.end(); ++it)
        {
            if (_stricmp(it->Name, fileName) != 0)
                continue;
            UnregisterLibraryComponents(it->Name);
            FreeLibrary(it->Module);
            FreeString(it->Name);
            m_Libraries.erase(it);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Unregisters every factory that was registered while the library was loading.
    // Retail: 0x065b2ff0
    void CFCOManager::UnregisterLibraryComponents(const char* libraryName)
    {
        ComponentRegistry::iterator bucket = m_Registry.begin();
        while (bucket != m_Registry.end())
        {
            FactoryLinkList& links = bucket->second;
            FactoryLinkList::iterator it = links.begin();
            while (it != links.end())
            {
                if (_stricmp(libraryName, it->LibraryName) != 0)
                {
                    ++it;
                    continue;
                }
                it->Destroy();
                it = links.erase(it);
            }
            if (links.empty())
                bucket = m_Registry.erase(bucket);
            else
                ++bucket;
        }
    }

    // m_Parser is not usable after this.
    // Retail: 0x065b2940
    Genresult DACOM_API CFCOManager::Shutdown()
    {
        if (m_ParserInner != nullptr)
        {
            m_ParserInner->Release();
            m_ParserInner = nullptr;
        }

        while (!m_Registry.empty())
        {
            ComponentRegistry::iterator bucket = m_Registry.begin();
            FactoryLinkList& links = bucket->second;
            while (!links.empty())
            {
                links.front().Destroy();
                links.pop_front();
            }
            m_Registry.erase(bucket);
        }

        while (!m_Libraries.empty())
        {
            FLibraryRecord& record = m_Libraries.front();
            FreeLibrary(record.Module);
            FreeString(record.Name);
            m_Libraries.pop_front();
        }

        FreeString(m_DllPath);
        m_DllPath = nullptr;
        m_Initialized = false;
        return GR_OK;
    }

    // Flag 1 always fails. A failure to load the libraries is not reported in the result.
    // Retail: 0x065b2a30
    Genresult DACOM_API CFCOManager::SetINIConfig(const char* iniFile, unsigned int flags)
    {
        unsigned int major;
        unsigned int minor;
        unsigned int build;
        DACOM_GetVersion(&major, &minor, &build);

        Genresult result = GR_INVALID_PARMS;
        if ((flags & (INI_CONFIG_FROM_TEXT | 1)) == (INI_CONFIG_FROM_TEXT | 1))
            return result;

        bool parsed = true;
        if ((flags & INI_CONFIG_FROM_TEXT) != 0)
        {
            IProfileParser2* parser2 = nullptr;
            if (m_Parser->QueryInterface(IID_IProfileParser2, reinterpret_cast<void**>(&parser2)) < 0)
            {
                parsed = false;
            }
            else
            {
                result = parser2->LoadFromMemory(iniFile, (unsigned int)(std::strlen(iniFile)));
                parser2->Release();
            }
        }
        else
        {
            result = m_Parser->LoadFile(iniFile, (flags & 1) != 0 ? 1u : 0u);
        }

        if (parsed && result == GR_OK)
        {
            LoadConfiguration();
            return result;
        }
        g_Fdump(FDUMP_WARNING, WARNING_FORMAT, __FILE__, __LINE__, "DACOM: SetINIConfig: unable to initialize parser");
        return result;
    }

    // Appends a relative path. basePath must have room for both; "." and ".." at the start are
    // resolved.
    void AppendRelativePath(char* basePath, const char* relative)
    {
        char* tail = basePath + std::strlen(basePath);
        if (tail != basePath && (tail[-1] == '/' || tail[-1] == '\\'))
            *--tail = '\0';
        const char* cursor = relative;
        while (*cursor == '.')
        {
            if (cursor[1] == '\\' || cursor[1] == '/')
            {
                cursor += 2;
            }
            else if (cursor[1] == '.' &&
                     (cursor[2] == '\\' || cursor[2] == '/' || cursor[2] == '\0'))
            {
                while (tail != basePath && *tail != '/' && *tail != '\\')
                    --tail;
                *tail = '\0';
                cursor += cursor[2] == '\0' ? 2 : 3;
            }
            else
            {
                if (cursor[1] == '\0')
                    ++cursor;
                break;
            }
        }
        std::strcat(basePath, "\\");
        std::strcat(basePath, cursor);
    }

    // Reads the DLL folder from [DACOM] or the environment variable DACOM, then loads the
    // libraries.
    // Retail: 0x065b2b20
    bool CFCOManager::LoadConfiguration()
    {
        if (m_Initialized)
            return m_Initialized;

        char drive[0x20];
        char value[0x400];
        char basePath[MAX_PATH + 1 + sizeof(value)];
        char modulePath[MAX_PATH];
        char directory[MAX_PATH];
        char message[FDUMP_TEXT_SIZE];

        bool useEnvironment = true;
        void* section = m_Parser->OpenSection("DACOM", IProfileParser::OPEN_SECTION_FLAGS);
        if (section != nullptr)
        {
            if (m_Parser->GetString(section, "DllPath", value, sizeof(value)) != 0)
            {
                modulePath[0] = '\0';
                GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
                modulePath[MAX_PATH - 1] = '\0';
                _splitpath(modulePath, drive, directory, nullptr, nullptr);
                _makepath(basePath, drive, directory, nullptr, nullptr);

                if (value[0] == '\\' || value[0] == '/' || (value[0] != '\0' && value[1] == ':'))
                {
                    FreeString(m_DllPath);
                    m_DllPath = DuplicateString(value);
                }
                else
                {
                    AppendRelativePath(basePath, value);
                    FreeString(m_DllPath);
                    m_DllPath = DuplicateString(basePath);
                }
            }

            if (m_Parser->GetString(section, "IgnoreDACOMEnv", value, sizeof(value)) != 0)
            {
                if (_strnicmp(value, "true", std::strlen("true")) == 0)
                    useEnvironment = false;
                else if (_strnicmp(value, "false", std::strlen("false")) != 0 && MsvcrtAtoi(value) != 0)
                    useEnvironment = false;
            }
        }

        if (useEnvironment)
        {
            const char* environment = getenv("DACOM");
            if (environment != nullptr)
            {
                FreeString(m_DllPath);
                m_DllPath = DuplicateString(environment);
            }
        }

        g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, __LINE__,
              FormatFdumpText(message, "DACOM: initialize: dllpath: '%s'\n", m_DllPath));
        if (!LoadLibraries())
        {
            g_Fdump(FDUMP_WARNING, WARNING_FORMAT, __FILE__, __LINE__,
                  "DACOM: initialize: unable to load libraries from [Libraries]");
            return false;
        }
        m_Initialized = true;
        return true;
    }

    // Loads the library named by the first word of each line in [Libraries].
    // Retail: 0x065b2eb0
    bool CFCOManager::LoadLibraries()
    {
        bool loaded = false;
        void* section = m_Parser->OpenSection("Libraries", IProfileParser::OPEN_SECTION_FLAGS);
        if (section == nullptr)
        {
            g_Fdump(FDUMP_ERROR, ERROR_FORMAT, __FILE__, __LINE__,
                  "DACOM: load_libraries: [Libraries] group not found in INI\n");
            return loaded;
        }
        g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, __LINE__,
              "DACOM: initialize: Loading DLL's from [Libraries] group.\n");

        char line[MAX_PATH];
        int lineIndex = 1;
        if (m_Parser->ReadLine(section, 0, line, sizeof(line)) == 0)
            return loaded;
        do
        {
            char* cursor = line;
            char ch = *cursor;
            if (ch != '\0')
            {
                while (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
                {
                    ch = *++cursor;
                    if (ch == '\0')
                        break;
                }
            }

            char* start = cursor;
            ch = *cursor;
            if (ch == ';')
                continue;

            if (ch == '"')
            {
                // A name in quotes does not work: only the opening quote is read.
                for (;;)
                {
                    if (ch == '"')
                        break;
                    ch = *++cursor;
                    if (ch == '\0')
                        break;
                }
                cursor[1] = '\0';
            }
            else
            {
                while (ch != '\0' && ch != ' ' && ch != '\t' && ch != ';' && ch != '\n' && ch != '\r')
                    ch = *++cursor;
                *cursor = '\0';
            }
            if (AddLibrary(start) >= 0)
                loaded = true;
        } while (m_Parser->ReadLine(section, lineIndex++, line, sizeof(line)) != 0);
        return loaded;
    }

    // The libraries stay loaded.
    // Retail: 0x065b3210
    void CFCOManager::TearDown()
    {
        while (!m_Libraries.empty())
        {
            FreeString(m_Libraries.front().Name);
            m_Libraries.pop_front();
        }
        for (ComponentRegistry::iterator bucket = m_Registry.begin(); bucket != m_Registry.end(); ++bucket)
        {
            FactoryLinkList& links = bucket->second;
            while (!links.empty())
            {
                links.front().Destroy();
                links.pop_front();
            }
        }
        m_Registry.clear();
    }

    // The manager. It is never destroyed; TearDownManager runs at exit instead.
    alignas(CFCOManager) unsigned char g_ManagerStorage[sizeof(CFCOManager)];
    bool s_ManagerConstructed = false;

    CFCOManager* GetManager() { return reinterpret_cast<CFCOManager*>(g_ManagerStorage); }

    void __cdecl TearDownManager() { GetManager()->TearDown(); }
} // namespace

// Retail: 0x065b31a0
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(module);
        g_Fdump = DefaultDump;
        // Creates the manager.
        RegisterRegExpComponent();
    }
    return TRUE;
}

// Retail: 0x065b60f0
unsigned long __cdecl DACOM_CRC::GetCRC32(const char* str)
{
    if (str == nullptr)
        return 0;
    unsigned int crc = CRC_SEED;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

unsigned long __cdecl DACOM_CRC::GetCaseSensitiveCRC32(const char* str)
{
    if (str == nullptr)
        return 0;
    unsigned int crc = CRC_SEED;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRCByte(crc, (unsigned char)*cursor);
    return ~crc;
}

// Retail: 0x065b60b0
unsigned long __cdecl DACOM_CRC::GetCRC32(const char* begin, const char* end)
{
    if (begin == end)
        return 0;
    unsigned int crc = CRC_SEED;
    for (const char* cursor = begin; cursor != end; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

// Retail: 0x065b6140
unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, const char* str)
{
    if (str == nullptr)
        return initialCRC;
    unsigned int crc = ~(unsigned int)initialCRC;
    for (const char* cursor = str; *cursor != '\0'; ++cursor)
        crc = StepCRC(crc, *cursor);
    return ~crc;
}

// Retail: 0x065b6190
unsigned long __cdecl DACOM_CRC::GetContinuedCRC32(unsigned long initialCRC, char ch)
{
    return ~StepCRC(~(unsigned int)initialCRC, ch);
}

// Retail: 0x065b43c0
int __cdecl DACOM_CRC::CompareStringsI(const char* a, const char* b)
{
    return _stricmp(a, b);
}

// Folds only A-Z. The result is -1, 0 or 1.
// Retail: 0x065b5e60
extern "C" int __cdecl DacomStricmp(const char* a, const char* b)
{
    const unsigned char* left = reinterpret_cast<const unsigned char*>(a);
    const unsigned char* right = reinterpret_cast<const unsigned char*>(b);
    for (;;)
    {
        const unsigned char leftCh = FoldStricmpChar(*left);
        const unsigned char rightCh = FoldStricmpChar(*right);
        if (leftCh != rightCh)
            return leftCh < rightCh ? -1 : 1;
        if (leftCh == 0)
            return 0;
        ++left;
        ++right;
    }
}

// Retail: 0x065b31d0
extern "C" ICOManager* DACOM_Acquire()
{
    if (!s_ManagerConstructed)
    {
        s_ManagerConstructed = true;
        new (g_ManagerStorage) CFCOManager();
        atexit(TearDownManager);
    }
    return GetManager();
}

// The version is the product version. Every output is 0 when it cannot be read.
// Retail: 0x065b3320
extern "C" Genresult __cdecl DACOM_GetDllVersion(const char* module, unsigned int* major,
                                                 unsigned int* minor, unsigned int* build)
{
    *major = 0;
    *minor = 0;
    *build = 0;

    HMODULE moduleHandle = GetModuleHandleA(module);
    if (moduleHandle == nullptr)
        return GR_GENERIC;

    char path[MAX_PATH];
    if (GetModuleFileNameA(moduleHandle, path, MAX_PATH) == 0)
        return GR_GENERIC;

    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeA(path, &handle);
    if (size == 0)
        return GR_GENERIC;

    unsigned char* block = new unsigned char[size];
    if (!GetFileVersionInfoA(path, 0, size, block))
    {
        delete[] block;
        return GR_GENERIC;
    }

    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoLength = 0;
    if (!VerQueryValueA(block, "\\", reinterpret_cast<void**>(&info), &infoLength))
    {
        delete[] block;
        return GR_GENERIC;
    }

    const VS_FIXEDFILEINFO fixed = *info;
    delete[] block;
    *major = HIWORD(fixed.dwProductVersionMS);
    *minor = LOWORD(fixed.dwProductVersionMS);
    *build = LOWORD(fixed.dwProductVersionLS);
    return GR_OK;
}

// Retail: 0x065b3460
extern "C" Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                              unsigned int* build)
{
    char message[0x2000];
    const Genresult result = DACOM_GetDllVersion("DACOM.DLL", major, minor, build);
    if (result < 0)
        return result;

    g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, __LINE__,
          FormatFdumpText(message, "Current DACOM.DLL version: %d.%d.%d\n", *major, *minor, *build));
    g_Fdump(FDUMP_NOTICE, NOTICE_FORMAT, __FILE__, __LINE__,
          FormatFdumpText(message, " Compiled against version: %d.%d.%d\n", COMPILED_VERSION_MAJOR,
                          COMPILED_VERSION_MINOR, COMPILED_VERSION_BUILD));
    return result;
}

extern "C" void __cdecl DACOM_SetFatalErrorDisplay(FatalErrorDisplayFn display)
{
    s_FatalErrorDisplay = display;
}

extern "C" void __cdecl DACOM_FatalError(const char* file, int line, const char* format, ...)
{
    // A second call, from the display or from another thread.
    if (InterlockedExchange(&s_FatalErrorEntered, 1) != 0)
        TerminateProcess(GetCurrentProcess(), FATAL_ERROR_EXIT_CODE);

    char text[FATAL_ERROR_TEXT_CHARS];
    va_list args;
    va_start(args, format);
    _vsnprintf(text, sizeof(text) - 1, format, args);
    va_end(args);
    text[sizeof(text) - 1] = '\0';

    // DefaultDump would open a dialog of its own.
    if (g_Fdump != nullptr && g_Fdump != DefaultDump)
    {
        g_Fdump(FDUMP_FATAL, FdumpFormat(FDUMP_FATAL), file, line, text);
    }
    else
    {
        OutputDebugStringA(text);
        OutputDebugStringA("\n");
    }

    if (s_FatalErrorDisplay != nullptr)
        s_FatalErrorDisplay(text);

    // The atexit handlers and DLL detach calls would run on broken state. ExitProcess is never
    // reached; the compiler needs a call that does not return.
    TerminateProcess(GetCurrentProcess(), FATAL_ERROR_EXIT_CODE);
    ExitProcess(FATAL_ERROR_EXIT_CODE);
}
