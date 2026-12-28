// The entry point and the exports of gundll.dll, the client library of the list server.
//
// The decomp does not register the class: DllRegisterServer fails, DllUnregisterServer removes an
// existing registration. DllCanUnloadNow always answers S_FALSE.
//
// Retail: gundll.dll, DllMain, the exports and the registry removal.

#include "GunClassFactory.h"
#include "GunMemory.h"
#include "Text.h"
#include "Decomp/TextBuffer.h"

#include <windows.h>

#include <new>
#include <string.h>

HINSTANCE g_GunModule = nullptr;

// Retail: 0x10001000
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID Reserved)
{
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
        g_GunModule = instance;
    return TRUE;
}

// Retail: 0x10001020
STDAPI DllRegisterServer()
{
    return E_FAIL;
}

// Helpers local to this file.
namespace
{
    // Deletes the registry key of the class.
    // Retail: 0x10001450
    HRESULT __stdcall GunUnregisterInprocServer(const char* classText)
    {
        HKEY key = nullptr;
        DWORD disposition = 0;
        HRESULT result = E_FAIL;
        if (RegCreateKeyExA(HKEY_CLASSES_ROOT, "CLSID", 0, nullptr, 0, KEY_WRITE, nullptr, &key, &disposition) ==
            ERROR_SUCCESS)
        {
            if (key == nullptr)
                return E_FAIL;
            char subKey[80];
            FormatToBuffer(subKey, "%s\\InprocServer32", classText);
            RegDeleteKeyA(key, subKey);
            if (RegDeleteKeyA(key, classText) == ERROR_SUCCESS)
                result = S_OK;
        }
        if (key != nullptr)
            RegCloseKey(key);
        return result;
    }
} // namespace

// Retail: 0x10001030
STDAPI DllUnregisterServer()
{
    for (unsigned long index = 0; index < sizeof(GUN_CLASSES) / sizeof(GUN_CLASSES[0]); ++index)
    {
        char* classText = nullptr;
        GunGUIDToAnsiAlloc(GUN_CLASSES[index].ClassID, &classText);
        if (classText == nullptr)
            return E_OUTOFMEMORY;
        const HRESULT result = GunUnregisterInprocServer(classText);
        GunFree(classText);
        if (result < 0)
            return result;
    }
    return S_OK;
}

// Retail: 0x100010a0
STDAPI DllCanUnloadNow()
{
    return S_FALSE;
}

// object is not written on a failure.
// Retail: 0x100010b0
STDAPI DllGetClassObject(REFCLSID classID, REFIID interfaceID, LPVOID* object)
{
    if (object == nullptr)
        return E_INVALIDARG;
    if (interfaceID != IID_IClassFactory && interfaceID != IID_IUnknown)
        return E_NOINTERFACE;
    unsigned long index = 0;
    while (classID != *GUN_CLASSES[index].ClassID)
    {
        ++index;
        if (index >= sizeof(GUN_CLASSES) / sizeof(GUN_CLASSES[0]))
            return CLASS_E_CLASSNOTAVAILABLE;
    }
    CGunClassFactory* const factory = new (std::nothrow) CGunClassFactory(index);
    if (factory == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = factory->QueryInterface(interfaceID, object);
    factory->Release();
    return result;
}
