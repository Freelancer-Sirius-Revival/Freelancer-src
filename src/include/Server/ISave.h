// ISave, the writer of a saved character file.
//
// Retail: Server.dll, class ISave.

#pragma once

#include <cstdio>

// Without a virtual destructor, so it cannot be deleted through this type. It stays a struct
// because the exported Reputation::Save takes `struct ISave*`.
struct ISave
{
public:
    virtual FILE* GetFile() const = 0;
    virtual void WriteSection(char const* name) = 0;
    virtual void WriteFloat(char const* key, float value) = 0;
    virtual void WriteUInt(char const* key, unsigned int value) = 0;
    virtual void WriteInt(char const* key, int value) = 0;
    virtual void WriteString(char const* key, char const* value) = 0;
    virtual void WriteLine(char const* text) = 0;

protected:
    ~ISave() {}   // not virtual
};
