// The lookup of the decomp's own texts in DecompResources.dll, with the built-in English texts as
// the fallback, and the message for a missing resource DLL of the original game
// (Decomp/DecompStrings.h).
//
// Decomp-only: no retail counterpart.

#include "Decomp/DecompStrings.h"

#include <windows.h>

#include <cwchar>
#include <map>
#include <string>
#include <vector>

namespace DecompStrings
{
    // Types and helpers local to this file.
    namespace
    {
        // The file name of the DLL in the folder of the program's exe file.
        const wchar_t MODULE_FILE_NAME[] = L"DecompResources.dll";
        // The printf conversion letters that end a placeholder.
        const wchar_t CONVERSION_LETTERS[] = L"cCdiouxXeEfgGaAnpsSZ";

        // DecompResources.dll, loaded as a data file; null when it is missing.
        HMODULE s_Module = nullptr;

        // The result of one lookup: the DLL's text when it is taken, else no text, and Get
        // returns the built-in one.
        struct CachedText
        {
            bool FromModule;
            std::wstring Value;
        };

        // Every text looked up so far, by id.
        std::map<unsigned int, CachedText> s_Texts;

        // The folder of the program's exe file with a trailing backslash; false when the path
        // does not fit.
        bool GetProgramFolder(std::wstring& folder)
        {
            wchar_t path[MAX_PATH];
            DWORD const length = GetModuleFileNameW(nullptr, path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH)
                return false;
            wchar_t const* const lastSlash = wcsrchr(path, L'\\');
            if (lastSlash == nullptr)
                return false;
            folder.assign(path, (size_t)(lastSlash + 1 - path));
            return true;
        }

        // The printf placeholders of a text in their order, each from its '%' to its conversion
        // letter with flags, width, precision and size; "%%" is no placeholder. A '%' without a
        // conversion letter after it reaches to the end of the text.
        std::vector<std::wstring> GetPlaceholders(wchar_t const* text)
        {
            std::vector<std::wstring> placeholders;
            wchar_t const* cursor = text;
            while (*cursor != L'\0')
            {
                if (*cursor != L'%')
                {
                    ++cursor;
                    continue;
                }
                if (cursor[1] == L'%')
                {
                    cursor += 2;
                    continue;
                }
                wchar_t const* end = cursor + 1;
                while (*end != L'\0' && wcschr(CONVERSION_LETTERS, *end) == nullptr)
                    ++end;
                if (*end != L'\0')
                    ++end;
                placeholders.emplace_back(cursor, end);
                cursor = end;
            }
            return placeholders;
        }

        // The DLL's entry for text when there is one with the placeholders of the English text.
        CachedText LookUp(Text const& text)
        {
            CachedText result = {false, std::wstring()};
            if (s_Module == nullptr)
                return result;

            // With no buffer size, LoadStringW gives a pointer to the text in the DLL, which is
            // not terminated, and its length.
            wchar_t const* resource = nullptr;
            int const length =
                LoadStringW(s_Module, text.ID, reinterpret_cast<LPWSTR>(&resource), 0);
            if (length <= 0 || resource == nullptr)
                return result;

            std::wstring moduleText(resource, (size_t)length);
            if (GetPlaceholders(moduleText.c_str()) != GetPlaceholders(text.English))
                return result;

            result.FromModule = true;
            result.Value.swap(moduleText);
            return result;
        }
    } // namespace

    // Loads the optional resource DLL beside the executable as data only.
    void LoadAtStart()
    {
        if (s_Module != nullptr)
            return;
        std::wstring path;
        if (!GetProgramFolder(path))
            return;
        path += MODULE_FILE_NAME;
        s_Module = LoadLibraryExW(path.c_str(), nullptr,
                                  LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    }

    // Caches missing translations too. A miss returns the English text supplied by the caller.
    wchar_t const* Get(Text const& text)
    {
        std::map<unsigned int, CachedText>::iterator found = s_Texts.find(text.ID);
        if (found == s_Texts.end())
            found = s_Texts.emplace(text.ID, LookUp(text)).first;
        if (!found->second.FromModule)
            return text.English;
        return found->second.Value.c_str();
    }

    // Shows an error for a missing file. An unknown program folder skips the check.
    bool RequireResourceDll(wchar_t const* fileName)
    {
        std::wstring folder;
        if (!GetProgramFolder(folder))
            return true;
        DWORD const attributes = GetFileAttributesW((folder + fileName).c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            return true;

        // The folder without its trailing backslash.
        std::wstring const folderName = folder.substr(0, folder.size() - 1);
        wchar_t message[0x800];
        _snwprintf(message, _countof(message) - 1, Get(RESOURCE_DLL_MISSING), fileName,
                   folderName.c_str());
        message[_countof(message) - 1] = L'\0';

        MessageBoxW(nullptr, message, L"Freelancer", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        return false;
    }
} // namespace DecompStrings
