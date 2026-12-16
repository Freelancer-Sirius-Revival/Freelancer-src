#pragma once

#include <cstring>

// MSVC /FC expands __FILE__ to an absolute path. Keep the path from src onwards
// so logs point to the same file in every checkout. Leave other messages alone.
inline void TrimLogSourcePath(char* text)
{
    static constexpr char path[] = __FILE__;
    static char const* const source = std::strstr(path, "\\src\\include\\DACOM\\LogSource.h");
    if (source == nullptr)
        return;

    size_t const prefix = source + 1 - path;
    if (std::strncmp(text, path, prefix + sizeof("src\\") - 1) == 0)
        std::memmove(text, text + prefix, std::strlen(text + prefix) + 1);
}
