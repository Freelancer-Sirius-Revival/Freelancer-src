// The plugin loader and hook registry (Common/PluginHost.h) and the functions every host gives a
// plugin (Decomp/Plugin.h).
//
// Decomp-only: no retail counterpart.

#include "Common/PluginHost.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/RenderDisplayList.h"
#include "DACOM/DACOM.h"
#include "DACOM/FdumpSeverity.h"

#include "DecompBuildStamp.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <list>
#include <string>
#include <vector>

namespace PluginHost
{
    // Types and helpers local to this file.
    namespace
    {
        const unsigned int LIST_CHARS = 256;
        const unsigned int HOST_COUNT = 4;

        char s_GamePlugins[LIST_CHARS] = "console";
        char s_ServerPlugins[LIST_CHARS] = "";

        const DecompExtended::Key PLUGIN_KEYS[] = {
            DecompExtended::Text("Plugins", "game", s_GamePlugins, "console",
                                 DecompExtended::SIDE_BOTH,
                                 "The plugins of the game and of its single player server, "
                                 "separated by commas, loaded in this order. A plugin N is the "
                                 "file N_client.dll beside freelancer.exe, the file "
                                 "N_server.dll beside it, or both. Empty: no plugin. The "
                                 "console is the single player console.")
                .List(),
            DecompExtended::Text("Plugins", "server", s_ServerPlugins, "",
                                 DecompExtended::SIDE_SERVER,
                                 "The plugins of FLServer, separated by commas, loaded in this "
                                 "order: the file N_server.dll beside FLServer.exe for each "
                                 "name N. Empty: no plugin.")
                .List(),
        };

        DecompExtended::Registration s_PluginKeysRegistration(PLUGIN_KEYS);

        struct LoadedPlugin
        {
            DecompHost Host;
            std::string File;
            HMODULE Module;
            DecompPluginInfo Info;
            DecompPluginHost Table;
            DecompPluginDetachFn DetachFn;
        };

        struct Hook
        {
            LoadedPlugin const* Plugin;
            unsigned int HookID;
            DecompHookStep Step;
            int Priority;
            DecompHookFn Fn;
            void* Context;
        };

        // The original text of a key a plugin has changed while SinglePlayer() was true.
        struct JournalEntry
        {
            std::string Section;
            std::string Key;
            std::string Original;
        };

        struct HostState
        {
            // A list, so a plugin's handle (its address) stays valid while others are added.
            std::list<LoadedPlugin> Plugins;
            // Sorted by priority; equal priorities in registration order.
            std::vector<Hook> Hooks;
            std::vector<JournalEntry> Journal;
            HostTables Tables = {};
            bool Attaching = false;
        };

        HostState s_Hosts[HOST_COUNT];

        HostState* GetHost(DecompHost host)
        {
            if ((unsigned int)host == 0 || (unsigned int)host >= HOST_COUNT)
                return nullptr;
            return &s_Hosts[(unsigned int)host];
        }

        char const* HostName(DecompHost host)
        {
            switch (host)
            {
            case DECOMP_HOST_GAME:
                return "GAME";
            case DECOMP_HOST_LOCAL_SERVER:
                return "LOCAL_SERVER";
            case DECOMP_HOST_DEDICATED_SERVER:
                return "DEDICATED_SERVER";
            }
            return "unknown";
        }

        void Warn(char const* file, char const* reason)
        {
            g_Fdump(FDUMP_WARNING, "Plugin: %s refused: %s\n", file, reason);
        }

        // The folder of the process's EXE with a closing backslash, empty when it is not known.
        std::string ExeFolder()
        {
            char path[MAX_PATH];
            DWORD const length = GetModuleFileNameA(nullptr, path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH)
                return std::string();
            char* const lastSlash = strrchr(path, '\\');
            if (lastSlash == nullptr)
                return std::string();
            lastSlash[1] = '\0';
            return path;
        }

