// Strings, random points, paths of the file system, the events of the single player threads and the
// projection of spheres to the screen. See CmnMisc.h.
//
// Retail: Common.dll, Common\CmnMisc.cpp.

#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "X86Math/X86Math.h"
#include "Common/Reputation.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Math/X87Trig.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <direct.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include "Common/Csys.h"
#include "Common/Universe.h"
#include "Common/FLIDMaker.h"
#include "Common/RichText.h"
#include "Common/StateMachine.h"
#include "Common/Constants.h"

// Constants local to this file.
namespace
{
    constexpr unsigned long OPTION_NOT_FOUND = 0xffffffff;
} // namespace

// Retail: 0x06303840
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, const OptionSpec* const options, int count)
{
    const char* token = strtok(string, ",;/ ");
    if (token != nullptr && count > 0)
    {
        for (int i = 0; i < count; ++i)
        {
            if (CallDacomStricmp(string, options[i].Name) == 0)
            {
                return options[i].Value;
            }
        }
    }
    return OPTION_NOT_FOUND;
}

// Retail: 0x06334400
const char* __cdecl MallocStrcpy(char** dest, const char* src)
{
    if (src != nullptr)
    {
        *dest = _strdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// Retail: 0x06334430
void __cdecl MallocStrfree(char** str)
{
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// Retail: 0x06334450
const wchar_t* __cdecl MallocWstrcpy(wchar_t** dest, const wchar_t* src)
{
    if (src != nullptr)
    {
        *dest = _wcsdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// Retail: 0x06334430
void __cdecl MallocWstrfree(wchar_t** str)
{
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// Helpers local to this file.
namespace
{
    // Manual reset, signalled at start and never closed.
    HANDLE s_RunPermissionClientEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerClientCanRunEvent");
    HANDLE s_RunPermissionServerEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerServerCanRunEvent");

    const unsigned long CLIENT_RUN_TIMEOUT_MS = 5000;
    const unsigned long SERVER_RUN_TIMEOUT_MS = 500;
} // namespace

// Retail: 0x0631d9b0
void __cdecl WaitForClientRunPermission()
{
    ResetEvent(s_RunPermissionServerEvent);
    if (WaitForSingleObject(s_RunPermissionClientEvent, CLIENT_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(s_RunPermissionClientEvent);
}

// Retail: 0x0631d9f0
void __cdecl WaitForServerRunPermission()
{
    ResetEvent(s_RunPermissionClientEvent);
    if (WaitForSingleObject(s_RunPermissionServerEvent, SERVER_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(s_RunPermissionServerEvent);
}

// Retail: 0x0631da30
void __cdecl GiveClientRunPermission()
{
    SetEvent(s_RunPermissionClientEvent);
}

// Retail: 0x0631da40
void __cdecl GiveServerRunPermission()
{
    SetEvent(s_RunPermissionServerEvent);
}

// WM_QUIT is taken from the queue and not posted again.
// Retail: 0x062fd4c0
unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout)
{
    for (;;)
    {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE) != 0)
        {
            if (msg.message == WM_QUIT)
                return WAIT_TIMEOUT;
            DispatchMessageA(&msg);
        }

        // Not QS_ALLINPUT, which since Windows Vista also contains QS_RAWINPUT.
        const unsigned long RETAIL_WAKE_MASK = 0xff;
        const DWORD result =
            MsgWaitForMultipleObjects(1, &handle, FALSE, timeout, RETAIL_WAKE_MASK);
        if (result != 1)
            return result;
    }
}

// Helpers local to this file.
namespace
{
    bool IsGUIDHexDigit(char ch)
    {
        if (ch >= '0' && ch <= '9')
            return true;
        if (ch >= 'a' && ch <= 'f')
            return true;
        return ch >= 'A' && ch <= 'F';
    }

    const char* SkipGUIDField(const char* cursor)
    {
        while (*cursor != '\0' && IsGUIDHexDigit(*cursor))
            cursor += 1;
        return cursor;
    }

    unsigned long ReadGUIDByte(const char* pair)
    {
        char buf[3];
        buf[0] = pair[0];
        buf[1] = pair[1];
        buf[2] = '\0';
        return strtoul(buf, nullptr, 16);
    }

    const char NULL_GUID_TEXT[] = "{00000000-0000-0000-0000-000000000000}";
} // namespace

// Variables local to this file.
namespace
{
    wchar_t s_FileTimeText[0x100];
} // namespace

// Retail: 0x06303360
const wchar_t* __cdecl FiletimeToWstring(const _FILETIME& time)
{
    if (time.dwHighDateTime == 0 && time.dwLowDateTime == 0)
    {
        wcscpy(s_FileTimeText, L"");
        return s_FileTimeText;
    }

    SYSTEMTIME local;
    FileTimeToSystemTime(&time, &local);

    char timeText[0x40];
    GetTimeFormatA(LOCALE_USER_DEFAULT, TIME_NOSECONDS | TIME_NOTIMEMARKER | TIME_FORCE24HOURFORMAT,
                   &local, nullptr, timeText, sizeof(timeText));
    char dateText[0x40];
    GetDateFormatA(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, dateText,
                   sizeof(dateText));

    wchar_t wideTime[0x40];
    mbstowcs(wideTime, timeText, _countof(wideTime));
    wchar_t wideDate[0x40];
    mbstowcs(wideDate, dateText, _countof(wideDate));

    wcscpy(s_FileTimeText, wideDate);
    wcscat(s_FileTimeText, L" ");
    wcscat(s_FileTimeText, wideTime);
    return s_FileTimeText;
}

// Retail: 0x063032b0
void __cdecl HexToWide(const char* src, wchar_t* dst)
{
    bool allHex = true;
    for (const char* scan = src; *scan != '\0'; ++scan)
    {
        if (isxdigit((unsigned char)*scan) == 0)
        {
            allHex = false;
            break;
        }
    }

    if (!allHex)
    {
        const size_t needed = mbstowcs(nullptr, src, 0);
        mbstowcs(dst, src, needed + 1);
        return;
    }

    const char* cursor = src;
    wchar_t* out = dst;
    unsigned int value = 0;
    int read = sscanf(cursor, "%04x", &value);
    while (read != 0 && read != -1)
    {
        *out = (wchar_t)value;
        cursor += 4;
        out += 1;
        value = 0;
        read = sscanf(cursor, "%04x", &value);
    }
    *out = 0;
}

// Retail: 0x06303260
void __cdecl WideToHex(const wchar_t* src, char* dst)
{
    const wchar_t* cursor = src;
    char* out = dst;
    while (*cursor != 0)
    {
        sprintf(out, "%04x", (unsigned int)*cursor);
        cursor += 1;
        out += 4;
    }
    *out = '\0';
}

// Only a text that starts with the brace counts as the GUID of zeros.
// Retail: 0x0631b980
_GUID* __cdecl ParseGUID(const char* text, _GUID* out)
{
    const char* cursor = text;
    while (*cursor != '\0' && *cursor != '{')
        cursor += 1;

    if (strncmp(text, NULL_GUID_TEXT, strlen(NULL_GUID_TEXT)) == 0)
    {
        out->Data1 = 0;
        out->Data2 = 0;
        out->Data3 = 0;
        memset(out->Data4, 0, sizeof(out->Data4));
        return nullptr;
    }

    cursor += 1;

    const char* field = cursor;
    cursor = SkipGUIDField(cursor);
    const unsigned long data1 = strtoul(field, nullptr, 16);
    cursor += 1;

    field = cursor;
    cursor = SkipGUIDField(cursor);
    const unsigned long data2 = strtoul(field, nullptr, 16);
    cursor += 1;

    field = cursor;
    cursor = SkipGUIDField(cursor);
    const unsigned long data3 = strtoul(field, nullptr, 16);
    cursor += 1;

    // The fourth group has two bytes.
    unsigned char data4[8];
    data4[0] = (unsigned char)ReadGUIDByte(cursor);
    cursor += 2;
    data4[1] = (unsigned char)ReadGUIDByte(cursor);
    cursor += 3;

    int index = 0;
    for (; index < 6; ++index)
    {
        data4[2 + index] = (unsigned char)ReadGUIDByte(cursor);
        cursor += 2;
    }

    out->Data1 = data1;
    out->Data2 = (unsigned short)data2;
    out->Data3 = (unsigned short)data3;
    memcpy(out->Data4, data4, sizeof(data4));

    static const _GUID NULL_GUID = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
    if (memcmp(out, &NULL_GUID, sizeof(_GUID)) == 0)
        return nullptr;
    return out;
}

double g_DaysPerSecond = 1.0 / 60.0;         // a day has 60 seconds of real time

bool g_PlayerTrailAvailable = false;

// ReadConstants can replace the first three.
IDString g_DeathCommFuse = { CreateID("death_comm") };
IDString g_FireFailedSound = { CreateID("fire_dry") };
IDString g_SndCargoJettisoned = { CreateID("cargo_jettison") };
IDString g_SpaceflightLocationID = { CreateID("Spaceflight") };

const unsigned short SUBOBJ_ID_NONE = 0;
const unsigned short SUBOBJ_ID_ROOT = 1;
const unsigned short SUBOBJ_ID_POWER = 2;

// The ids are drawn in this order: SMM_CHANGE_STATE is 1 and SMM_TIMEOUT is 2.
const unsigned SMM_CHANGE_STATE = CStateMachineMessage::GenerateUniqueMessageType();
const unsigned SMM_TIMEOUT = CStateMachineMessage::GenerateUniqueMessageType();

namespace
{
const float RAND_UNIT_SCALE = 3.0517578125e-05f;      // 1/32768
const double RAND_TWO_PI = TWO_PI_FLOAT;
const double RAND_ONE_THIRD = 0.3333333333333333;
const float RAND_ZERO = 0.0f;
const float RAND_HALF = 0.5f;
const float RAND_ONE = 1.0f;
const double RAND_ALIGNED_DOT = 0.998;
const int RAND_HALF_RANGE = RAND_MAX / 2;

double RandUnit()
{
    return (double)(rand()) * (double)RAND_UNIT_SCALE;
}
} // namespace

// Retail: 0x06303450
Vector __cdecl RandomVector(float radius)
{
    const float x = (float)(rand() - RAND_HALF_RANGE);
    const float y = (float)(rand() - RAND_HALF_RANGE);
    const double z = (double)(rand() - RAND_HALF_RANGE);
    const double scale = (double)radius / sqrt(z * z + (double)y * y + (double)x * x);

    Vector result;
    result.x = (float)((double)x * scale);
    result.y = (float)((double)y * scale);
    result.z = (float)(scale * z);
    return result;
}

// Retail: 0x0631da50
Vector __cdecl RandomOnUnitSphere()
{
    const float u1 = (float)(RandUnit());
    const float u2 = (float)(RandUnit());

    const double cosRaw = (double)u1 + (double)u1 - 1.0;
    float cosTheta = (float)cosRaw;
    if (cosRaw < -1.0)
        cosTheta = -1.0f;
    if (cosTheta > 1.0f)
        cosTheta = 1.0f;

    const double theta = acos((double)cosTheta);
    const double phi = (double)u2 * RAND_TWO_PI;
    const double sinTheta = X87Sin(theta);

    Vector result;
    result.x = (float)(X87Sin(phi) * sinTheta);
    result.y = X87CosF(theta);
    result.z = (float)(X87Cos(phi) * sinTheta);
    return result;
}

// Retail: 0x0631db20
Vector __cdecl RandomInsideSphere(float radius)
{
    const float scaled = (float)(pow(RandUnit(), RAND_ONE_THIRD) * radius);

    const double cosRaw = RandUnit() * 2.0 - 1.0;
    const float cosTheta = (float)cosRaw;
    const float sinScaled = (float)(X87Sin(acos(cosRaw)) * scaled);

    const double phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * sinScaled);
    result.y = (float)((double)cosTheta * scaled);
    result.z = (float)(X87Cos(phi) * sinScaled);
    return result;
}

// Retail: 0x0631dd30
Vector __cdecl RandomInsideBox(float x, float y, float z)
{
    const float resultX = (float)((double)(rand()) * x * RAND_UNIT_SCALE);
    const float resultY = (float)((double)(rand()) * y * RAND_UNIT_SCALE);
    const float resultZ = (float)((double)(rand()) * z * RAND_UNIT_SCALE);

    Vector result;
    result.x = resultX;
    result.y = resultY;
    result.z = resultZ;
    return result;
}

// Retail: 0x0631dbd0
Vector __cdecl RandomInsideCylinder(float radius, float halfHeight)
{
    const float scaled = (float)(sqrt(RandUnit()) * radius);
    const float negHalfHeight = -halfHeight;
    const double t = RandUnit();
    const double phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)halfHeight - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// Retail: 0x0631ddb0
Vector __cdecl RandomInsideEllipsoid(float a, float b, float c)
{
    const float scaledA = (float)(pow(RandUnit(), RAND_ONE_THIRD) * a);
    const float scaledB = (float)(pow(RandUnit(), RAND_ONE_THIRD) * b);
    const float scaledC = (float)(pow(RandUnit(), RAND_ONE_THIRD) * c);

    const double cosRaw = RandUnit() * 2.0 - 1.0;
    const float cosTheta = (float)cosRaw;
    const float sinTheta = X87SinF(acos(cosRaw));

    const double phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * ((double)sinTheta * scaledA));
    result.y = (float)((double)cosTheta * scaledB);
    result.z = (float)(X87Cos(phi) * ((double)sinTheta * scaledC));
    return result;
}

// Retail: 0x0631dc80
Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight)
{
    const float scaled = (float)(sqrt(RandUnit()) * ((double)outer - inner) + inner);
    const float negHalfHeight = -halfHeight;
    const double t = RandUnit();
    const double phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)halfHeight - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// A direction whose part along dir is between -sin(angle) and 1. A dir of +z gives NaN.
// Retail: 0x0631deb0
Vector __cdecl RandomSphereConstrained(const Vector& dir, float angle)
{
    const double zeroZ = (double)dir.z * RAND_ZERO;
    const float axisX = (float)((double)dir.y - zeroZ);
    const float axisY = (float)(zeroZ - dir.x);
    const float zeroX = (float)((double)dir.x * RAND_ZERO);
    const float zeroY = (float)((double)dir.y * RAND_ZERO);
    const float axisZ = (float)((double)zeroX - zeroY);

    const double halfAngle = acos((double)zeroY + zeroX + dir.z) * RAND_HALF;
    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    const float axisScale = (float)(X87Sin(halfAngle) /
        sqrt((double)axisZ * axisZ + (double)axisY * axisY +
             (double)axisX * axisX));
    rotation.x = axisScale * axisX;
    rotation.y = axisScale * axisY;
    rotation.z = axisScale * axisZ;

    const float negSinAngle = -X87SinF((double)angle);
    const float height = (float)(RandUnit() * ((double)RAND_ONE - negSinAngle) + negSinAngle);
    const float phi = (float)(RandUnit() * RAND_TWO_PI);
    const double ring = X87Cos(asin((double)height));

    Vector point;
    point.x = (float)(X87Cos((double)phi) * ring);
    point.y = (float)(X87Sin((double)phi) * ring);
    point.z = height;

    const Matrix frame = QuaternionToMatrix(rotation);
    const Vector rotated = InverseRotateVector(frame, point);

    Vector result = rotated;
    return result;
}

// A direction with an angle between minAngle and maxAngle to dir. For a dir close to +z (dot
// product above 0.998) the turn to dir is left out.
// Retail: 0x0631e050
Vector __cdecl RandomSphereConstrainedRange(const Vector& dir, float minAngle, float maxAngle)
{
    const double angleValue = RandUnit() * ((double)maxAngle - minAngle) + minAngle;
    Vector cone;
    cone.x = X87SinF(angleValue);
    cone.y = 0.0f;
    cone.z = X87CosF(angleValue);

    const double phiRaw = RandUnit() * RAND_TWO_PI;
    const float phiStored = (float)phiRaw;
    const float cosPhi = X87CosF(phiRaw);
    const float sinPhi = X87SinF((double)phiStored);
    Matrix spin;
    spin.e[0][0] = cosPhi;
    spin.e[0][1] = -sinPhi;
    spin.e[0][2] = 0.0f;
    spin.e[1][0] = sinPhi;
    spin.e[1][1] = cosPhi;
    spin.e[1][2] = 0.0f;
    spin.e[2][0] = 0.0f;
    spin.e[2][1] = 0.0f;
    spin.e[2][2] = 1.0f;

    const Vector spun = RotateVector(spin, cone);

    const double zeroY = (double)dir.y * RAND_ZERO;
    const double zeroX = (double)dir.x * RAND_ZERO;
    const double dot = zeroX + zeroY + dir.z;
    const float dotStored = (float)dot;

    Vector result;
    // Also true for NaN, from a dir that was normalised from a zero vector.
    if (!(dot < RAND_ALIGNED_DOT))
    {
        result = spun;
        return result;
    }

    const double zeroZ = (double)dir.z * RAND_ZERO;
    const float axisX = (float)((double)dir.y - zeroZ);
    const float axisY = (float)(zeroZ - dir.x);
    const float axisZ = (float)(zeroX - zeroY);

    const double halfAngle = acos((double)dotStored) * RAND_HALF;
    const double axisScale = X87Sin(halfAngle) /
        sqrt((double)axisZ * axisZ + (double)axisY * axisY +
             (double)axisX * axisX);

    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    rotation.x = (float)((double)axisX * axisScale);
    rotation.y = (float)((double)axisY * axisScale);
    rotation.z = (float)((double)axisZ * axisScale);

    const Matrix frame = QuaternionToMatrix(rotation);
    const Vector rotated = InverseRotateVector(frame, spun);

    result = rotated;
    return result;
}

// Retail: 0x063047d0
char* __cdecl SafeStrcpy(char* dest, int size, const char* src)
{
    char* const result = strncpy(dest, src, (size_t)size);
    dest[size - 1] = '\0';
    return result;
}

// Returns null when dest is full.
// Retail: 0x06304800
char* __cdecl SafeStrcat(char* dest, int size, const char* src)
{
    const int length = (int)strlen(dest);
    if (length >= size)
        return nullptr;

    char* const result = strncat(dest, src, (size_t)(size - length));
    dest[size - 1] = '\0';
    return result;
}

// Retail: 0x06304840
wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, const wchar_t* src)
{
    const unsigned int count = (unsigned int)size / sizeof(wchar_t);
    wchar_t* const result = wcsncpy(dest, src, count);
    dest[(int)count - 1] = 0;
    return result;
}

// Retail: 0x06334480
bool __cdecl Strequal(const char* a, const char* b)
{
    if (a == nullptr || b == nullptr)
        return a == b;
    return strcmp(a, b) == 0;
}

// '/' becomes '\\'.
// Retail: 0x06304410
void __cdecl BuildDirectory(const char* path)
{
    char buffer[MAX_PATH];
    strncpy(buffer, path, MAX_PATH);
    buffer[MAX_PATH - 1] = '\0';

    char* slash = strchr(buffer, '/');
    while (slash != nullptr)
    {
        *slash = '\\';
        slash = strchr(buffer, '/');
    }

    if (buffer[0] == '\0')
        return;

    char* cursor = buffer;
    for (;;)
    {
        char* const separator = strchr(cursor, '\\');
        if (separator != nullptr)
            *separator = '\0';
        if (buffer[0] != '\0' && _access(buffer, ACCESS_EXISTS) != 0)
            _mkdir(buffer);
        if (separator == nullptr)
            return;
        cursor = separator + 1;
        *separator = '\\';
        if (*cursor == '\0')
            return;
    }
}

// Does nothing with the text.
// Retail: 0x06302dc0
void __cdecl DebugPrint(const char* format, ...)
{
    if (format == nullptr)
        return;

    char buffer[0x100];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
}

// Helpers local to this file.
namespace
{
    const unsigned long PATH_CHARS = MAX_PATH;

    char s_FullFilename[PATH_CHARS];

    bool s_IsMPServer = false;

    char s_ScreenshotFolder[0x20] = "FreelancerShots";
    // [Paths] user_folder and documents_folder.
    char s_UserFolder[0x40] = "Freelancer";
    char s_DocumentsFolder[0x40] = "My Games";
    bool s_FoldersBesideGame = false;

    enum ScreenshotRoot
    {
        SCREENSHOT_ROOT_AUTO,
        SCREENSHOT_ROOT_PICTURES,
        SCREENSHOT_ROOT_GAME
    };

    int s_ScreenshotRoot = SCREENSHOT_ROOT_AUTO;
    const DecompExtended::EnumName SCREENSHOT_ROOT_NAMES[] = {
        {"auto", SCREENSHOT_ROOT_AUTO},
        {"pictures", SCREENSHOT_ROOT_PICTURES},
        {"game", SCREENSHOT_ROOT_GAME},
    };

    const DecompExtended::Key PATH_KEYS[] = {
        DecompExtended::Text("Paths", "user_folder", s_UserFolder, "Freelancer",
                           DecompExtended::SIDE_BOTH,
                           "Folder of the game in the user's local application data (FLSpew.txt) "
                           "and in documents_folder (saves, accounts, PerfOptions.ini, the key "
                           "map); it is created when missing.")
            .FileName(),
        DecompExtended::Text("Paths", "documents_folder", s_DocumentsFolder, "My Games",
                           DecompExtended::SIDE_BOTH,
                           "Folder in the user's Documents folder that holds user_folder; it is "
                           "created when missing.")
            .FileName(),
        DecompExtended::Text("Paths", "screenshot_folder", s_ScreenshotFolder, "FreelancerShots",
                           DecompExtended::SIDE_CLIENT,
                           "Screenshot subfolder under screenshot_root. Created when missing.")
            .FileName(),
        DecompExtended::Enum("Paths", "screenshot_root", &s_ScreenshotRoot, SCREENSHOT_ROOT_AUTO,
                           SCREENSHOT_ROOT_NAMES, DecompExtended::SIDE_CLIENT,
                           "Folder that holds screenshot_folder. auto: as folders_beside_game "
                           "says. pictures: the user's Pictures folder. game: the folder above "
                           "EXE. Saves and settings are not affected."),
        DecompExtended::Bool("Paths", "folders_beside_game", &s_FoldersBesideGame, false,
                           DecompExtended::SIDE_BOTH,
                           "Put saves, accounts, settings and, with screenshot_root = auto, "
                           "screenshots into the folder above EXE instead of Documents and "
                           "Pictures. It must be writable. FLSpew.txt stays in the local "
                           "application data."),
    };

    DecompExtended::Registration s_PathKeysRegistration(PATH_KEYS);

    void CallIfsGetRootPath(IFileSystem* filesys, char* out, unsigned long maxChars)
    {
        filesys->GetFileSysPath(out, maxChars);
    }

    bool AppendAndEnsureDir(char* dest, const char* subdir)
    {
        char folder[PATH_CHARS];
        strncpy(folder, dest, PATH_CHARS);
        folder[PATH_CHARS - 1] = '\0';
        _makepath(dest, nullptr, folder, subdir, nullptr);
        if (_access(dest, ACCESS_EXISTS) == 0)
            return true;
        if (_mkdir(dest) == 0)
            return true;
        *dest = '\0';
        return false;
    }

    bool FillSpecialFolder(char* const dest, int csIdl)
    {
        if (SHGetFolderPathA(nullptr, csIdl, nullptr, SHGFP_TYPE_CURRENT, dest) != S_OK)
        {
            *dest = '\0';
            return false;
        }
        return true;
    }

    // The parent of the EXE's folder.
    bool FillFolderAboveGame(char* const dest)
    {
        char exePath[PATH_CHARS];
        const DWORD length = GetModuleFileNameA(nullptr, exePath, PATH_CHARS);
        if (length == 0 || length >= PATH_CHARS)
        {
            *dest = '\0';
            return false;
        }
        char drive[_MAX_DRIVE];
        char folder[_MAX_DIR];
        _splitpath(exePath, drive, folder, nullptr, nullptr);
        _makepath(dest, drive, folder, "..", nullptr);
        return true;
    }

    bool FillUserBaseFolder(char* const dest, int csIdl, bool besideGame)
    {
        if (besideGame)
            return FillFolderAboveGame(dest);
        return FillSpecialFolder(dest, csIdl);
    }
} // namespace

bool g_SinglePlayer = true;

// Retail: 0x06303220
bool __cdecl SinglePlayer()
{
    return g_SinglePlayer;
}

// Retail: 0x06303210
void __cdecl SetMultiPlayer(bool multiPlayer)
{
    g_SinglePlayer = !multiPlayer;
}

bool __cdecl IsMPServer()
{
    return s_IsMPServer;
}

void __cdecl SetIsMPServer(bool isMPServer)
{
    s_IsMPServer = isMPServer;
    if (isMPServer)
    {
        g_SinglePlayer = false;
    }
}

// Retail: 0x06304870
void __cdecl CleanUpDatabases()
{
    Reputation::Vibe::FreeDynamic();
}

// A path that starts with '\\' or has a drive is copied. Another one is appended to the root of
// filesys, or of DALib::g_DataFileSystem without filesys.
// Retail: 0x06302df0
void __cdecl GetFileSysPath(char* dest, const char* relOrAbs, IFileSystem* filesys)
{
    if (relOrAbs == nullptr)
    {
        *dest = '\0';
        return;
    }

    const bool absSlash = relOrAbs[0] == '\\';
    const bool absDrive = relOrAbs[0] != '\0' && relOrAbs[1] == ':';
    if (absSlash || absDrive)
    {
        const char* source = relOrAbs;
        char* out = dest;
        char copied;
        do
        {
            copied = *source;
            *out = copied;
            ++source;
            ++out;
        } while (copied != '\0');
        return;
    }

    IFileSystem* resolved = filesys;
    if (resolved == nullptr)
        resolved = DALib::g_DataFileSystem;
    if (resolved == nullptr)
    {
        *dest = '\0';
        return;
    }

    char rootDir[PATH_CHARS];
    CallIfsGetRootPath(resolved, rootDir, PATH_CHARS);
    _makepath(dest, nullptr, rootDir, relOrAbs, nullptr);
}

// Retail: 0x06302ea0
const char* __cdecl GetFullFilename(const char* relOrAbs)
{
    IFileSystem* filesys = DALib::g_DataFileSystem;
    char rootDir[PATH_CHARS];
    char joined[PATH_CHARS];
    CallIfsGetRootPath(filesys, rootDir, PATH_CHARS);
    _makepath(joined, nullptr, rootDir, relOrAbs, nullptr);
    _fullpath(s_FullFilename, joined, PATH_CHARS);
    return s_FullFilename;
}

// Not moved by the setting for saves beside the game.
// Retail: 0x06302f10
bool __cdecl GetUserLocalDataPath(char* const dest)
{
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_LOCAL_APPDATA))
        return false;
    return AppendAndEnsureDir(dest, s_UserFolder);
}

// Retail: 0x06302fa0
bool __cdecl GetUserDataPath(char* const dest)
{
    if (!FillUserBaseFolder(dest, CSIDL_FLAG_CREATE | CSIDL_PERSONAL, s_FoldersBesideGame))
        return false;
    if (!AppendAndEnsureDir(dest, s_DocumentsFolder))
        return false;
    if (!AppendAndEnsureDir(dest, s_UserFolder))
        return false;

    static bool s_FolderLogged = false;
    if (!s_FolderLogged)
    {
        s_FolderLogged = true;
        g_Fdump(FDUMP_NOTICE, "Saves and accounts folder: %s\n", dest);
    }
    return true;
}

// Retail: 0x063030b0
bool __cdecl GetScreenShotPath(char* const dest)
{
    const bool besideGame = s_ScreenshotRoot == SCREENSHOT_ROOT_GAME ||
                            (s_ScreenshotRoot == SCREENSHOT_ROOT_AUTO && s_FoldersBesideGame);
    if (!FillUserBaseFolder(dest, CSIDL_FLAG_CREATE | CSIDL_MYPICTURES, besideGame))
        return false;
    return AppendAndEnsureDir(dest, s_ScreenshotFolder);
}

// Retail: 0x06303140
void __cdecl DAEngineCreateFilesystem(const char* path, IFileSystem** out,
                                        const char* implementation)
{
    *out = nullptr;
    if (path == nullptr || path[0] == '\0')
        return;

    IFileSystem* filesys = DALib::g_DataFileSystem;
    FileSystemDesc desc;
    desc.Init(path, "FileSystem");
    desc.Implementation = implementation;

    filesys->CreateInstance(&desc, reinterpret_cast<void**>(out));

    if (*out == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not load file %s\n", __FILE__, __LINE__,
              path);
    }
}

