// The class factory of gundll.dll, which DllGetClassObject creates, and the table of its classes.
//
// Retail: gundll.dll, CGunClassFactory and the class table.

#pragma once

#include <windows.h>
#include <unknwn.h>

struct GunClassEntry
{
    const GUID* ClassID;
    HRESULT(__stdcall* Create)(IUnknown** object);
};

extern const GunClassEntry GUN_CLASSES[1];

class CGunClassFactory : public IClassFactory
{
public:
    explicit CGunClassFactory(unsigned long classIndexIn);

    // IUnknown and IClassFactory. object is not written on a failure.
    HRESULT __stdcall QueryInterface(REFIID iid, void** object) override;
    ULONG __stdcall AddRef() override;
    ULONG __stdcall Release() override;
    // CLASS_E_NOAGGREGATION with an outer object.
    HRESULT __stdcall CreateInstance(IUnknown* outer, REFIID iid, void** object) override;
    // Counts as a reference to the factory.
    HRESULT __stdcall LockServer(BOOL lock) override;

private:
    volatile long m_RefCount;
    unsigned long m_ClassIndex;    // index into GUN_CLASSES
};
