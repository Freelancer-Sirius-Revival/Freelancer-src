// A stack of open registry keys. Each key is opened below the one before it, starting at
// HKEY_CURRENT_USER, and all are closed together.
//
// Retail: freelancer.exe, the inline registry key stack of its callers.

#pragma once

#include <windows.h>

struct RegKeyStack
{
    // Starts with HKEY_CURRENT_USER.
    RegKeyStack();
    ~RegKeyStack();

    // Does not close the key. Null when the stack is empty.
    HKEY Pop();
    void CloseAll();
    void PopClose();
    // Opens subKey below the top key. Null when that fails or the stack is full.
    HKEY Open(const char* subKey, REGSAM access);
    // Like Open, but creates a missing key.
    HKEY Create(const char* subKey, REGSAM access);
    // Null when the stack is empty.
    HKEY Top() const;
    LONG SetString(const char* name, const char* value);

private:
    int m_Depth;
    HKEY m_Keys[32];
};

// The registry path of the game below HKEY_CURRENT_USER.
extern const char* g_FreelancerRegKey;