// Retail: 0x0627ba10
void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys)
{
    IFileSystem* instance = *filesys;
    if (instance == nullptr)
        return;

    instance->Release();
    *filesys = nullptr;
}

// Retail: 0x06304880
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID /*lpvReserved*/)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}

// Constants local to this file.
namespace
{
    constexpr float FOUR_THIRDS_PI_FLOAT = 4.1887903f;
    constexpr float TWO_THIRDS_PI_FLOAT = 2.0943952f;
    constexpr float ONE_THIRD_FLOAT = 0.33333334f;

    enum ViewportEdge
    {
        VIEWPORT_LEFT = 0,
        VIEWPORT_TOP = 1,
        VIEWPORT_RIGHT = 2,
        VIEWPORT_BOTTOM = 3
    };
} // namespace

// dist is the distance of the centres.
// Retail: 0x06304320
float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB)
{
    const double smallValue = (radiusA < radiusB) ? radiusA : radiusB;
    const double large = (radiusA > radiusB) ? radiusA : radiusB;

    // The small sphere is inside the large one.
    if (large - smallValue > dist)
        return (float)(smallValue * (smallValue * smallValue) * FOUR_THIRDS_PI_FLOAT);

    if ((large + smallValue) < dist)
        return 0.0f;

    const double d = dist;
    const double smallSq = smallValue * smallValue;
    const double largeSq = large * large;
    const double h1 = ((d * d + smallSq) - largeSq) / (d + d);
    const double h2 = d - h1;
    const double caps = (largeSq * large + smallSq * smallValue) * TWO_THIRDS_PI_FLOAT;
    const double lens = (((h2 * large * large + h1 * smallValue * smallValue) -
                          h1 * h1 * h1 * ONE_THIRD_FLOAT) -
                         h2 * h2 * h2 * ONE_THIRD_FLOAT) * PI_FLOAT;
    return (float)(caps - lens);
}

