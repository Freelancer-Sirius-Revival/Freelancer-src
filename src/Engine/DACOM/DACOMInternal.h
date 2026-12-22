// Declarations shared by the dacom.dll source files: the string copy helpers, the private
// IProfileParser2 interface and the built-in profile parser factory.
//
// The component manager is in DACOM.cpp, the INI parser in INIParser.cpp and the RegExp
// component in RegExp.cpp.

#pragma once

#include "DACOM/DACOM.h"

#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    // Every INI and registry string is copied with new[strlen + 1] and freed with FreeString.
    // A null source stays null.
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

    // The visitor IProfileParser2::EnumerateSections / EnumerateKeys call with (face, name,
    // value, context); a zero return stops the walk.
    struct IProfileParserVisitor
    {
        virtual int DACOM_API Visit(IProfileParser2* parser, const char* name, const char* value,
                                    void* context) = 0;
    };

    // "1.11_IProfileParser2", the parser's second face. Private to dacom.dll: SetINIConfig
    // (flag 2) is its only user. The methods it shares with IProfileParser carry the same names
    // so one override serves both faces.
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

// Called from DllMain: registers the RegExp factory (RegExp.cpp).
void RegisterRegExpComponent();
