// The widget factories: each creates the class of windows that the ini and page files name with its
// class name.
//
// Retail: freelancer.exe, class WinFactory.

#pragma once

// Every CWinfactory<T> is a global object that registers itself. The class name has at most 31
// characters.

#include "Win3D.h"

class CWinFactory  // retail: WinFactory
{
public:
    explicit CWinFactory(const char* name);
    ~CWinFactory();

    virtual CWin3D* Create(CWin3D* parent, void* payload) = 0;

    CWinFactory* Next;
    char ClassName[32];

private:
    CWinFactory(const CWinFactory&) = delete;
    CWinFactory& operator=(const CWinFactory&) = delete;
};

template <class T>
class CWinfactory : public CWinFactory
{
public:
    explicit CWinfactory(const char* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override
    {
        T* widget = new T();
        widget->ClassName = ClassName;
        if (!widget->Create(parent, payload))
        {
            delete widget;
            return nullptr;
        }
        return widget;
    }
};

void WinFactoryRegister(CWinFactory* factory);

void WinFactoryUnregister(CWinFactory* factory);

// Creates a widget of className with the name nickname (at most 31 characters, null gives an empty
// name). Returns null when the class is unknown or its Create fails.
CWin3D* WinFactoryCreate(const char* nickname, const char* className, CWin3D* parent,
                        void* payload);

// The same for the class T, which has the class name as T::FACTORY_NAME. A derived class with its
// own factory needs its own FACTORY_NAME, otherwise this creates the base class.
template <class T>
T* WinCreate(const char* nickname, CWin3D* parent, void* payload = nullptr)
{
    return static_cast<T*>(WinFactoryCreate(nickname, T::FACTORY_NAME, parent, payload));
}
