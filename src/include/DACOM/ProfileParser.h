// IProfileParser: the INI interface of the parser in dacom.dll, which reads DACOM.INI.

#pragma once

#include "DACOM/DACOM.h"

typedef int(DACOM_API* SectionEnumCallback)(void* parser, const char* name, void* context);

// Reads the sections and keys of a loaded INI file.
struct IProfileParser : IDAComponent
{
    // The only flags that OpenSection accepts.
    enum : unsigned int
    {
        OPEN_SECTION_FLAGS = 3
    };

    virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0;
    virtual int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) = 0;
    virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;
    virtual int DACOM_API CloseSection(void* handle) = 0;
    virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                   unsigned int bufferSize) = 0;
    virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                    unsigned int bufferSize) = 0;
};
