// Declarations shared by the dacom.dll source files.

#pragma once

#include "DACOM/DACOM.h"

#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    // Null stays null. FreeString frees the copy.
    char* DuplicateString(const char* source)
    {
        if (source == nullptr)
            return nullptr;
        const size_t bytes = std::strlen(source) + 1;
        char* copy = new char[bytes];
        std::memcpy(copy, source, bytes);
        return copy;
    }

    void FreeString(char* text)
    {
        delete[] text;
    }

    struct IProfileParser2;

    // A return of 0 stops the walk.
    struct IProfileParserVisitor
    {
        virtual int DACOM_API Visit(IProfileParser2* parser, const char* name, const char* value,
                                    void* context) = 0;
    };

    // A second interface of the parser, which only dacom.dll uses. The methods it shares with
    // IProfileParser have the same names, so one override serves both.
    struct IProfileParser2 : IDAComponent
    {
        virtual Genresult DACOM_API LoadFile(const char* path, unsigned int flags) = 0;
        virtual Genresult DACOM_API LoadFromMemory(const char* buffer, unsigned int size) = 0;
        virtual void* DACOM_API OpenSection(const char* name, unsigned int flags) = 0;
        virtual int DACOM_API CloseSection(void* handle) = 0;
        virtual int DACOM_API ReadLine(void* handle, int index, char* buffer,
                                       unsigned int bufferSize) = 0;
        virtual int DACOM_API GetString(void* handle, const char* key, char* buffer,
                                        unsigned int bufferSize) = 0;
        virtual int DACOM_API EnumerateSections(IProfileParserVisitor* visitor, void* context) = 0;
        virtual int DACOM_API EnumerateKeys(IProfileParserVisitor* visitor, void* handle,
                                            void* context) = 0;
    };
} // namespace

// A new factory of the built-in profile parser (INIParser.cpp), or null when memory is exhausted. The component
// manager registers one as "ProfileParser" and one as "ProfileParser2"; both create the same component.
IComponentFactory* CreateProfileParserFactory(const char* name);

void RegisterRegExpComponent();
