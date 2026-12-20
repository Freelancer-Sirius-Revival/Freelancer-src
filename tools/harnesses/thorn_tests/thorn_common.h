// Support code shared by thorn_replay.exe and thorn_numeric.exe: the log, exact number
// formatting, the floating-point state, DACOM start-up from a folder of binaries, and an
// in-memory file system for loading and saving scenes.

#pragma once

#include "thorn_abi.h"

#include <bcrypt.h>
#include <float.h>

#pragma comment(lib, "bcrypt.lib")

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace thorn_test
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
                BCryptDestroyHash(m_Hash);
            if (m_Algorithm != nullptr)
                BCryptCloseAlgorithmProvider(m_Algorithm, 0);
        }
        void Update(const char* data, size_t size)
        {
            BCryptHashData(m_Hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data)),
                           (ULONG)size, 0);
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

    // The test log: text lines, each ending with '\n'. Every byte goes into a SHA-256; the
    // lines go to a file only when one was opened, since the logs of all scenes together are
    // several gigabytes.
    class Log
    {
    public:
        bool Open(const char* path)
        {
            m_File = std::fopen(path, "wb");
            if (m_File == nullptr)
                return false;
            std::setvbuf(m_File, nullptr, _IOFBF, 1 << 20);
            return true;
        }

        // Writes every line to the file at once, so that the file shows the last line before a
        // crash. Slow; for finding a crash only.
        void SetWriteThrough(bool value) { m_WriteThrough = value; }

        void Close()
        {
            FlushBuffer();
            if (m_File != nullptr)
            {
                std::fclose(m_File);
                m_File = nullptr;
            }
        }

        void Line(const char* format, ...)
        {
            if (m_Used + LINE_LIMIT > sizeof(m_Buffer))
                FlushBuffer();
            va_list args;
            va_start(args, format);
            int length = std::vsnprintf(m_Buffer + m_Used, LINE_LIMIT - 1, format, args);
            va_end(args);
            if (length < 0)
                length = 0;
            if (length > (int)LINE_LIMIT - 2)
            {
                // A longer line goes through a heap buffer of its own size.
                FlushBuffer();
                va_start(args, format);
                std::vector<char> large((size_t)length + 2);
                std::vsnprintf(large.data(), large.size(), format, args);
                va_end(args);
                large[(size_t)length] = '\n';
                Emit(large.data(), (size_t)length + 1);
            }
            else
            {
                m_Buffer[m_Used + (size_t)length] = '\n';
                m_Used += (size_t)length + 1;
            }
            ++m_Lines;
            if (m_WriteThrough)
            {
                FlushBuffer();
                if (m_File != nullptr)
                    std::fflush(m_File);
            }
        }

        std::string Digest()
        {
            FlushBuffer();
            return m_Hash.HexDigest();
        }

        unsigned long long LineCount() const { return m_Lines; }
        unsigned long long ByteCount() const { return m_Bytes + m_Used; }

    private:
        static const size_t LINE_LIMIT = 8192;

        void FlushBuffer()
        {
            Emit(m_Buffer, m_Used);
            m_Used = 0;
        }

        void Emit(const char* data, size_t size)
        {
            if (size == 0)
                return;
            m_Hash.Update(data, size);
            m_Bytes += size;
            if (m_File != nullptr)
                std::fwrite(data, 1, size, m_File);
        }

        FILE* m_File = nullptr;
        bool m_WriteThrough = false;
        Sha256 m_Hash;
        char m_Buffer[1 << 18];
        size_t m_Used = 0;
        unsigned long long m_Lines = 0;
        unsigned long long m_Bytes = 0;
    };

    // ------------------------------------------------------------------------------------
    // Exact number text
    // ------------------------------------------------------------------------------------

    inline unsigned int FloatBits(float value)
    {
        unsigned int bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    // A float as text that names its exact bits: finite values with 9 significant digits
    // (enough to give every float back), -0 as "-0", everything else (infinities, NaNs) as
    // "#" and the hex bits. The conversion to double is exact.
    inline void AppendFloat(std::string& out, float value)
    {
        const unsigned int bits = FloatBits(value);
        const unsigned int exponent = (bits >> 23) & 0xff;
        char text[48];
        if (exponent == 0xff)
            std::snprintf(text, sizeof(text), "#%08x", bits);
        else if (bits == 0x80000000u)
            std::snprintf(text, sizeof(text), "-0");
        else
            std::snprintf(text, sizeof(text), "%.9g", (double)value);
        out += text;
    }

    inline std::string FloatText(float value)
    {
        std::string out;
        AppendFloat(out, value);
        return out;
    }

    inline std::string FloatsText(const float* values, int count)
    {
        std::string out = "(";
        for (int index = 0; index < count; ++index)
        {
            if (index != 0)
                out += ',';
            AppendFloat(out, values[index]);
        }
        out += ')';
        return out;
    }

    inline std::string VectorText(const abi::Vector* value)
    {
        return value != nullptr ? FloatsText(&value->x, 3) : std::string("null");
    }

    inline std::string MatrixText(const abi::Matrix* value)
    {
        return value != nullptr ? FloatsText(&value->e[0][0], 9) : std::string("null");
    }

    inline std::string TransformText(const abi::Transform* value)
    {
        return value != nullptr ? FloatsText(&value->rotation.e[0][0], 12) : std::string("null");
    }

    inline std::string IntsText(const int* values, int count)
    {
        std::string out = "(";
        char text[16];
        for (int index = 0; index < count; ++index)
        {
            std::snprintf(text, sizeof(text), index == 0 ? "%d" : ",%d", values[index]);
            out += text;
        }
        out += ')';
        return out;
    }

    // A C string with the characters outside printable ASCII escaped; null as null.
    inline std::string QuotedText(const char* value)
    {
        if (value == nullptr)
            return "null";
        std::string out = "\"";
        for (const unsigned char* cursor = reinterpret_cast<const unsigned char*>(value);
             *cursor != 0; ++cursor)
        {
            if (*cursor == '"' || *cursor == '\\')
            {
                out += '\\';
                out += (char)*cursor;
            }
            else if (*cursor < 0x20 || *cursor >= 0x7f)
            {
                char text[8];
                std::snprintf(text, sizeof(text), "\\x%02x", *cursor);
                out += text;
            }
            else
            {
                out += (char)*cursor;
            }
        }
        out += '"';
        return out;
    }

    // ------------------------------------------------------------------------------------
    // Floating-point state
    // ------------------------------------------------------------------------------------

    // The x87 states the tests run in. CLIENT is the state of the game client: 24-bit
    // precision, round to nearest, all exceptions masked.
    enum FpuMode
    {
        FPU_CLIENT,
        FPU_DOUBLE,
    };

    inline const char* FpuModeName(FpuMode mode)
    {
        return mode == FPU_CLIENT ? "pc24" : "pc53";
    }

    inline void SetFpuMode(FpuMode mode)
    {
        unsigned int state = 0;
        const unsigned int precision = mode == FPU_CLIENT ? _PC_24 : _PC_53;
        _controlfp_s(&state, precision | _RC_NEAR | _MCW_EM, _MCW_PC | _MCW_RC | _MCW_EM);
        _clearfp();
    }

    // The x87 control word as _controlfp reports it.
    inline unsigned int FpuControl()
    {
        unsigned int state = 0;
        _controlfp_s(&state, 0, 0);
        return state & (_MCW_PC | _MCW_RC | _MCW_EM);
    }

    // ------------------------------------------------------------------------------------
    // DACOM start-up
    // ------------------------------------------------------------------------------------

    typedef abi::ICOManager*(__cdecl* DacomAcquireFn)();
    typedef void(__cdecl* FdumpFn)(int flags, const char* format, ...);

    // Lines the DLLs write through dacom's g_Fdump, kept until the test logs them. The text
    // drops a leading "path(line) : " that names a source line, since line numbers change with
    // every edit of the source.
    inline std::vector<std::string>& FdumpLines()
    {
        static std::vector<std::string> lines;
        return lines;
    }

    inline bool& FdumpCapture()
    {
        static bool capture = false;
        return capture;
    }

    inline void __cdecl CaptureFdump(int flags, const char* format, ...)
    {
        if (!FdumpCapture())
            return;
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
            const char* open = marker;
            while (open > text && *open != '(')
                --open;
            bool digits = open < marker;
            for (const char* cursor = open + 1; cursor < marker; ++cursor)
                digits = digits && *cursor >= '0' && *cursor <= '9';
            if (digits)
                body = marker + 4;
        }
        std::string line = "fdump ";
        char flagText[16];
        std::snprintf(flagText, sizeof(flagText), "%x ", flags);
        line += flagText;
        for (const char* cursor = body; *cursor != 0; ++cursor)
        {
            if (*cursor == '\n' || *cursor == '\r')
                line += "\\n";
            else
                line += *cursor;
        }
        FdumpLines().push_back(line);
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
        DacomAcquireFn acquire =
            reinterpret_cast<DacomAcquireFn>(GetProcAddress(dacom, "DACOM_Acquire"));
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

        std::string ini = "[DACOM]\r\nIgnoreDACOMEnv = true\r\nDllPath = " + binFolder +
                          "\r\n[Libraries]\r\n";
        for (const std::string& library : libraries)
            ini += library + "\r\n";
        manager->SetINIConfig(ini.c_str(), 2);
        return manager;
    }

    // ------------------------------------------------------------------------------------
    // In-memory file system
    // ------------------------------------------------------------------------------------

    // A file system over one memory buffer. Thorn's loader calls GetSize, Read and
    // GetFileSysPath; its saver calls Write. Every other method logs the call through
    // m_Unexpected and fails.
    class MemoryFileSystem final : public abi::IFileSystem
    {
    public:
        MemoryFileSystem(const std::string& name, const std::string& content)
            : m_Name(name), m_Content(content)
        {
        }

        const std::string& Content() const { return m_Content; }
        const std::vector<std::string>& Unexpected() const { return m_Unexpected; }
        int WriteCalls() const { return m_WriteCalls; }

        abi::Genresult __stdcall QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(iid, abi::IID_IFileSystem) == 0)
            {
                *out = static_cast<abi::IFileSystem*>(this);
                AddRef();
                return abi::GR_OK;
            }
            *out = nullptr;
            return abi::GR_INTERFACE_UNSUPPORTED;
        }
        unsigned long __stdcall AddRef() override { return ++m_References; }
        unsigned long __stdcall Release() override { return --m_References; }
        abi::Genresult __stdcall CreateInstance(abi::ComponentDesc*, void** instance) override
        {
            *instance = nullptr;
            return Fail("CreateInstance");
        }
        int __stdcall CloseFile(unsigned long) override { return Fail("CloseFile"); }
        int __stdcall Read(unsigned long handle, void* buffer, unsigned long size,
                           unsigned long* bytesRead, const OVERLAPPED*) override
        {
            if (handle != 0)
                return Fail("Read(handle)");
            unsigned long available = (unsigned long)m_Content.size() - m_ReadPosition;
            unsigned long count = size < available ? size : available;
            std::memcpy(buffer, m_Content.data() + m_ReadPosition, count);
            m_ReadPosition += count;
            if (bytesRead != nullptr)
                *bytesRead = count;
            return 1;
        }
        int __stdcall Write(unsigned long handle, const void* buffer, unsigned long size,
                            unsigned long* bytesWritten, const void*) override
        {
            if (handle != 0)
                return Fail("Write(handle)");
            ++m_WriteCalls;
            m_Content.append(static_cast<const char*>(buffer), size);
            if (bytesWritten != nullptr)
                *bytesWritten = size;
            return 1;
        }
        int __stdcall GetOverlappedResult(unsigned long, unsigned long, unsigned long,
                                          unsigned long) override
        {
            return Fail("GetOverlappedResult");
        }
        int __stdcall SeekFile(unsigned long, unsigned long, unsigned long*, unsigned long) override
        {
            return Fail("SeekFile");
        }
        int __stdcall SetEndOfFile(unsigned long) override { return Fail("SetEndOfFile"); }
        unsigned long __stdcall GetSize(unsigned long handle, unsigned long* highOut) override
        {
            if (handle != 0)
                return (unsigned long)Fail("GetSize(handle)");
            if (highOut != nullptr)
                *highOut = 0;
            return (unsigned long)m_Content.size();
        }
        int __stdcall LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                                     unsigned long) override
        {
            return Fail("LockFileRegion");
        }
        int __stdcall UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                                       unsigned long) override
        {
            return Fail("UnlockFileRegion");
        }
        int __stdcall GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) override
        {
            return Fail("GetFileTimes");
        }
        int __stdcall SetFileTimes(unsigned long, unsigned long, unsigned long,
                                   unsigned long) override
        {
            return Fail("SetFileTimes");
        }
        int __stdcall CreateMapping(unsigned long, unsigned long, unsigned long, unsigned long,
                                    unsigned long, unsigned long) override
        {
            return Fail("CreateMapping");
        }
        void* __stdcall MapFileView(unsigned long, unsigned long, unsigned long, unsigned long,
                                    unsigned long) override
        {
            Fail("MapFileView");
            return nullptr;
        }
        int __stdcall UnmapFileView(const void*) override { return Fail("UnmapFileView"); }
        int __stdcall FindFirst(const char*, WIN32_FIND_DATAA*) override { return Fail("FindFirst"); }
        int __stdcall FindNext(unsigned long, WIN32_FIND_DATAA*) override { return Fail("FindNext"); }
        int __stdcall FindClose(unsigned long) override { return Fail("FindClose"); }
        int __stdcall CreateNode(const char*, unsigned long) override { return Fail("CreateNode"); }
        int __stdcall RemoveNode(unsigned long) override { return Fail("RemoveNode"); }
        int __stdcall GetCurrentPath(unsigned long, char*) override { return Fail("GetCurrentPath"); }
        int __stdcall OpenNode(const char*) override { return Fail("OpenNode"); }
        int __stdcall RemoveFile(unsigned long) override { return Fail("RemoveFile"); }
        int __stdcall CopyFileTo(unsigned long, unsigned long, unsigned long) override
        {
            return Fail("CopyFileTo");
        }
        int __stdcall MoveFileTo(unsigned long, unsigned long) override { return Fail("MoveFileTo"); }
        int __stdcall GetPathAttributes(const char*) override { return Fail("GetPathAttributes"); }
        int __stdcall SetPathAttributes(unsigned long, unsigned long) override
        {
            return Fail("SetPathAttributes");
        }
        int __stdcall GetFileSystemError() override { return Fail("GetFileSystemError"); }
        int __stdcall OpenByDesc(void*) override { return Fail("OpenByDesc"); }
        int __stdcall GetFilePosition(unsigned long, unsigned long*) override
        {
            return Fail("GetFilePosition");
        }
        void __stdcall GetFileSysPath(char* out, unsigned long maxChars) override
        {
            if (maxChars == 0)
                return;
            std::strncpy(out, m_Name.c_str(), maxChars - 1);
            out[maxChars - 1] = '\0';
        }
        int __stdcall GetAccessFlags() override { return Fail("GetAccessFlags"); }
        int __stdcall GetParentFileSystem(abi::IFileSystem** out) override
        {
            *out = nullptr;
            return Fail("GetParentFileSystem");
        }
        int __stdcall FailOperation90(unsigned long, unsigned long) override
        {
            return Fail("FailOperation90");
        }
        int __stdcall FailOperation94(unsigned long, unsigned long) override
        {
            return Fail("FailOperation94");
        }
        int __stdcall FailOperation98(unsigned long, unsigned long, unsigned long, unsigned long,
                                      unsigned long) override
        {
            return Fail("FailOperation98");
        }
        int __stdcall FailOperation9C(unsigned long, unsigned long, unsigned long, unsigned long,
                                      unsigned long) override
        {
            return Fail("FailOperation9C");
        }
        int __stdcall InvokeLockedCallback(unsigned long, unsigned long, unsigned long) override
        {
            return Fail("InvokeLockedCallback");
        }
        int __stdcall ResolvePath(char*, const char*, unsigned long) override
        {
            return Fail("ResolvePath");
        }

    private:
        int Fail(const char* method)
        {
            m_Unexpected.push_back(method);
            return -1;
        }

        std::string m_Name;
        std::string m_Content;
        unsigned long m_ReadPosition = 0;
        unsigned long m_References = 1;
        int m_WriteCalls = 0;
        std::vector<std::string> m_Unexpected;
    };

    // Reads a whole file; false when it cannot be opened.
    inline bool ReadWholeFile(const std::string& path, std::string* content)
    {
        FILE* file = std::fopen(path.c_str(), "rb");
        if (file == nullptr)
            return false;
        char buffer[65536];
        size_t count;
        while ((count = std::fread(buffer, 1, sizeof(buffer), file)) != 0)
            content->append(buffer, count);
        std::fclose(file);
        return true;
    }

    // Creates a component by its DACOM name (an AggregatedComponentDesc without an outer
    // object, as Thorn itself creates curves and paths).
    inline abi::IDAComponent* CreateComponent(abi::ICOManager* manager, const char* name)
    {
        abi::AggregatedComponentDesc desc = {};
        desc.Size = sizeof(abi::AggregatedComponentDesc);
        desc.InterfaceName = name;
        void* instance = nullptr;
        if (manager->CreateInstance(&desc, &instance) != abi::GR_OK)
            return nullptr;
        return static_cast<abi::IDAComponent*>(instance);
    }

    // Numbers pointers by their first appearance, so that a log names objects without their
    // addresses. Each kind ("curve", "path", "key") counts on its own.
    class PointerNames
    {
    public:
        // The name of pointer; *isNew is set when the pointer is seen for the first time.
        std::string Name(const char* kind, const void* pointer, bool* isNew = nullptr)
        {
            if (isNew != nullptr)
                *isNew = false;
            if (pointer == nullptr)
                return "null";
            std::map<const void*, int>& names = m_Names[kind];
            std::map<const void*, int>::iterator found = names.find(pointer);
            int number;
            if (found == names.end())
            {
                number = (int)names.size() + 1;
                names[pointer] = number;
                if (isNew != nullptr)
                    *isNew = true;
            }
            else
            {
                number = found->second;
            }
            char text[64];
            std::snprintf(text, sizeof(text), "%s#%d", kind, number);
            return text;
        }

    private:
        std::map<std::string, std::map<const void*, int>> m_Names;
    };
} // namespace thorn_test
