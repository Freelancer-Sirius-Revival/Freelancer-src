// The interface of CFLListBox without MFC types, for non-MFC files such as StarSystemList.cpp.
//
// Retail: FLServer.exe, the first base of CFLListBox.

#pragma once

#include <windows.h>
#include "Server/PlayerDB.h"

class IFLListBox
{
public:
    virtual void AddItem(const wchar_t* text, DWORD_PTR data) = 0;
    virtual void GetItemText(int index, CaseInsensitiveWString& outText) = 0;
    virtual int SelectItem(const wchar_t* text) = 0;
    virtual void SetItemColor(DWORD_PTR data, COLORREF color) = 0;
    virtual void RemoveItemColor(DWORD_PTR data) = 0;
    virtual COLORREF GetItemColor(DWORD_PTR data) = 0;
    virtual void SetItemItalic(DWORD_PTR data, bool italic) = 0;
    virtual bool IsItemItalic(DWORD_PTR data) const = 0;
    virtual void SetItemBold(DWORD_PTR data, bool bold) = 0;
    virtual bool IsItemBold(DWORD_PTR data) const = 0;
};
