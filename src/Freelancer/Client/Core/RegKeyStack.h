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
    HKEY Open(char const* subKey, REGSAM access);
    // Like Open, but creates a missing key.
    HKEY Create(char const* subKey, REGSAM access);
    // Null when the stack is empty.
    HKEY Top() const;
    LONG SetString(char const* name, char const* value);

private:
    int m_Depth;
    HKEY m_Keys[32];
};

// The registry path of the game below HKEY_CURRENT_USER.
constexpr char FREELANCER_REGISTRY_KEY[] = "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0";
