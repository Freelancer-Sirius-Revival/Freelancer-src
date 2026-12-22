#pragma once

#include <cstring>

// Cuts the path in front of src from a log message, so that messages are the same in every
// checkout (with /FC the compiler puts absolute paths into __FILE__).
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
