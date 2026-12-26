// The list of the widget factories.
//
// Retail: freelancer.exe, class WinFactory.

#include "WinFactory.h"

#include "Interface/Controls/NNTextControl.h"

#include <string.h>

namespace
{
    // Constant initialization: the factories register from the constructors of global objects of
    // other files.
    CWinFactory* s_WinFactoryHead = nullptr;
} // namespace

CWinFactory::CWinFactory(const char* name)
    : Next(nullptr)
{
    ClassName[0] = '\0';
    if (name != nullptr)
    {
        unsigned length = (unsigned)strlen(name);
        if (length >= sizeof(ClassName))
            length = sizeof(ClassName) - 1;
        memcpy(ClassName, name, length);
        ClassName[length] = '\0';
    }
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

// The factory registered last wins when two have the same name.
// Retail: 0x0059db20
CWin3D* WinFactoryCreate(const char* nickname, const char* className, CWin3D* parent,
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

