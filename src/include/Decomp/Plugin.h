/* The plugin interface of the decomp: what a plugin DLL exports and what a host gives it.
 *
 * A plugin N is up to two DLLs beside the EXE: N_client.dll, loaded by freelancer.exe (host
 * GAME), and N_server.dll, loaded by Server.dll (host LOCAL_SERVER in single player,
 * DEDICATED_SERVER in FLServer). decomp_extended.ini lists the plugins: [Plugins] game for
 * freelancer.exe and its single player server, [Plugins] server for FLServer.
 *
 * Before a DLL runs any code the host reads its data export DecompPluginInfoData from the file
 * mapped as an image resource: a DLL without it, of another API major version, of a newer API
 * minor version or with a build stamp other than the host's is refused. Then the host loads it
 * and calls DecompPluginAttach; a plugin that returns 0 declines the host and is unloaded.
 * DecompPluginDetach runs before the host unloads it.
 *
 * The interface is C: __cdecl functions, plain structs that start with their size, tables of
 * function pointers. No C++ object, no memory ownership and no exception crosses it. Texts are
 * valid only during the call that passes them. A plugin that also includes the decomp's C++
 * headers (pub functions, g_Players) is bound to the build whose headers it saw; it compiles
 * with DECOMP_BUILD_STAMP (src/BuildStamp.targets) and the host refuses it in any other build.
 *
 * Client functions and hooks: Decomp/PluginClient.h; server ones: Decomp/PluginServer.h.
 *
 * Decomp-only: no retail counterpart. */

#pragma once

/* MAJOR changes when a member or the meaning of a hook changes; MINOR when a function, a hook id
 * or a member at the end of a struct is added. */
#define DECOMP_PLUGIN_API_MAJOR 1
#define DECOMP_PLUGIN_API_MINOR 0

#define DECOMP_PLUGIN_STAMP_CHARS 48
#define DECOMP_PLUGIN_NAME_CHARS 32

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum DecompHost
{
    DECOMP_HOST_GAME = 1,
    DECOMP_HOST_LOCAL_SERVER = 2,
    DECOMP_HOST_DEDICATED_SERVER = 3
} DecompHost;

typedef enum DecompHookStep
{
    DECOMP_HOOK_BEFORE = 0,
    DECOMP_HOOK_AFTER = 1
} DecompHookStep;

/* What a hook function returns. SKIP is taken only from a BEFORE hook of a hook id that can
 * refuse; it stops the remaining hooks of the step and the host's own action. */
typedef enum DecompHookResult
{
    DECOMP_CONTINUE = 0,
    DECOMP_SKIP = 1
} DecompHookResult;

typedef enum DecompLogSeverity
{
    DECOMP_LOG_NOTICE = 0,
    DECOMP_LOG_WARNING = 1,
    DECOMP_LOG_ERROR = 2
} DecompLogSeverity;

/* The data export DecompPluginInfoData of every plugin DLL (DECOMP_PLUGIN_DECLARE). Only
 * integers and characters, so the host can read it from the unrelocated image. */
typedef struct DecompPluginInfo
{
    unsigned int Size;
    unsigned int ApiMajor;
    unsigned int ApiMinor;
    /* Empty: the plugin uses only the C interface and runs with any build of a compatible API. */
    char BuildStamp[DECOMP_PLUGIN_STAMP_CHARS];
    /* The name the plugin's log lines carry. */
    char Name[DECOMP_PLUGIN_NAME_CHARS];
} DecompPluginInfo;

/* A hook function. args points to the payload struct of the hook id (Size first); context is
 * the value given to RegisterHook. Returns a DecompHookResult. */
typedef int(__cdecl* DecompHookFn)(void* context, void* args);

struct DecompClientApi;
struct DecompServerApi;

/* What a host gives a plugin in DecompPluginAttach; valid until DecompPluginDetach returns. */
typedef struct DecompPluginHost
{
    unsigned int Size;
    unsigned int ApiMajor;
    unsigned int ApiMinor;
    DecompHost Host;
    /* The plugin's handle for Log and RegisterHook. */
    void* Plugin;

    /* One line in the game's log (FLSpew.txt, the server's console), after "Plugin <name>: ". */
    void(__cdecl* Log)(void* plugin, int severity, const char* text);
    /* Calls fn with the hook id's payload at that step. Hooks run by ascending priority, equal
     * priorities in load order. Returns 0 for an unknown hook id or step. */
    int(__cdecl* RegisterHook)(void* plugin, unsigned int hookID, DecompHookStep step,
                               int priority, DecompHookFn fn, void* context);
    /* The value of a decomp_extended.ini key as the file would write it. Returns the number of
     * characters of the whole value (without the closing zero), or -1 for an unknown key; the
     * buffer receives as much as fits, zero-terminated. */
    int(__cdecl* GetSetting)(const char* section, const char* key, char* buffer,
                             unsigned int capacity);
    /* Sets a decomp_extended.ini key as a line of the file would, with the file's rules for its
     * type, and keeps the value for modules that register the key later. A key client and
     * server must agree on is taken only during attach. Returns 1, or 0 when the key is
     * unknown or refuses the value (a log line says why). */
    int(__cdecl* SetSetting)(const char* section, const char* key, const char* value);
    /* Encodes XML text (as FLHook's) into the binary display list chat carries. Returns 1 and
     * the size in *size, or 0 when the text does not parse or does not fit. */
    int(__cdecl* RdlFromXml)(const wchar_t* xml, void* buffer, unsigned int capacity,
                             unsigned int* size);
    /* The plain text of a binary display list. Returns 1, or 0 when it does not decode. */
    int(__cdecl* RdlToText)(const void* rdl, unsigned int size, wchar_t* buffer,
                            unsigned int capacity);

    /* Host GAME: the client's functions; null on the server hosts. */
    const struct DecompClientApi* Client;
    /* The server hosts: the server's functions; null on host GAME. */
    const struct DecompServerApi* Server;
} DecompPluginHost;

typedef int(__cdecl* DecompPluginAttachFn)(const DecompPluginHost* host);
typedef void(__cdecl* DecompPluginDetachFn)(void);

#ifdef __cplusplus
}
#endif

#define DECOMP_PLUGIN_INFO_EXPORT "DecompPluginInfoData"
#define DECOMP_PLUGIN_ATTACH_EXPORT "DecompPluginAttach"
#define DECOMP_PLUGIN_DETACH_EXPORT "DecompPluginDetach"

#ifdef __cplusplus
#define DECOMP_PLUGIN_EXTERN_C extern "C"
#else
#define DECOMP_PLUGIN_EXTERN_C
#endif

/* In one source file of a plugin: the info export, with the plugin's name and its build stamp
 * ("" for a plugin that uses only the C interface, DECOMP_BUILD_STAMP for one bound to the
 * build), and the declarations of the two functions the plugin defines. */
#define DECOMP_PLUGIN_DECLARE(name, stamp)                                                        \
    DECOMP_PLUGIN_EXTERN_C __declspec(dllexport) const DecompPluginInfo DecompPluginInfoData = {  \
        sizeof(DecompPluginInfo), DECOMP_PLUGIN_API_MAJOR, DECOMP_PLUGIN_API_MINOR, stamp, name}; \
    DECOMP_PLUGIN_EXTERN_C __declspec(dllexport) int __cdecl DecompPluginAttach(                  \
        const DecompPluginHost* host);                                                             \
    DECOMP_PLUGIN_EXTERN_C __declspec(dllexport) void __cdecl DecompPluginDetach(void)
