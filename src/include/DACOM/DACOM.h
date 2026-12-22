// The core DACOM definitions: Genresult and the result codes, IDAComponent, IAggregateComponent
// and the creation descriptors, the component manager (ICOManager), IComponentFactory, IRegExp and the C exports of
// dacom.dll.
//
// C exports are __cdecl; interface methods are __stdcall (this on the stack). Interface ids are
// strings such as "1.11_ICOManager", not COM GUIDs; they are collected in IIDs.h.
//
// Retail: dacom.dll.

#pragma once

#include <windows.h>

#include <cstring>

#include "IIDs.h"
#include "FdumpSeverity.h"

typedef long Genresult;

// Shared DACOM result codes; module-specific failures remain with their modules.
static const Genresult GR_OK = 0;
static const Genresult GR_GENERIC = (Genresult)0xFFFFFFFF;
static const Genresult GR_INVALID_PARMS = (Genresult)0xFFFFFFFE;
static const Genresult GR_INTERFACE_UNSUPPORTED = (Genresult)0xFFFFFFFD;
static const Genresult GR_OUT_OF_MEMORY = (Genresult)0xFFFFFFFC;
// The operation is part of the interface but the object does not support it.
static const Genresult GR_NOT_IMPLEMENTED = (Genresult)0xFFFFFFF9;
// The object, channel or level the call names does not exist.
static const Genresult GR_NOT_FOUND = (Genresult)0xFFFFFFF8;

#define DACOM_API __stdcall

struct IDAComponent
{
    virtual Genresult DACOM_API QueryInterface(const char* iid, void** out) = 0;
    virtual unsigned long DACOM_API AddRef() = 0;
    virtual unsigned long DACOM_API Release() = 0;
};

// Aggregate initialization is defined by the concrete component.
struct IAggregateComponent : IDAComponent
{
    virtual Genresult DACOM_API Initialize() = 0;
};

// Decrement a nonzero count. At zero, restore the count of one for teardown
// and tell the caller to destroy the object and return zero.
inline bool DacomReleaseReachesZero(unsigned long& refCount)
{
    if (refCount != 0)
        --refCount;
    if (refCount != 0)
        return false;
    refCount = 1;
    return true;
}

// The DACOM creation descriptors. CreateInstance takes a ComponentDesc; each factory tests `Size`
// and the name and reads the longer record it expects. The 0xC descriptor of the 3DMathEngine
// component is MathDesc (X86Math/X86Math.h).
struct ComponentDesc  // retail: DACOMDESC
{
    unsigned long Size;
    const char* InterfaceName;
};

// 0x14: an aggregated component. The outer component controls identity (null when the component
// is not aggregated); InnerOut receives the component's inner unknown.
struct AggregatedComponentDesc : ComponentDesc  // retail: AGGDESC
{
    IDAComponent* Outer;
    IDAComponent** InnerOut;
    const char* Value;        // a text for the component (a profile value or section), or null
};
static_assert(sizeof(AggregatedComponentDesc) == 0x14, "aggregate descriptor is 0x14 bytes");

// 0x18: an engine component. CEngineObject::LoadEngineComponents builds it on the stack for every
// engine component it creates from a profile line, with the line's value text in Value; the
// component factories check Size == 0x18 and the name.
struct EngineComponentDesc : AggregatedComponentDesc
{
    IDAComponent* SystemContainer;
};
static_assert(sizeof(EngineComponentDesc) == 0x18, "engine aggregate descriptor is 0x18 bytes");

// Shared registration priorities. DACOM tries higher priorities first.
constexpr unsigned long DACOM_REGISTER_PRIORITY_LOWER = 0x40000000;
constexpr unsigned long DACOM_REGISTER_PRIORITY_HIGHER = 0x80000000;

// Returning zero stops ICOManager::EnumerateComponents.
using ComponentEnumCallback = int(__cdecl*)(IDAComponent* factory, const char* name,
                                             unsigned long priority, void* context);

