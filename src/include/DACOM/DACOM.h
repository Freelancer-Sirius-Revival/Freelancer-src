// The core DACOM definitions: Genresult and the result codes, IDAComponent, the creation
// descriptors, the component manager (ICOManager), IComponentFactory, IRegExp and the exports of
// dacom.dll. Interface ids are strings such as "1.11_ICOManager"; they are collected in IIDs.h.
//
// Retail: dacom.dll.

#pragma once

#include <windows.h>

#include <cstring>

#include "IIDs.h"
#include "FdumpSeverity.h"

typedef long Genresult;

// Result codes that every module uses.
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

struct IAggregateComponent : IDAComponent
{
    virtual Genresult DACOM_API Initialize() = 0;
};

// Takes one from the count; true when the caller must destroy the object. The count is then one
// again, so that references taken and released during the destruction do not destroy it twice.
inline bool DacomReleaseReachesZero(unsigned long& refCount)
{
    if (refCount != 0)
        --refCount;
    if (refCount != 0)
        return false;
    refCount = 1;
    return true;
}

// The creation descriptors. Every factory tests Size and the name.
struct ComponentDesc  // retail: DACOMDESC
{
    unsigned long Size;
    const char* InterfaceName;
};

// An aggregated component. Outer controls the identity, null when the component stands alone;
// InnerOut receives the component's own unknown.
struct AggregatedComponentDesc : ComponentDesc  // retail: AGGDESC
{
    IDAComponent* Outer;
    IDAComponent** InnerOut;
    const char* Value;        // a text for the component (a profile value or section), or null
};

// An engine component. CEngineObject::LoadEngineComponents creates one for each line of the
// profile and passes the text of the line in Value.
struct EngineComponentDesc : AggregatedComponentDesc
{
    IDAComponent* SystemContainer;
};

constexpr unsigned long DACOM_REGISTER_PRIORITY_LOWER = 0x40000000;
constexpr unsigned long DACOM_REGISTER_PRIORITY_HIGHER = 0x80000000;

// Returning 0 stops ICOManager::EnumerateComponents.
using ComponentEnumCallback = int(__cdecl*)(IDAComponent* factory, const char* name,
                                             unsigned long priority, void* context);

// The component manager; DACOM_Acquire returns it.
struct ICOManager : IDAComponent
{
    // Tries the factories with the name in order of priority until one returns GR_OK. Without a
    // name, or with "COManager", the manager itself is returned.
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0;
    // Higher priorities are tried first, among equal ones the newest factory.
    virtual Genresult DACOM_API RegisterComponent(IDAComponent* factory, const char* name,
                                                  unsigned long priority) = 0;
    virtual Genresult DACOM_API UnregisterComponent(IDAComponent const* factory, const char* name) = 0;
    // A null name means every factory.
    virtual Genresult DACOM_API EnumerateComponents(const char* name, ComponentEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult DACOM_API AddLibrary(const char* dllName) = 0;
    virtual Genresult DACOM_API RemoveLibrary(const char* dllName) = 0;
    virtual Genresult DACOM_API Shutdown() = 0;
    // Parses the INI and loads the libraries it lists. The result is that of the parser only.
    virtual Genresult DACOM_API SetINIConfig(const char* iniPath, unsigned int flags) = 0;
    // iniPath is the INI text, not a file name.
    static constexpr unsigned int INI_CONFIG_FROM_TEXT = 2;
};

struct IComponentFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) = 0;
};

// The "RegExp" component. The pattern and the subject belong to the caller and must stay valid.
struct IRegExp : IDAComponent
{
    // True when the pattern compiled.
    virtual bool DACOM_API CompilePattern(const char* pattern) = 0;
    // 0 without a match.
    virtual int DACOM_API Search(const char* subject) = 0;
    // Copies a capture into buffer, or into a buffer of the object when it is null. At most size
    // characters are copied, and a terminator after them.
    virtual char* DACOM_API CopyCapture(int index, char* buffer, int size, int skip, int nullOnFail) = 0;
    // The start of a capture in characters from the start of the match; -1 without one.
    virtual int DACOM_API GetCaptureOffsetFromMatch(int index) const = 0;
    // The same from the start of the subject.
    virtual int DACOM_API GetCaptureOffsetFromSubject(int index) const = 0;
};

namespace DACOM_CRC
{
    // CRC-32 of the lower-case name; the libraries find names by it.
    unsigned long __cdecl GetCRC32(const char* str);
    // The same over [begin, end); an empty range gives 0.
    unsigned long __cdecl GetCRC32(const char* begin, const char* end);
    // CRC-32 of the name as it is spelled, with the same table; null gives 0.
    unsigned long __cdecl GetCaseSensitiveCRC32(const char* str);
    // Continues an earlier result over another text. GetContinuedCRC32(0, s) is GetCRC32(s).
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, const char* str);
    unsigned long __cdecl GetContinuedCRC32(unsigned long initialCRC, char ch);
    int __cdecl CompareStringsI(const char* a, const char* b);
}

// A name and its DACOM_CRC::GetCRC32, the key of the texture, material, archetype and hardpoint
// lookups. Most of them read only the CRC.
struct NameKey
{
    const char* Name;
    unsigned long CRC;
};

inline NameKey MakeNameKey(const char* name)
{
    return {name, DACOM_CRC::GetCRC32(name)};
}

#define DACOM_LINK __declspec(dllimport)

// Shows a fatal error to the user and returns when the user has closed the message.
typedef void(__cdecl* FatalErrorDisplayFn)(const char* text);

extern "C"
{
    // The component manager, without a new reference.
    ICOManager* DACOM_Acquire();
    Genresult __cdecl DACOM_GetDllVersion(const char* module, unsigned int* major,
                                          unsigned int* minor, unsigned int* build);
    Genresult __cdecl DACOM_GetVersion(unsigned int* major, unsigned int* minor,
                                       unsigned int* build);
    DACOM_LINK extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);  // retail: FDUMP

    // Decomp-only. Ends the process on an error the game cannot go on from. The message is one
    // sentence that names the file, the section and the nickname at fault. It goes to FDUMP and to
    // the display, if the exe has set one. The process ends with exit code 1, without atexit
    // handlers, DLL teardown or the crash reporter.
    __declspec(noreturn) void __cdecl DACOM_FatalError(const char* file, int line,
                                                       const char* format, ...);
    // Decomp-only. Null shows nothing.
    void __cdecl DACOM_SetFatalErrorDisplay(FatalErrorDisplayFn display);
}

// Writes one message to FDUMP with its source file and line.
inline void FdumpAt(int severity, const char* file, int line, const char* message)
{
    g_Fdump(severity, FdumpFormat(severity), file, line, message);
}
