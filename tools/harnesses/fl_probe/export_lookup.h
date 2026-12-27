// export_lookup.h -- finds the exports of the game's DLLs by their decorated names.
//
// The decorated name of a function holds the types of its parameters. The decomp has own types for
// the IDs (StarSystemID in Common/IDTypes.h), the original DLLs and older builds have unsigned int.
// The harness names the functions with unsigned int, and these functions find both forms.

#pragma once

#include <windows.h>

#pragma warning(push)
#pragma warning(disable : 4091)
#include <dbghelp.h>
#pragma warning(pop)

#include <cctype>
#include <cstring>
#include <string>

#pragma comment(lib, "dbghelp.lib")

// The declaration of a decorated name with unsigned int in place of every enum whose name ends
// with ID.
inline std::string PlainDeclaration(const char* decoratedName) {
    char text[4096];
    if (UnDecorateSymbolName(decoratedName, text, sizeof(text), UNDNAME_COMPLETE) == 0) {
        return decoratedName;
    }
    const std::string keyword = "enum ";
    std::string declaration = text;
    for (size_t start = declaration.find(keyword); start != std::string::npos;
         start = declaration.find(keyword, start + 1)) {
        size_t end = start + keyword.size();
        while (end < declaration.size() &&
               (std::isalnum(static_cast<unsigned char>(declaration[end])) || declaration[end] == '_')) {
            ++end;
        }
        if (declaration.compare(end - 2, 2, "ID") == 0) {
            declaration.replace(start, end - start, "unsigned int");
        }
    }
    return declaration;
}

// True when both names are the same function, apart from the types of the IDs.
inline bool IsSameExport(const char* name, const char* otherName) {
    if (std::strcmp(name, otherName) == 0) {
        return true;
    }
    // Up to the end of the qualified name both are equal.
    const char* const nameEnd = std::strstr(name, "@@");
    return name[0] == '?' && nameEnd != nullptr &&
           std::strncmp(name, otherName, nameEnd + 2 - name) == 0 &&
           PlainDeclaration(name) == PlainDeclaration(otherName);
}

// GetProcAddress, also for a function with an ID type in its decorated name.
inline FARPROC FindExport(HMODULE module, const char* name) {
    if (module == nullptr) {
        return nullptr;
    }
    if (FARPROC const function = GetProcAddress(module, name)) {
        return function;
    }
    const auto* base = reinterpret_cast<const unsigned char*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (dir.VirtualAddress == 0) {
        return nullptr;
    }
    const auto* exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    const auto* names = reinterpret_cast<const DWORD*>(base + exports->AddressOfNames);
    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        const char* const exportName = reinterpret_cast<const char*>(base + names[i]);
        if (IsSameExport(name, exportName)) {
            return GetProcAddress(module, exportName);
        }
    }
    return nullptr;
}
