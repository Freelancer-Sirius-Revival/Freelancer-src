// Support code of deform_test.exe: the log, number text, hashes, the floating-point state and
// DACOM start-up from a folder of binaries.

#pragma once

#include "deform_abi.h"

#include <bcrypt.h>
#include <float.h>

#pragma comment(lib, "bcrypt.lib")

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace deform_test
{
    // ------------------------------------------------------------------------------------
    // Log
    // ------------------------------------------------------------------------------------

    // SHA-256 through the Windows CNG provider.
    class Sha256
    {
    public:
        Sha256()
        {
            BCryptOpenAlgorithmProvider(&m_Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
            BCryptCreateHash(m_Algorithm, &m_Hash, nullptr, 0, nullptr, 0, 0);
        }
        ~Sha256()
        {
            if (m_Hash != nullptr)
            {
                BCryptDestroyHash(m_Hash);
            }
            if (m_Algorithm != nullptr)
            {
                BCryptCloseAlgorithmProvider(m_Algorithm, 0);
            }
        }
        void Update(const char* data, size_t size)
        {
            BCryptHashData(m_Hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data)), (ULONG)size, 0);
        }
        std::string HexDigest()
        {
            unsigned char digest[32] = {};
            BCryptFinishHash(m_Hash, digest, sizeof(digest), 0);
            std::string text;
            char pair[3];
            for (unsigned char byte : digest)
            {
                std::snprintf(pair, sizeof(pair), "%02x", byte);
                text += pair;
            }
            return text;
        }

    private:
        BCRYPT_ALG_HANDLE m_Algorithm = nullptr;
        BCRYPT_HASH_HANDLE m_Hash = nullptr;
    };

    // The test log: text lines, each ending with '\n', hashed as a whole and written to a file
    // when one is open. Every line is flushed at once, so that the file shows the last line
    // before a crash.
    class Log
    {
    public:
        bool Open(const char* path)
        {
            m_File = std::fopen(path, "wb");
            return m_File != nullptr;
        }

        void Close()
        {
            if (m_File != nullptr)
            {
                std::fclose(m_File);
                m_File = nullptr;
            }
        }

        void Line(const char* format, ...)
        {
            va_list args;
            va_start(args, format);
            int length = std::vsnprintf(nullptr, 0, format, args);
            va_end(args);
            if (length < 0)
            {
                length = 0;
            }
            std::vector<char> text((size_t)length + 2);
            va_start(args, format);
            std::vsnprintf(text.data(), text.size(), format, args);
            va_end(args);
            text[(size_t)length] = '\n';
            m_Hash.Update(text.data(), (size_t)length + 1);
            if (m_File != nullptr)
            {
                std::fwrite(text.data(), 1, (size_t)length + 1, m_File);
                std::fflush(m_File);
            }
            ++m_Lines;
        }

        std::string Digest() { return m_Hash.HexDigest(); }
        unsigned long long LineCount() const { return m_Lines; }

    private:
        FILE* m_File = nullptr;
        Sha256 m_Hash;
        unsigned long long m_Lines = 0;
    };

    // ------------------------------------------------------------------------------------
    // Number text and hashes
    // ------------------------------------------------------------------------------------

    inline unsigned int FloatBits(float value)
    {
        unsigned int bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    // count floats as their hex bits, separated by commas.
    inline std::string HexFloats(const float* values, int count)
    {
        std::string out;
        char text[16];
        for (int index = 0; index < count; ++index)
        {
            std::snprintf(text, sizeof(text), index == 0 ? "%08x" : ",%08x", FloatBits(values[index]));
            out += text;
        }
        return out;
    }

    inline std::string HexWords(const unsigned int* values, int count)
    {
        std::string out;
        char text[16];
        for (int index = 0; index < count; ++index)
        {
            std::snprintf(text, sizeof(text), index == 0 ? "%x" : ",%x", values[index]);
            out += text;
        }
        return out;
    }

    // FNV-1a, 64 bits.
    inline unsigned long long Fnv1a64(const void* data, size_t size)
    {
        unsigned long long hash = 0xcbf29ce484222325ull;
        const unsigned char* bytes = static_cast<const unsigned char*>(data);
        for (size_t index = 0; index < size; ++index)
        {
            hash ^= bytes[index];
            hash *= 0x100000001b3ull;
        }
        return hash;
    }

    // ------------------------------------------------------------------------------------
    // Floating-point state
    // ------------------------------------------------------------------------------------

    // The x87 state of the game client: 24-bit precision, round to nearest, all exceptions
    // masked.
    inline void SetClientFpuMode()
    {
        unsigned int state = 0;
        _controlfp_s(&state, _PC_24 | _RC_NEAR | _MCW_EM, _MCW_PC | _MCW_RC | _MCW_EM);
        _clearfp();
    }

    // ------------------------------------------------------------------------------------
    // DACOM start-up
    // ------------------------------------------------------------------------------------

    typedef abi::ICOManager*(__cdecl* DacomAcquireFn)();
    typedef void(__cdecl* FdumpFn)(int flags, const char* format, ...);

    // Where CaptureFdump writes; set by the test program.
    inline Log*& FdumpLog()
    {
        static Log* log = nullptr;
        return log;
    }

    // Folders that CaptureFdump writes as a placeholder: (folder, placeholder).
    inline std::vector<std::pair<std::string, std::string>>& FdumpFolders()
    {
        static std::vector<std::pair<std::string, std::string>> folders;
        return folders;
    }

    // text with every folder of FdumpFolders, case ignored, as its placeholder.
    inline std::string HideFolders(std::string text)
    {
        for (const auto& folder : FdumpFolders())
        {
            if (folder.first.empty())
            {
                continue;
            }
            size_t index = 0;
            while (index + folder.first.size() <= text.size())
            {
                if (_strnicmp(text.c_str() + index, folder.first.c_str(), folder.first.size()) == 0)
                {
                    text.replace(index, folder.first.size(), folder.second);
                    index += folder.second.size();
                }
                else
                {
                    ++index;
                }
            }
        }
        return text;
    }

    // Writes a g_Fdump line to the log without a leading "path(line) : ", since line numbers
    // change with every edit of the source, and with the test's folders as placeholders.
    inline void __cdecl CaptureFdump(int flags, const char* format, ...)
    {
        if (FdumpLog() == nullptr)
        {
            return;
        }
        char text[8192];
        va_list args;
        va_start(args, format);
        std::vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        text[sizeof(text) - 1] = '\0';
        const char* body = text;
        const char* marker = std::strstr(text, ") : ");
        if (marker != nullptr)
        {
            body = marker + 4;
        }
        std::string line;
        for (const char* cursor = body; *cursor != 0; ++cursor)
        {
            if (*cursor == '\n' || *cursor == '\r')
            {
                line += "\\n";
            }
            else
            {
                line += *cursor;
            }
        }
        FdumpLog()->Line("fdump %x %s", flags, HideFolders(line).c_str());
    }

    // Loads dacom.dll from binFolder, routes g_Fdump to CaptureFdump and loads the libraries
    // named in libraries (from binFolder too). Returns the component manager, or null.
    inline abi::ICOManager* StartDacom(const std::string& binFolder,
                                       const std::vector<std::string>& libraries,
                                       std::string* error)
    {
        SetDllDirectoryA(binFolder.c_str());
        const std::string dacomPath = binFolder + "\\dacom.dll";
        HMODULE dacom = LoadLibraryA(dacomPath.c_str());
        if (dacom == nullptr)
        {
            *error = "cannot load " + dacomPath;
            return nullptr;
        }
        DacomAcquireFn acquire = reinterpret_cast<DacomAcquireFn>(GetProcAddress(dacom, "DACOM_Acquire"));
        FdumpFn* fdump = reinterpret_cast<FdumpFn*>(GetProcAddress(dacom, "g_Fdump"));
        if (acquire == nullptr || fdump == nullptr)
        {
            *error = "dacom.dll lacks DACOM_Acquire or g_Fdump";
            return nullptr;
        }
        abi::ICOManager* manager = acquire();
        if (manager == nullptr)
        {
            *error = "DACOM_Acquire returned null";
            return nullptr;
        }
        *fdump = &CaptureFdump;

        std::string ini = "[DACOM]\r\nIgnoreDACOMEnv = true\r\nDllPath = " + binFolder + "\r\n[Libraries]\r\n";
        for (const std::string& library : libraries)
        {
            ini += library + "\r\n";
        }
        manager->SetINIConfig(ini.c_str(), 2);
        return manager;
    }

    // The 0x34 descriptor of the FileSystem component for path, as the module builds it.
    inline void InitFileSystemDesc(abi::FileSystemDesc* desc, const char* path)
    {
        *desc = abi::FileSystemDesc{};
        desc->Size = 0x34;
        desc->InterfaceName = "FileSystem";
        desc->Path = path;
        desc->Access = GENERIC_READ;
        desc->ShareMode = FILE_SHARE_READ;
        desc->Creation = OPEN_EXISTING;
        desc->Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc->FindHandle = 0xffffffff;
    }
} // namespace deform_test