// The component manager singleton that DACOM_Acquire returns.
struct ICOManager : IDAComponent
{
    // Try factories in priority order until one returns GR_OK. A missing descriptor or name
    // or the exact name "COManager" requests the manager itself.
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0;
    // Higher unsigned priorities come first. The newest factory wins a tie.
    virtual Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name,
                                                  unsigned long priority) = 0;
    // A null name searches every registration.
    virtual Genresult DACOM_API UnregisterComponent(IDAComponent* factory, const char* name) = 0;
    // A null name walks every registration.
    virtual Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult DACOM_API AddLibrary(const char* dllName) = 0;
    virtual Genresult DACOM_API RemoveLibrary(const char* dllName) = 0;
    virtual Genresult DACOM_API Shutdown() = 0;
    // With INI_CONFIG_FROM_TEXT the input contains the INI text itself. The result reports
    // parsing only.
    virtual Genresult DACOM_API SetINIConfig(const char* iniPath, unsigned int flags) = 0;
    // SetINIConfig flag: iniPath is the INI text, not a file name.
    static constexpr unsigned int INI_CONFIG_FROM_TEXT = 2;
};

struct IComponentFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0;
};

// "RegExp" component: the compiled program is owned; pattern and subject are borrowed.
struct IRegExp : IDAComponent
{
    // Frees the previous program, regcomp(pattern); true when it compiled.
    virtual bool DACOM_API CompilePattern(const char* pattern) = 0;
    // Remembers subject, returns regexec(program, subject) (0 when no program).
    virtual int DACOM_API Search(const char* subject) = 0;
    // Copies to buffer or object-owned scratch and appends NUL.
    virtual char* DACOM_API CopyCapture(int index, char* buffer, int size, int skip, int nullOnFail) = 0;
    // startp[index] - startp[0], or -1.
    virtual int DACOM_API GetCaptureOffsetFromMatch(int index) = 0;
    // startp[index] - subject, or -1.
    virtual int DACOM_API GetCaptureOffsetFromSubject(int index) = 0;
};

namespace DACOM_CRC
{
    // CRC-32 over the lower-cased name; the component manager's registry is keyed by it.
    unsigned long __cdecl GetCRC32(const char* str);
    // The same over [begin, end); begin == end returns 0. No module calls it.
    unsigned long __cdecl GetCRC32(const char* begin, const char* end);
    // CRC-32 over the name as it is spelled, with the same table; null gives 0.
    unsigned long __cdecl GetCaseSensitiveCRC32(const char* str);
    // Continues a prior GetCRC32/GetContinuedCRC32 result over another string (null str ->
    // initialCRC unchanged; GetContinuedCRC32(0, s) == GetCRC32(s)).
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, const char* str);
    // Single-character overload, one CRC table step over ch (case-folded).
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, char ch);
    int __cdecl CompareStringsI(const char* a, const char* b);
}

// A lookup key by name: the name and its DACOM_CRC::GetCRC32. The engine's archetype and
// hardpoint lookups, the texture and material libraries (FindTextureByCRC, FindMaterialByCRC) and
// RendComp's VMesh library take it; most of them read only the CRC.
struct NameKey
{
    const char* Name;
    unsigned long CRC;
};

#define DACOM_LINK __declspec(dllimport)

// Shows the text of a fatal error to the user; installed by the exe with
// DACOM_SetFatalErrorDisplay. It returns when the user has closed the message.
typedef void(__cdecl* FatalErrorDisplayFn)(const char* text);

extern "C"
{
    // Construct the singleton on first use and return it without adding a reference.
    ICOManager* DACOM_Acquire();
    Genresult __cdecl DACOM_GetDllVersion(const char* module, unsigned int* major,
                                          unsigned int* minor, unsigned int* build);
    Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                       unsigned int* build);
    DACOM_LINK extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);  // retail: FDUMP

    // Decomp-only. Ends the process on an error the game cannot go on from. The printf-style
    // message (one sentence that names the file, the section and the nickname at fault) goes
    // to FDUMP as FDUMP_FATAL with file and line, then to the display the exe installed, if any
    // (the client shows a message box; the dedicated server has its console log only). The
    // process then ends with exit code 1, without atexit handlers, DLL teardown or the crash
    // reporter.
    __declspec(noreturn) void __cdecl DACOM_FatalError(const char* file, int line,
                                                       const char* format, ...);
    // Decomp-only. Installs the display DACOM_FatalError calls; null shows nothing.
    void __cdecl DACOM_SetFatalErrorDisplay(FatalErrorDisplayFn display);
}

// FDUMP of one message with its source file and line, in the format of its severity
// (FdumpFormat).
inline void FdumpAt(int severity, const char* file, int line, const char* message)
{
    g_Fdump(severity, FdumpFormat(severity), file, line, message);
}