// A centre behind the near plane leaves the outputs as they are. Otherwise they are set, also for a
// result of 0.
// Retail: 0x063044d0
long __cdecl GetProjectedBoundingSphere(const ICamera* camera, const Vector& center, float radius,
                                         float& outScreenX, float& outScreenY,
                                         float& outRadius, float& outDepth)
{
    const Transform cameraXform = camera->GetTransform();
    const Vector view = InverseTransformPoint(cameraXform, center);

    if (-(double)(camera->GetZNear()) < (double)view.z)
        return 0;
    outDepth = -view.z;

    const int* const viewport = camera->GetViewport();
    const float centerX = (float)(
        (double)(viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT]) * (double)(0.5f) +
        (double)(viewport[VIEWPORT_LEFT]));
    const float centerY = (float)(
        (double)(viewport[VIEWPORT_BOTTOM] - viewport[VIEWPORT_TOP]) * (double)(0.5f) +
        (double)(viewport[VIEWPORT_TOP]));
    const float invZ = (float)(-1.0 / (double)view.z);
    const float xOverZ = (float)((double)view.x * (double)invZ);

    const float xScale = (float)(camera->GetXScaleOverNear());
    outScreenX = (float)((double)(camera->GetZNear()) * (double)xScale *
                                  (double)xOverZ +
                              (double)centerX);

    const float yScale = (float)(camera->GetYScaleOverNear());
    const double screenY = (double)(camera->GetZNear()) * (double)yScale *
                               ((double)view.y * (double)invZ) +
                           (double)centerY;
    outScreenY = (float)screenY;

    const double x = (double)view.x;
    const double y = (double)view.y;
    const double z = (double)view.z;
    const float dist = (float)(std::sqrt((x * x + z * z) + y * y));
    if (radius > dist)
        radius = dist;

    const float deltaX = (float)(std::fabs((double)outScreenX - (double)centerX));
    const float deltaY = (float)(std::fabs(screenY - (double)centerY));

    const float absXOverZ = (float)(std::fabs((double)xOverZ));
    const double angle = X87Atan((double)absXOverZ);
    const double halfAngle = X87Asin((double)radius / (double)dist);
    const float delta = (float)((double)absXOverZ - X87Tan(angle - halfAngle));

    const float scaledDelta = (float)(camera->GetXScaleOverNear() * (double)delta);
    const double screenRadius = (double)(camera->GetZNear()) * (double)scaledDelta;
    outRadius = (float)screenRadius;

    const int halfWidth = (viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT] + 1) >> 1;
    if ((double)halfWidth + screenRadius <= (double)deltaX)
        return 0;
    const int halfHeight = (viewport[VIEWPORT_BOTTOM] - viewport[VIEWPORT_TOP] + 1) >> 1;
    if ((double)deltaY >= (double)halfHeight + screenRadius)
        return 0;
    return 1;
}

