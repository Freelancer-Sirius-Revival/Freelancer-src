// The CWinFactory registry: registering and unregistering factories and creating a widget by
// class name. Declared in WinFactory.h.
//
// Retail: freelancer.exe, class WinFactory.

#include "WinFactory.h"

#include "Interface/Controls/NNTextControl.h"

#include <string.h>

// Variables local to this file.
namespace
{
    // Zero-initialised before any dynamic initializer runs, so CWinfactory<T>
    // globals may register from their own static constructors in any order.
    CWinFactory* s_WinFactoryHead = nullptr;
} // namespace

CWinFactory::CWinFactory(char const* name)
    : Next(nullptr)
    , NameLength(0)
{
    ClassName[0] = '\0';
    unsigned length = 0;
    if (name != nullptr)
    {
        length = (unsigned)strlen(name);
        if (length >= sizeof(ClassName))
            length = sizeof(ClassName) - 1;
        memcpy(ClassName, name, length);
        ClassName[length] = '\0';
    }
    NameLength = length;
    WinFactoryRegister(this);
}

// Retail: 0x00579380
CWinFactory::~CWinFactory()
{
    WinFactoryUnregister(this);
}

// Retail: 0x0059dab0
void WinFactoryRegister(CWinFactory* factory)
{
    factory->Next = s_WinFactoryHead;
    s_WinFactoryHead = factory;
}

// Retail: 0x0059dad0
void WinFactoryUnregister(CWinFactory* factory)
{
    CWinFactory* prev = nullptr;
    CWinFactory* walk = s_WinFactoryHead;
    while (walk != nullptr)
    {
        if (walk == factory)
            break;
        prev = walk;
        walk = walk->Next;
    }
    if (walk == nullptr)
        return;
    if (prev != nullptr)
        prev->Next = walk->Next;
    else
        s_WinFactoryHead = walk->Next;
    factory->Next = nullptr;
}

// The newest exact class name match wins. Only a successful Create receives the nickname.
// Retail: 0x0059db20
CWin3D* WinFactoryCreate(char const* nickname, char const* className, CWin3D* parent,
                        void* payload)
{
    if (className == nullptr)
        return nullptr;

    CWinFactory* factory = s_WinFactoryHead;
    while (factory != nullptr)
    {
        if (strcmp(factory->ClassName, className) == 0)
            break;
        factory = factory->Next;
    }
    if (factory == nullptr)
        return nullptr;

    CWin3D* widget = factory->Create(parent, payload);
    if (widget == nullptr)
        return nullptr;

    widget->SetName(nickname);
    return widget;
}

