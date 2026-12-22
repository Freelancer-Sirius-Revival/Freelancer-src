// [Developer] missions_cannot_fail of the freelancer.ini in the folder of the exe. Freelancer 1.1
// has no such key.

#include "ContentInternal.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"

#include <stdlib.h>
#include <windows.h>
#include <vector>

// Helpers local to this file.
namespace
{
    bool s_ContentDeveloperRead = false;
    bool s_ContentMissionsCannotFail = false;

    void ReadContentDeveloperSection()
    {
        char modulePath[MAX_PATH];
        if (GetModuleFileNameA(nullptr, modulePath, MAX_PATH) == 0)
            return;
        char drive[_MAX_DRIVE];
        char dir[_MAX_DIR];
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        char iniPath[MAX_PATH];
        _makepath(iniPath, drive, dir, "freelancer.ini", nullptr);

        // INIReader::Open could draw a frame of the loading screen, so the text is parsed from
        // memory.
        HANDLE const file = CreateFileA(iniPath, GENERIC_READ, FILE_SHARE_READ, nullptr,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
        DWORD const bytes = GetFileSize(file, nullptr);
        std::vector<char> text(bytes != INVALID_FILE_SIZE ? bytes : 0);
        DWORD bytesRead = 0;
        bool const read = !text.empty() &&
                           ReadFile(file, text.data(), bytes, &bytesRead, nullptr) != FALSE &&
                           bytesRead == bytes;
        CloseHandle(file);

        INIReader reader;
        bool const open = read && reader.OpenMemory(text.data(), bytes);
        if (!open)
            return;
        if (!reader.ReadHeader())
            return;
        do
        {
            if (!reader.IsHeader("Developer"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("missions_cannot_fail"))
                    s_ContentMissionsCannotFail = reader.GetValueBool(0);
            }
        } while (reader.ReadHeader());

        if (s_ContentMissionsCannotFail)
        {
            g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: missions_cannot_fail is on\n",
                  __FILE__, __LINE__);
        }
    }
} // namespace

bool ContentMissionsCannotFail()
{
    if (!s_ContentDeveloperRead)
    {
        s_ContentDeveloperRead = true;
        ReadContentDeveloperSection();
    }
    return s_ContentMissionsCannotFail;
}