        bool FileExists(std::string const& path)
        {
            DWORD const attributes = GetFileAttributesA(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        }

        // Reads the DecompPluginInfoData export of the DLL at path without running its code: the
        // file is mapped as an image resource, so its sections lie at their RVAs, and the export
        // table is walked by hand. Returns a reason when the export cannot be read, else null.
        char const* ReadInfo(std::string const& path, DecompPluginInfo& out)
        {
            HMODULE const mapping =
                LoadLibraryExA(path.c_str(), nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            if (mapping == nullptr)
                return "the file is not a DLL Windows can map";

            // The handle of a resource mapping carries flags in its low bits.
            unsigned char const* const base =
                reinterpret_cast<unsigned char const*>((ULONG_PTR)mapping & ~(ULONG_PTR)3);
            char const* reason = "no DecompPluginInfoData export (not a decomp plugin)";

            IMAGE_DOS_HEADER const* const dos = reinterpret_cast<IMAGE_DOS_HEADER const*>(base);
            IMAGE_NT_HEADERS32 const* const nt =
                reinterpret_cast<IMAGE_NT_HEADERS32 const*>(base + dos->e_lfanew);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE ||
                nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
            {
                FreeLibrary(mapping);
                return "not a 32-bit DLL";
            }

            unsigned int const imageSize = nt->OptionalHeader.SizeOfImage;
            IMAGE_DATA_DIRECTORY const& exports =
                nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
            if (exports.VirtualAddress != 0 &&
                exports.VirtualAddress + sizeof(IMAGE_EXPORT_DIRECTORY) <= imageSize)
            {
                IMAGE_EXPORT_DIRECTORY const* const directory =
                    reinterpret_cast<IMAGE_EXPORT_DIRECTORY const*>(base + exports.VirtualAddress);
                DWORD const* const names =
                    reinterpret_cast<DWORD const*>(base + directory->AddressOfNames);
                WORD const* const ordinals =
                    reinterpret_cast<WORD const*>(base + directory->AddressOfNameOrdinals);
                DWORD const* const functions =
                    reinterpret_cast<DWORD const*>(base + directory->AddressOfFunctions);
                for (DWORD index = 0; index < directory->NumberOfNames; ++index)
                {
                    if (names[index] >= imageSize ||
                        strcmp(reinterpret_cast<char const*>(base + names[index]),
                               DECOMP_PLUGIN_INFO_EXPORT) != 0)
                    {
                        continue;
                    }
                    WORD const ordinal = ordinals[index];
                    if (ordinal >= directory->NumberOfFunctions)
                        break;
                    DWORD const rva = functions[ordinal];
                    DecompPluginInfo info = {};
                    unsigned int size = 0;
                    if (rva + sizeof(unsigned int) <= imageSize)
                        memcpy(&size, base + rva, sizeof(size));
                    if (size < sizeof(DecompPluginInfo) || rva + sizeof(info) > imageSize)
                    {
                        reason = "DecompPluginInfoData is too short";
                        break;
                    }
                    memcpy(&info, base + rva, sizeof(info));
                    info.BuildStamp[DECOMP_PLUGIN_STAMP_CHARS - 1] = '\0';
                    info.Name[DECOMP_PLUGIN_NAME_CHARS - 1] = '\0';
                    out = info;
                    reason = nullptr;
                    break;
                }
            }
            FreeLibrary(mapping);
            return reason;
        }

        // The shared host functions. The handle a plugin passes is its LoadedPlugin.

        void __cdecl PluginLog(void* plugin, int severity, char const* text)
        {
            LoadedPlugin const* const loaded = static_cast<LoadedPlugin const*>(plugin);
            int const level = severity == DECOMP_LOG_ERROR     ? FDUMP_ERROR
                              : severity == DECOMP_LOG_WARNING ? FDUMP_WARNING
                                                               : FDUMP_NOTICE;
            g_Fdump(level, "Plugin %s: %s\n", loaded != nullptr ? loaded->Info.Name : "?",
                    text != nullptr ? text : "");
        }

        int __cdecl PluginRegisterHook(void* plugin, unsigned int hookID, DecompHookStep step,
                                       int priority, DecompHookFn fn, void* context)
        {
            LoadedPlugin const* const loaded = static_cast<LoadedPlugin const*>(plugin);
            if (loaded == nullptr || fn == nullptr)
                return 0;
            HostState* const state = GetHost(loaded->Host);
            if (state == nullptr || hookID == 0 || hookID >= state->Tables.HookCount ||
                (step != DECOMP_HOOK_BEFORE && step != DECOMP_HOOK_AFTER))
            {
                return 0;
            }
            Hook const hook = {loaded, hookID, step, priority, fn, context};
            std::vector<Hook>::iterator position = state->Hooks.begin();
            while (position != state->Hooks.end() && position->Priority <= priority)
                ++position;
            state->Hooks.insert(position, hook);
            return 1;
        }

        int __cdecl PluginGetSetting(char const* section, char const* key, char* buffer,
                                     unsigned int capacity)
        {
            if (section == nullptr || key == nullptr)
                return -1;
            return DecompExtended::GetText(section, key, buffer, capacity);
        }

        // SetSetting of one host: the game's host journals the first change of each key a
        // plugin makes in single player, so RestoreSettings can undo it.
        template <DecompHost HOST>
        int __cdecl PluginSetSetting(char const* section, char const* key, char const* value)
        {
            HostState* const state = GetHost(HOST);
            if (section == nullptr || key == nullptr || value == nullptr || state == nullptr)
                return 0;
            char original[LIST_CHARS];
            bool const journal = HOST == DECOMP_HOST_GAME && SinglePlayer() &&
                                 DecompExtended::GetText(section, key, original,
                                                         sizeof(original)) >= 0;
            if (!DecompExtended::SetText(section, key, value, "Plugin SetSetting",
                                         state->Attaching))
            {
                return 0;
            }
            if (!journal)
                return 1;
            for (JournalEntry const& entry : state->Journal)
            {
                if (_stricmp(entry.Section.c_str(), section) == 0 &&
                    _stricmp(entry.Key.c_str(), key) == 0)
                {
                    return 1;
                }
            }
            state->Journal.push_back(JournalEntry{section, key, original});
            return 1;
        }

        typedef int(__cdecl* SetSettingFn)(char const* section, char const* key,
                                            char const* value);

        SetSettingFn SetSettingOf(DecompHost host)
        {
            switch (host)
            {
            case DECOMP_HOST_GAME:
                return PluginSetSetting<DECOMP_HOST_GAME>;
            case DECOMP_HOST_LOCAL_SERVER:
                return PluginSetSetting<DECOMP_HOST_LOCAL_SERVER>;
            default:
                return PluginSetSetting<DECOMP_HOST_DEDICATED_SERVER>;
            }
        }

        int __cdecl PluginRdlFromXml(wchar_t const* xml, void* buffer, unsigned int capacity,
                                     unsigned int* size)
        {
            if (size != nullptr)
                *size = 0;
            if (xml == nullptr || buffer == nullptr || size == nullptr)
                return 0;
            // The XML reader takes the text as the bytes of its UTF-16 characters.
            RenderDisplayList rdl;
            CXMLReader reader;
            if (!reader.ReadBuffer(rdl, reinterpret_cast<char const*>(xml),
                                   (unsigned int)(wcslen(xml) * sizeof(wchar_t))))
            {
                return 0;
            }
            CBinaryRDLWriter writer;
            unsigned int written = 0;
            if (!writer.WriteBuffer(rdl, static_cast<char*>(buffer), capacity, written))
                return 0;
            *size = written;
            return 1;
        }

        int __cdecl PluginRdlToText(void const* rdl, unsigned int size, wchar_t* buffer,
                                    unsigned int capacity)
        {
            if (buffer == nullptr || capacity == 0)
                return 0;
            buffer[0] = L'\0';
            if (rdl == nullptr)
                return 0;
            // The reader's result is false for any styled list; the text is complete anyway.
            CBinaryRDLReader reader;
            unsigned int ignored = 0;
            reader.ExtractTextFromBuffer(buffer, capacity - 1, ignored,
                                         static_cast<char const*>(rdl), size);
            buffer[capacity - 1] = L'\0';
            return 1;
        }

        // Checks and loads one file; returns true when the plugin is attached.
        bool AttachFile(HostState& state, DecompHost host, std::string const& folder,
                        std::string const& file)
        {
            std::string const path = folder + file;
            DecompPluginInfo info = {};
            if (char const* const reason = ReadInfo(path, info))
            {
                Warn(file.c_str(), reason);
                return false;
            }
            char text[0x100];
            if (info.ApiMajor != DECOMP_PLUGIN_API_MAJOR || info.ApiMinor > DECOMP_PLUGIN_API_MINOR)
            {
                snprintf(text, sizeof(text), "built for API %u.%u, the game has API %u.%u",
                         info.ApiMajor, info.ApiMinor, DECOMP_PLUGIN_API_MAJOR,
                         DECOMP_PLUGIN_API_MINOR);
                Warn(file.c_str(), text);
                return false;
            }
            if (info.BuildStamp[0] != '\0' && strcmp(info.BuildStamp, DECOMP_BUILD_STAMP) != 0)
            {
                Warn(file.c_str(), "built with the headers of another decomp build");
                return false;
            }

            HMODULE const module = LoadLibraryA(path.c_str());
            if (module == nullptr)
            {
                snprintf(text, sizeof(text), "Windows could not load it (error %lu)",
                         GetLastError());
                Warn(file.c_str(), text);
                return false;
            }
            DecompPluginAttachFn const attach = reinterpret_cast<DecompPluginAttachFn>(
                GetProcAddress(module, DECOMP_PLUGIN_ATTACH_EXPORT));
            DecompPluginDetachFn const detach = reinterpret_cast<DecompPluginDetachFn>(
                GetProcAddress(module, DECOMP_PLUGIN_DETACH_EXPORT));
            if (attach == nullptr || detach == nullptr)
            {
                FreeLibrary(module);
                Warn(file.c_str(), "DecompPluginAttach or DecompPluginDetach is not exported");
                return false;
            }

            state.Plugins.push_back(LoadedPlugin());
            LoadedPlugin& loaded = state.Plugins.back();
            loaded.Host = host;
            loaded.File = file;
            loaded.Module = module;
            loaded.Info = info;
            loaded.DetachFn = detach;
            DecompPluginHost& table = loaded.Table;
            table = DecompPluginHost();
            table.Size = sizeof(DecompPluginHost);
            table.ApiMajor = DECOMP_PLUGIN_API_MAJOR;
            table.ApiMinor = DECOMP_PLUGIN_API_MINOR;
            table.Host = host;
            table.Plugin = &loaded;
            table.Log = PluginLog;
            table.RegisterHook = PluginRegisterHook;
            table.GetSetting = PluginGetSetting;
            table.SetSetting = SetSettingOf(host);
            table.RdlFromXml = PluginRdlFromXml;
            table.RdlToText = PluginRdlToText;
            table.Client = state.Tables.Client;
            table.Server = state.Tables.Server;

            if (attach(&table) == 0)
            {
                // The plugin declines this host: its hooks go, silently.
                std::vector<Hook>& hooks = state.Hooks;
                for (std::vector<Hook>::iterator it = hooks.begin(); it != hooks.end();)
                    it = it->Plugin == &loaded ? hooks.erase(it) : it + 1;
                state.Plugins.pop_back();
                FreeLibrary(module);
                return false;
            }
            g_Fdump(FDUMP_NOTICE, "Plugin: %s attached (API %u.%u, host %s)\n", file.c_str(),
                    info.ApiMajor, info.ApiMinor, HostName(host));
            return true;
        }
    } // namespace

    void Attach(DecompHost host, HostTables const& tables)
    {
        HostState* const state = GetHost(host);
        if (state == nullptr || !state->Plugins.empty())
            return;
        state->Tables = tables;

        bool const dedicated = host == DECOMP_HOST_DEDICATED_SERVER;
        char const* const list = dedicated ? s_ServerPlugins : s_GamePlugins;
        char const* const ownSuffix = host == DECOMP_HOST_GAME ? "_client.dll" : "_server.dll";
        char const* const otherSuffix = host == DECOMP_HOST_GAME ? "_server.dll" : "_client.dll";
        std::string const folder = ExeFolder();

        state->Attaching = true;
        char name[LIST_CHARS];
        char const* cursor = list;
        while ((cursor = DecompExtended::NextListItem(cursor, name, sizeof(name))) != nullptr)
        {
            std::string const file = std::string(name) + ownSuffix;
            if (FileExists(folder + file))
            {
                AttachFile(*state, host, folder, file);
                continue;
            }
            // A plugin may have one part only. The game warns about a name with neither file;
            // its single player server does not repeat it.
            bool const otherPart = !dedicated && FileExists(folder + name + otherSuffix);
            if (dedicated)
                g_Fdump(FDUMP_WARNING, "Plugin: %s: no %s beside the EXE\n", name, file.c_str());
            else if (!otherPart && host == DECOMP_HOST_GAME)
                g_Fdump(FDUMP_WARNING, "Plugin: %s: neither %s nor %s%s beside the EXE\n", name,
                        file.c_str(), name, otherSuffix);
        }
        state->Attaching = false;
    }

    void Detach(DecompHost host)
    {
        HostState* const state = GetHost(host);
        if (state == nullptr)
            return;
        while (!state->Plugins.empty())
        {
            LoadedPlugin& loaded = state->Plugins.back();
            loaded.DetachFn();
            std::vector<Hook>& hooks = state->Hooks;
            for (std::vector<Hook>::iterator it = hooks.begin(); it != hooks.end();)
                it = it->Plugin == &loaded ? hooks.erase(it) : it + 1;
            HMODULE const module = loaded.Module;
            state->Plugins.pop_back();
            FreeLibrary(module);
        }
        state->Hooks.clear();
    }

    bool HasHooks(DecompHost host, unsigned int hookID, DecompHookStep step)
    {
        HostState const* const state = GetHost(host);
        if (state == nullptr)
            return false;
        for (Hook const& hook : state->Hooks)
        {
            if (hook.HookID == hookID && hook.Step == step)
                return true;
        }
        return false;
    }

    int RunHooks(DecompHost host, unsigned int hookID, DecompHookStep step, void* args,
                 bool refusable)
    {
        HostState const* const state = GetHost(host);
        if (state == nullptr)
            return DECOMP_CONTINUE;
        // By index: a hook may register another one.
        for (size_t index = 0; index < state->Hooks.size(); ++index)
        {
            Hook const hook = state->Hooks[index];
            if (hook.HookID != hookID || hook.Step != step)
                continue;
            int const result = hook.Fn(hook.Context, args);
            if (result == DECOMP_SKIP && refusable && step == DECOMP_HOOK_BEFORE)
                return DECOMP_SKIP;
        }
        return DECOMP_CONTINUE;
    }

    unsigned int RestoreSettings(DecompHost host)
    {
        HostState* const state = GetHost(host);
        if (state == nullptr)
            return 0;
        unsigned int count = 0;
        for (JournalEntry const& entry : state->Journal)
        {
            if (DecompExtended::SetText(entry.Section.c_str(), entry.Key.c_str(),
                                        entry.Original.c_str(), "Plugin SetSetting restore", true))
            {
                ++count;
            }
        }
        state->Journal.clear();
        return count;
    }
} // namespace PluginHost
