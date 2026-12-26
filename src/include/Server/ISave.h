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
    virtual void WriteSection(const char* name) = 0;
    virtual void WriteFloat(const char* key, float value) = 0;
    virtual void WriteUInt(const char* key, unsigned int value) = 0;
    virtual void WriteInt(const char* key, int value) = 0;
    virtual void WriteString(const char* key, const char* value) = 0;
    virtual void WriteLine(const char* text) = 0;

protected:
    ~ISave() {}   // not virtual
};