// Retail: 0x063046d0
long __cdecl GetProjectedBoundingBox(const ICamera* camera, const Vector& center, float radius, ViewRect* rect,
                                     float& outZ)
{
    float screenX, screenY, halfExtent;
    if (!GetProjectedBoundingSphere(camera, center, radius, screenX, screenY, halfExtent, outZ))
    {
        return 0;
    }
    rect->Left   = (long)((double)screenX - (double)halfExtent);
    rect->Top    = (long)((double)screenY - (double)halfExtent);
    rect->Right  = (long)((double)screenX + (double)halfExtent);
    rect->Bottom = (long)((double)screenY + (double)halfExtent);
    return 1;
}

// Helpers local to this file.
namespace
{
    void NormalizeExplosionVector(Vector& v)
    {
        const double x = v.x;
        const double y = v.y;
        const double z = v.z;
        const double len = sqrt((x * x + y * y) + z * z);
        if (len == 0.0)
            return;

        const double inv = 1.0 / len;
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }
} // namespace

// Directions from the joint between the instance and its parent. The physics uses them: the order
// of the sums decides the last bit.
// Retail: 0x062aa680
void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outParentPush, Vector& outChildPush,
                                      Vector& outPoint)
{
    const InstanceIndex instance = engineHandle;
    const InstanceIndex parent = DALib::g_Engine->GetInstanceParent(instance);
    const EngineJointBlock* const relative = DALib::g_Engine->GetInstanceRelative(instance);
    // A part without a parent gets no push.
    if (relative == nullptr)
    {
        outParentPush = {0.0f, 0.0f, 0.0f};
        outChildPush = {0.0f, 0.0f, 0.0f};
        outPoint = *DALib::g_Engine->GetInstancePosition(instance);
        return;
    }
    const int type = (int)relative->Type;
    if (type > JOINT_TYPE_FIX && type <= JOINT_TYPE_SPHERE)
    {
        const Matrix* const orient = DALib::g_Engine->GetInstanceOrientation(instance);
        const Vector arm = RotateVector(*orient, relative->ChildPos);
        outPoint = *DALib::g_Engine->GetInstancePosition(instance) + arm;

        const Matrix* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
        outChildPush = RotateVector(*parentOrient, relative->ParentPos);
        NormalizeExplosionVector(outChildPush);

        outParentPush = outPoint - *DALib::g_Engine->GetInstancePosition(instance);
        NormalizeExplosionVector(outParentPush);
        return;
    }

    outPoint = *DALib::g_Engine->GetInstancePosition(instance);

    // The child position with the orientation of the parent.
    const Matrix* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
    outChildPush = RotateVector(*parentOrient, relative->ChildPos);
    NormalizeExplosionVector(outChildPush);

    outParentPush = -outChildPush;
}
