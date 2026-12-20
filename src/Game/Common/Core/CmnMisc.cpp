// Utilities shared across Common.dll: string helpers, the random vector generators, file
// system paths, the client and server run-permission events, DllMain and screen projection of
// bounding spheres.
//
// Also the module's shared constants and ids such as SUBOBJ_ID_NONE and g_DeathCommFuse. The
// declarations are in CmnMisc.h.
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
// x87 sine, cosine, tangent and arctangent for the Random* family and GetProjectedBoundingSphere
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
#include "Common/Constants.h"  // the tuning globals defined here

// Constants local to this file.
namespace
{
    // SelectOptionFromString's result when no option matches.
    constexpr unsigned long OPTION_NOT_FOUND = 0xffffffff;
} // namespace

// ============================================================================
// Math utilities
// ============================================================================

// strtok only cuts the first token in place; every compare then uses string
// itself (DACOM.DLL stricmp). defaultName is never read.
// Retail: 0x06303840
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, OptionSpec const* const options, int count, char const* defaultName)
{
    char* token = strtok(string, ",;/ ");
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

// ============================================================================
// CRT-heap string helpers (MallocStrcpy family; StringAlloc is the StringCache in StringCache.cpp)
// ============================================================================

// CRT-heap string helpers. Unlike StringAlloc (StringCache pool, never freed) these strings
// are owned by the caller and released with MallocStrfree / MallocWstrfree.

// The old *dest is not freed; dest is dereferenced unchecked.
// Retail: 0x06334400
char const* __cdecl MallocStrcpy(char** dest, char const* src)
{
    if (src != nullptr)
    {
        *dest = _strdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// One body with MallocWstrfree. str is dereferenced unchecked.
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
wchar_t const* __cdecl MallocWstrcpy(wchar_t** dest, wchar_t const* src)
{
    if (src != nullptr)
    {
        *dest = _wcsdup(src);
        return *dest;
    }
    *dest = nullptr;
    return *dest;
}

// The same body as MallocStrfree.
// Retail: 0x06334430
void __cdecl MallocWstrfree(wchar_t** str)
{
    if (*str != nullptr)
    {
        free(*str);
        *str = nullptr;
    }
}

// ============================================================================
// Client/server run-permission handshake
// ============================================================================

// Helpers local to this file.
namespace
{
    // Both events come from static initialisers, client first: manual reset, initially
    // signalled. Nothing closes them.
    HANDLE s_RunPermissionClientEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerClientCanRunEvent");
    HANDLE s_RunPermissionServerEvent =
        CreateEventA(nullptr, TRUE, TRUE, "MicrosoftFreelancerServerCanRunEvent");

    unsigned long const CLIENT_RUN_TIMEOUT_MS = 5000;
    unsigned long const SERVER_RUN_TIMEOUT_MS = 500;
} // namespace

// Blocks the server first. On timeout the client grants itself permission to run.
// Retail: 0x0631d9b0
void __cdecl WaitForClientRunPermission()
{
    ResetEvent(s_RunPermissionServerEvent);
    if (WaitForSingleObject(s_RunPermissionClientEvent, CLIENT_RUN_TIMEOUT_MS) == WAIT_TIMEOUT)
        SetEvent(s_RunPermissionClientEvent);
}

// The mirror image of WaitForClientRunPermission, with the shorter budget.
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

// Waits on one object but keeps the message queue moving. WM_QUIT stops the wait and reports a
// timeout; it is removed from the queue and not re-posted.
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

        // 0xff was QS_ALLINPUT when Freelancer shipped. On Vista and later QS_ALLINPUT gained
        // QS_RAWINPUT and became 0x4ff, so the constant is spelled out here.
        unsigned long const RETAIL_WAKE_MASK = 0xff;
        DWORD const result =
            MsgWaitForMultipleObjects(1, &handle, FALSE, timeout, RETAIL_WAKE_MASK);
        if (result != 1)
            return result;
    }
}

// ============================================================================
// Hex <-> wide-string and GUID text parsing
// ============================================================================

// Helpers local to this file.
namespace
{
    // ParseGUID's hex digit test, on the raw signed char.
    bool IsGUIDHexDigit(char ch)
    {
        if (ch >= '0' && ch <= '9')
            return true;
        if (ch >= 'a' && ch <= 'f')
            return true;
        return ch >= 'A' && ch <= 'F';
    }

    // Advance past a run of hex digits, stopping at the separator or the terminator.
    char const* SkipGUIDField(char const* cursor)
    {
        while (*cursor != '\0' && IsGUIDHexDigit(*cursor))
            cursor += 1;
        return cursor;
    }

    // The two-character group ParseGUID builds on the stack.
    unsigned long ReadGUIDByte(char const* pair)
    {
        char buf[3];
        buf[0] = pair[0];
        buf[1] = pair[1];
        buf[2] = '\0';
        return strtoul(buf, nullptr, 16);
    }

    char const NULL_GUID_TEXT[] = "{00000000-0000-0000-0000-000000000000}";
} // namespace

// Variables local to this file.
namespace
{
    // One shared buffer that every FiletimeToWstring call overwrites.
    wchar_t s_FileTimeText[0x100];
} // namespace

// Returns the date and time in a shared buffer overwritten by the next call.
// Retail: 0x06303360
wchar_t const* __cdecl FiletimeToWstring(_FILETIME const& time)
{
    if (time.dwHighDateTime == 0 && time.dwLowDateTime == 0)
    {
        // A zero FILETIME is the empty string, not "01/01/1601".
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

// The empty string takes the hex path too, where the first sscanf fails and only the
// terminator is written.
// Retail: 0x063032b0
void __cdecl HexToWide(char const* src, wchar_t* dst)
{
    bool allHex = true;
    for (char const* scan = src; *scan != '\0'; ++scan)
    {
        if (isxdigit((unsigned char)*scan) == 0)
        {
            allHex = false;
            break;
        }
    }

    if (!allHex)
    {
        size_t const needed = mbstowcs(nullptr, src, 0);
        mbstowcs(dst, src, needed + 1);
        return;
    }

    char const* cursor = src;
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

// Four characters per code unit, no terminator until the end.
// Retail: 0x06303260
void __cdecl WideToHex(wchar_t const* src, char* dst)
{
    wchar_t const* cursor = src;
    char* out = dst;
    while (*cursor != 0)
    {
        sprintf(out, "%04x", (unsigned int)*cursor);
        cursor += 1;
        out += 4;
    }
    *out = '\0';
}

// The brace search runs over text, but the null-GUID shortcut compares the start of text, not
// the position found.
// Retail: 0x0631b980
_GUID* __cdecl ParseGUID(char const* text, _GUID* out)
{
    char const* cursor = text;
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

    // Decomp-only: the rest of the string is not copied into a stack buffer, where a long tail
    // overran the original's frame (docs/deviations.md, "All modules: guards against faults the
    // original also has").
    cursor += 1;

    char const* field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data1 = strtoul(field, nullptr, 16);
    cursor += 1;                                  // past the '-'

    field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data2 = strtoul(field, nullptr, 16);
    cursor += 1;

    field = cursor;
    cursor = SkipGUIDField(cursor);
    unsigned long const data3 = strtoul(field, nullptr, 16);
    cursor += 1;

    // The fourth group is two bytes, then the '-'.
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

    // GUID_NULL.
    static _GUID const NULL_GUID = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};
    if (memcmp(out, &NULL_GUID, sizeof(_GUID)) == 0)
        return nullptr;
    return out;
}

// FrustumCull / SphereCull and their helpers live in Zone.cpp.

// ============================================================================
// Global constants
// ============================================================================

double g_DaysPerSecond = 1.0 / 60.0;         // 1/60: the game's "day" is 60 real seconds

bool g_PlayerTrailAvailable = false;

// These four are IDString objects, each set by its own static initializer. CreateID only
// touches FLIDMaker's lazily built singleton, so this is safe regardless of translation-unit
// init order. ReadConstants can override the first three from the ini.
IDString g_DeathCommFuse = { CreateID("death_comm") };
IDString g_FireFailedSound = { CreateID("fire_dry") };
IDString g_SndCargoJettisoned = { CreateID("cargo_jettison") };
IDString g_SpaceflightLocationID = { CreateID("Spaceflight") };

unsigned short const SUBOBJ_ID_NONE = 0;
unsigned short const SUBOBJ_ID_ROOT = 1;
unsigned short const SUBOBJ_ID_POWER = 2;

// SMM_CHANGE_STATE and SMM_TIMEOUT are message-type ids, not literals: each has its own static
// initialiser that calls CStateMachineMessage::GenerateUniqueMessageType(). Nothing else draws
// an id first, so they are 1 and 2 and the first runtime call returns 3. The declaration order
// below is load-bearing: it fixes the initialisation order and so the ids.
unsigned const SMM_CHANGE_STATE = CStateMachineMessage::GenerateUniqueMessageType();  // == 1
unsigned const SMM_TIMEOUT = CStateMachineMessage::GenerateUniqueMessageType();       // == 2

// ============================================================================
// Utility functions
// ============================================================================

// Constants shared by the Random* family.
// Values used at x87 stack precision are held as double here.
// Helpers local to this file.
namespace
{
float const RAND_UNIT_SCALE = 3.0517578125e-05f;      // 1/32768
double const RAND_TWO_PI = TWO_PI_FLOAT;
double const RAND_ONE_THIRD = 0.3333333333333333;
float const RAND_ZERO = 0.0f;
float const RAND_HALF = 0.5f;
float const RAND_ONE = 1.0f;
double const RAND_ALIGNED_DOT = 0.998;
// RandomVector centres each draw on this value.
int const RAND_HALF_RANGE = RAND_MAX / 2;

// The product stays unrounded.
double RandUnit()
{
    return (double)(rand()) * (double)RAND_UNIT_SCALE;
}
} // namespace

// x and y are rounded to float, z stays exact; no rejection loop. All three draws equal to
// RAND_HALF_RANGE divide by zero.
// Retail: 0x06303450
Vector __cdecl RandomVector(float radius)
{
    float const x = (float)(rand() - RAND_HALF_RANGE);
    float const y = (float)(rand() - RAND_HALF_RANGE);
    double const z = (double)(rand() - RAND_HALF_RANGE);
    double const scale = (double)radius / sqrt(z * z + (double)y * y + (double)x * x);

    Vector result;
    result.x = (float)((double)x * scale);
    result.y = (float)((double)y * scale);
    result.z = (float)(scale * z);
    return result;
}

// The lower clamp tests the unrounded value, the upper one the stored float.
// Retail: 0x0631da50
Vector __cdecl RandomOnUnitSphere()
{
    float const u1 = (float)(RandUnit());
    float const u2 = (float)(RandUnit());

    double const cosRaw = (double)u1 + (double)u1 - 1.0;
    float cosTheta = (float)cosRaw;
    if (cosRaw < -1.0)
        cosTheta = -1.0f;
    if (cosTheta > 1.0f)
        cosTheta = 1.0f;

    double const theta = acos((double)cosTheta);
    double const phi = (double)u2 * RAND_TWO_PI;
    double const sinTheta = X87Sin(theta);

    Vector result;
    result.x = (float)(X87Sin(phi) * sinTheta);
    result.y = X87CosF(theta);
    result.z = (float)(X87Cos(phi) * sinTheta);
    return result;
}

// acos takes the unrounded cosine; the stored float feeds y.
// Retail: 0x0631db20
Vector __cdecl RandomInsideSphere(float radius)
{
    float const scaled = (float)(pow(RandUnit(), RAND_ONE_THIRD) * radius);

    double const cosRaw = RandUnit() * 2.0 - 1.0;
    float const cosTheta = (float)cosRaw;
    float const sinScaled = (float)(X87Sin(acos(cosRaw)) * scaled);

    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * sinScaled);
    result.y = (float)((double)cosTheta * scaled);
    result.z = (float)(X87Cos(phi) * sinScaled);
    return result;
}

// The box is [0, extent), not centred.
// Retail: 0x0631dd30
Vector __cdecl RandomInsideBox(float x, float y, float z)
{
    float const resultX = (float)((double)(rand()) * x * RAND_UNIT_SCALE);
    float const resultY = (float)((double)(rand()) * y * RAND_UNIT_SCALE);
    float const resultZ = (float)((double)(rand()) * z * RAND_UNIT_SCALE);

    Vector result;
    result.x = resultX;
    result.y = resultY;
    result.z = resultZ;
    return result;
}

// The cylinder axis is y.
// Retail: 0x0631dbd0
Vector __cdecl RandomInsideCylinder(float radius, float halfHeight)
{
    float const scaled = (float)(sqrt(RandUnit()) * radius);
    float const negHalfHeight = -halfHeight;
    double const t = RandUnit();
    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)halfHeight - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// Three radius draws, then theta and phi.
// Retail: 0x0631ddb0
Vector __cdecl RandomInsideEllipsoid(float a, float b, float c)
{
    float const scaledA = (float)(pow(RandUnit(), RAND_ONE_THIRD) * a);
    float const scaledB = (float)(pow(RandUnit(), RAND_ONE_THIRD) * b);
    float const scaledC = (float)(pow(RandUnit(), RAND_ONE_THIRD) * c);

    double const cosRaw = RandUnit() * 2.0 - 1.0;
    float const cosTheta = (float)cosRaw;
    float const sinTheta = X87SinF(acos(cosRaw));

    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * ((double)sinTheta * scaledA));
    result.y = (float)((double)cosTheta * scaledB);
    result.z = (float)(X87Cos(phi) * ((double)sinTheta * scaledC));
    return result;
}

// As RandomInsideCylinder (axis y) with the radius in [inner, outer).
// Retail: 0x0631dc80
Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight)
{
    float const scaled = (float)(sqrt(RandUnit()) * ((double)outer - inner) + inner);
    float const negHalfHeight = -halfHeight;
    double const t = RandUnit();
    double const phi = RandUnit() * RAND_TWO_PI;

    Vector result;
    result.x = (float)(X87Sin(phi) * scaled);
    result.y = (float)(((double)halfHeight - negHalfHeight) * t + negHalfHeight);
    result.z = (float)(X87Cos(phi) * scaled);
    return result;
}

// Draws a direction with z between -sin(angle) and 1, then rotates +z onto dir.
// The cross product keeps its zero terms. A direction of +z gives 0/0.
// Retail: 0x0631deb0
Vector __cdecl RandomSphereConstrained(Vector const& dir, float angle)
{
    double const zeroZ = (double)dir.z * RAND_ZERO;
    float const axisX = (float)((double)dir.y - zeroZ);
    float const axisY = (float)(zeroZ - dir.x);
    float const zeroX = (float)((double)dir.x * RAND_ZERO);
    float const zeroY = (float)((double)dir.y * RAND_ZERO);
    float const axisZ = (float)((double)zeroX - zeroY);

    double const halfAngle = acos((double)zeroY + zeroX + dir.z) * RAND_HALF;
    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    float const axisScale = (float)(X87Sin(halfAngle) /
        sqrt((double)axisZ * axisZ + (double)axisY * axisY +
             (double)axisX * axisX));
    // Each product rounded to float.
    rotation.x = axisScale * axisX;
    rotation.y = axisScale * axisY;
    rotation.z = axisScale * axisZ;

    // One rounding (negation is exact).
    float const negSinAngle = -X87SinF((double)angle);
    float const height = (float)(RandUnit() * ((double)RAND_ONE - negSinAngle) + negSinAngle);
    float const phi = (float)(RandUnit() * RAND_TWO_PI);
    double const ring = X87Cos(asin((double)height));

    Vector point;
    point.x = (float)(X87Cos((double)phi) * ring);
    point.y = (float)(X87Sin((double)phi) * ring);
    point.z = height;

    Matrix frame;
    Acquire3DMathEngine()->QuaternionToMatrix(frame, rotation);
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, frame, point);

    Vector result;
    result.x = rotated.x;
    result.y = rotated.y;
    result.z = rotated.z;
    return result;
}

// A random direction at an angle in [minAngle, maxAngle) from +z, spun about z, then rotated so
// that +z maps onto dir, unless dir is already within the 0.998 dot (NaN included), when the
// spun vector is returned as is. cos takes the unrounded phi but sin the float-rounded one.
// Retail: 0x0631e050
Vector __cdecl RandomSphereConstrainedRange(Vector const& dir, float minAngle, float maxAngle)
{
    double const angleValue = RandUnit() * ((double)maxAngle - minAngle) + minAngle;
    Vector cone;
    cone.x = X87SinF(angleValue);
    cone.y = 0.0f;
    cone.z = X87CosF(angleValue);

    // One rounding each into the float matrix.
    double const phiRaw = RandUnit() * RAND_TWO_PI;
    float const phiStored = (float)phiRaw;
    float const cosPhi = X87CosF(phiRaw);
    float const sinPhi = X87SinF((double)phiStored);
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

    Vector spun;
    Acquire3DMathEngine()->TransformMatrix(spun, spin, cone);

    double const zeroY = (double)dir.y * RAND_ZERO;
    double const zeroX = (double)dir.x * RAND_ZERO;
    double const dot = zeroX + zeroY + dir.z;
    float const dotStored = (float)dot;

    Vector result;
    if (!(dot < RAND_ALIGNED_DOT))
    {
        result.x = spun.x;
        result.y = spun.y;
        result.z = spun.z;
        return result;
    }

    double const zeroZ = (double)dir.z * RAND_ZERO;
    float const axisX = (float)((double)dir.y - zeroZ);
    float const axisY = (float)(zeroZ - dir.x);
    float const axisZ = (float)(zeroX - zeroY);

    double const halfAngle = acos((double)dotStored) * RAND_HALF;
    double const axisScale = X87Sin(halfAngle) /
        sqrt((double)axisZ * axisZ + (double)axisY * axisY +
             (double)axisX * axisX);

    Quaternion rotation;
    rotation.w = X87CosF(halfAngle);
    rotation.x = (float)((double)axisX * axisScale);
    rotation.y = (float)((double)axisY * axisScale);
    rotation.z = (float)((double)axisZ * axisScale);

    Matrix frame;
    Acquire3DMathEngine()->QuaternionToMatrix(frame, rotation);
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, frame, spun);

    result.x = rotated.x;
    result.y = rotated.y;
    result.z = rotated.z;
    return result;
}

// No argument checks.
// Retail: 0x063047d0
char* __cdecl SafeStrcpy(char* dest, int size, char const* src)
{
    char* const result = strncpy(dest, src, (size_t)size);
    dest[size - 1] = '\0';
    return result;
}

// A full destination returns null. strncat's terminator may land on dest[size].
// Retail: 0x06304800
char* __cdecl SafeStrcat(char* dest, int size, char const* src)
{
    int const length = (int)strlen(dest);
    if (!(length < size))
        return nullptr;

    char* const result = strncat(dest, src, (size_t)(size - length));
    dest[size - 1] = '\0';
    return result;
}

// size is a byte count. No checks.
// Retail: 0x06304840
wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, wchar_t const* src)
{
    unsigned int const count = (unsigned int)size / sizeof(wchar_t);
    wchar_t* const result = wcsncpy(dest, src, count);
    dest[(int)count - 1] = 0;
    return result;
}

// Case-sensitive. Both null -> true, exactly one null -> false.
// Retail: 0x06334480
bool __cdecl Strequal(char const* a, char const* b)
{
    if (a == nullptr || b == nullptr)
        return a == b;
    return strcmp(a, b) == 0;
}

// Each prefix ending at a '\\', and the whole path, is created when
// missing; a trailing '\\' ends the walk.
// Retail: 0x06304410
void __cdecl BuildDirectory(char const* path)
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
        if (buffer[0] != '\0' && _access(buffer, 0) != 0)
            _mkdir(buffer);
        if (separator == nullptr)
            return;
        cursor = separator + 1;
        *separator = '\\';
        if (*cursor == '\0')
            return;
    }
}

// Formats and sends the text nowhere. Decomp-only: the text is bounded to the 0x100-byte buffer,
// which the original's unbounded vsprintf overran (the text is discarded either way).
// Retail: 0x06302dc0
void __cdecl DebugPrint(char const* format, ...)
{
    if (format == nullptr)
        return;

    char buffer[0x100];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
}

// ============================================================================
// CmnMisc.cpp file-system paths, the single-player / MP-server flags,
// CleanUpDatabases and DllMain.
// ============================================================================

// Helpers local to this file.
namespace
{
    const unsigned long PATH_CHARS = MAX_PATH;

    // The static buffer GetFullFilename returns.
    char s_FullFilename[PATH_CHARS];

    bool s_IsMPServer = false;

    // The last component of GetScreenShotPath, under Pictures or the game folder.
    char s_ScreenshotFolder[0x20] = "FreelancerShots";
    // The game's folder in the user's local application data and in the Documents subfolder
    // ([Paths] user_folder), and that subfolder ([Paths] documents_folder).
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
                           "Choose where to create screenshot_folder. Auto follows folders_beside_game. "
                           "Pictures uses the user's Pictures folder. Game uses the folder above EXE. "
                           "Changing this setting leaves saves and settings in place."),
        DecompExtended::Bool("Paths", "folders_beside_game", &s_FoldersBesideGame, false,
                           DecompExtended::SIDE_BOTH,
                           "Saves, accounts and settings (documents_folder\\user_folder) and "
                           "screenshots (when screenshot_root is auto) go into the folder that holds the "
                           "EXE folder instead of the user's Documents and Pictures folders. "
                           "That folder has to be writable. FLSpew.txt stays in the local "
                           "application data."),
    };

    DecompExtended::Registration s_PathKeysRegistration(PATH_KEYS);

    void CallIfsGetRootPath(IFileSystem* filesys, char* out, unsigned long maxChars)
    {
        filesys->GetFileSysPath(out, maxChars);
    }

    bool AppendAndEnsureDir(char* dest, char const* subdir)
    {
        char folder[PATH_CHARS];
        strncpy(folder, dest, PATH_CHARS);
        folder[PATH_CHARS - 1] = '\0';
        _makepath(dest, nullptr, folder, subdir, nullptr);
        if (_access(dest, 0) == 0)
            return true;
        if (_mkdir(dest) == 0)
            return true;
        *dest = '\0';
        return false;
    }

    // Failure empties dest.
    bool FillSpecialFolder(char* const dest, int csIdl)
    {
        if (SHGetFolderPathA(nullptr, csIdl, nullptr, SHGFP_TYPE_CURRENT, dest) != S_OK)
        {
            *dest = '\0';
            return false;
        }
        return true;
    }

    // The folder that holds the EXE's folder ("<exe folder>\.."). Failure empties dest.
    bool FillFolderAboveGame(char* const dest)
    {
        char exePath[PATH_CHARS];
        DWORD const length = GetModuleFileNameA(nullptr, exePath, PATH_CHARS);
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

// True = single player.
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

// Frees the dynamic vibe map only, not ArchDB, Groups or the class lists.
// Retail: 0x06304870
void __cdecl CleanUpDatabases()
{
    Reputation::Vibe::FreeDynamic();
}

// An absolute path ('\\' first, or ':' second) is copied as is; otherwise it is joined to the
// file system's root (filesys, else DALib::g_DataFileSystem).
// Retail: 0x06302df0
void __cdecl GetFileSysPath(char* dest, char const* relOrAbs, IFileSystem* filesys)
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
        char const* source = relOrAbs;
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

// No absolute-path short-circuit.
// Retail: 0x06302ea0
char const* __cdecl GetFullFilename(char const* relOrAbs)
{
    IFileSystem* filesys = DALib::g_DataFileSystem;
    char rootDir[PATH_CHARS];
    char joined[PATH_CHARS];
    CallIfsGetRootPath(filesys, rootDir, PATH_CHARS);
    _makepath(joined, nullptr, rootDir, relOrAbs, nullptr);
    _fullpath(s_FullFilename, joined, PATH_CHARS);
    return s_FullFilename;
}

// Creates the local application data folder even when saves go beside the game.
// Retail: 0x06302f10
bool __cdecl GetUserLocalDataPath(char* const dest)
{
    if (!FillSpecialFolder(dest, CSIDL_FLAG_CREATE | CSIDL_LOCAL_APPDATA))
        return false;
    return AppendAndEnsureDir(dest, s_UserFolder);
}

// Creates both levels of the save and account path if missing.
// Retail: 0x06302fa0
bool __cdecl GetUserDataPath(char* const dest)
{
    if (!FillUserBaseFolder(dest, CSIDL_FLAG_CREATE | CSIDL_PERSONAL, s_FoldersBesideGame))
        return false;
    if (!AppendAndEnsureDir(dest, s_DocumentsFolder))
        return false;
    if (!AppendAndEnsureDir(dest, s_UserFolder))
        return false;

    // The folder is named in the log once per process.
    static bool s_FolderLogged = false;
    if (!s_FolderLogged)
    {
        s_FolderLogged = true;
        g_Fdump(FDUMP_NOTICE, "Saves and accounts folder: %s\n", dest);
    }
    return true;
}

// Creates the screenshot folder if missing. Failure clears dest.
// Retail: 0x063030b0
bool __cdecl GetScreenShotPath(char* const dest)
{
    bool const besideGame = s_ScreenshotRoot == SCREENSHOT_ROOT_GAME ||
                            (s_ScreenshotRoot == SCREENSHOT_ROOT_AUTO && s_FoldersBesideGame);
    if (!FillUserBaseFolder(dest, CSIDL_FLAG_CREATE | CSIDL_MYPICTURES, besideGame))
        return false;
    return AppendAndEnsureDir(dest, s_ScreenshotFolder);
}

// No retry: a "FileSystem" path that is a UTF file is resolved by the DOS file system itself
// (ReadFile re-enters ICOManager with the DOS object as parent), not here.
// Retail: 0x06303140
void __cdecl DAEngineCreateFilesystem(char const* path, IFileSystem** out,
                                        char const* implementation)
{
    *out = nullptr;
    if (path == nullptr || path[0] == '\0')
    {
        *out = nullptr;
        return;
    }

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

// The user DllMain, called from the CRT's _DllMainCRTStartup.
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
    // The factors of the sphere and lens volumes, rounded to float.
    constexpr float FOUR_THIRDS_PI_FLOAT = 4.1887903f;
    constexpr float TWO_THIRDS_PI_FLOAT = 2.0943952f;
    constexpr float ONE_THIRD_FLOAT = 0.33333334f;

    // The edges in ICamera::GetViewport's array (a ViewRect, inclusive edges).
    enum ViewportEdge
    {
        VIEWPORT_LEFT = 0,
        VIEWPORT_TOP = 1,
        VIEWPORT_RIGHT = 2,
        VIEWPORT_BOTTOM = 3
    };
} // namespace

// dist (the centre distance) is the first argument. Intermediate values are double; the result
// is narrowed by the float return type.
// Retail: 0x06304320
float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB)
{
    // Equal and unordered radii take radiusB for both.
    const double smallValue = (radiusA < radiusB) ? radiusA : radiusB;
    const double large = (radiusA > radiusB) ? radiusA : radiusB;

    // The small sphere lies inside the large one: its volume.
    if (large - smallValue > dist)
        return (float)(smallValue * (smallValue * smallValue) * FOUR_THIRDS_PI_FLOAT);

    // Apart (strictly).
    if ((large + smallValue) < dist)
        return 0.0f;

    // The lens.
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

// x87 intermediates are carried in double; stored values are float.
// A centre behind the near plane leaves the outputs untouched. Otherwise the outputs
// are written even when the projected disc misses the viewport and the test returns 0.
// Retail: 0x063044d0
long __cdecl GetProjectedBoundingSphere(ICamera* camera, Vector const& center, float radius,
                                         float& outScreenX, float& outScreenY,
                                         float& outRadius, float& outDepth)
{
    // The centre in view space.
    Transform const cameraXform = camera->GetTransform();
    Vector view;
    Acquire3DMathEngine()->InverseTransform(view, cameraXform, center);

    // Behind the near plane (or unordered) -> 0.
    if (!(-(double)(camera->GetZNear()) >= (double)view.z))
        return 0;
    outDepth = -view.z;

    // The viewport centre; invZ = -1.0 / z.
    int const* const viewport = camera->GetViewport();
    float const centerX = (float)(
        (double)(viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT]) * (double)(0.5f) +
        (double)(viewport[VIEWPORT_LEFT]));
    float const centerY = (float)(
        (double)(viewport[VIEWPORT_BOTTOM] - viewport[VIEWPORT_TOP]) * (double)(0.5f) +
        (double)(viewport[VIEWPORT_TOP]));
    float const invZ = (float)(-1.0 / (double)view.z);
    float const xOverZ = (float)((double)view.x * (double)invZ);

    float const xScale = (float)(camera->GetXScaleOverNear());
    outScreenX = (float)((double)(camera->GetZNear()) * (double)xScale *
                                  (double)xOverZ +
                              (double)centerX);

    // y * invZ stays unrounded; the unrounded screenY also feeds deltaY below.
    float const yScale = (float)(camera->GetYScaleOverNear());
    double const screenY = (double)(camera->GetZNear()) * (double)yScale *
                               ((double)view.y * (double)invZ) +
                           (double)centerY;
    outScreenY = (float)screenY;

    double const x = (double)view.x;
    double const y = (double)view.y;
    double const z = (double)view.z;
    float const dist = (float)(std::sqrt((x * x + z * z) + y * y));
    // A radius beyond the distance is cut to it (unordered keeps it).
    if (radius > dist)
        radius = dist;

    // deltaX uses the stored outScreenX, deltaY the unrounded screenY.
    float const deltaX = (float)(std::fabs((double)outScreenX - (double)centerX));
    float const deltaY = (float)(std::fabs(screenY - (double)centerY));

    // x87 arctangent and tangent, with the CRT asin.
    float const absXOverZ = (float)(std::fabs((double)xOverZ));
    double const angle = X87Atan((double)absXOverZ);
    double const halfAngle = std::asin((double)radius / (double)dist);
    float const delta = (float)((double)absXOverZ - X87Tan(angle - halfAngle));

    // The projected radius is stored and also kept unrounded for the tests below.
    float const scaledDelta = (float)(camera->GetXScaleOverNear() * (double)delta);
    double const screenRadius = (double)(camera->GetZNear()) * (double)scaledDelta;
    outRadius = (float)screenRadius;

    // Arithmetic shifts; both tests are strict, unordered fails.
    int const halfWidth = (viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT] + 1) >> 1;
    if (!((double)halfWidth + screenRadius > (double)deltaX))
        return 0;
    int const halfHeight = (viewport[VIEWPORT_BOTTOM] - viewport[VIEWPORT_TOP] + 1) >> 1;
    if (!((double)deltaY < (double)halfHeight + screenRadius))
        return 0;
    return 1;
}

// GetProjectedBoundingSphere, then centre +/- extent into edges.
// Retail: 0x063046d0
long __cdecl GetProjectedBoundingBox(ICamera* camera, Vector const& center, float radius, ViewRect* rect, float& outZ)
{
    float screenX, screenY, halfExtent;
    if (!GetProjectedBoundingSphere(camera, center, radius, screenX, screenY, halfExtent, outZ))
    {
        return 0;
    }
    // ftol of the unrounded sums.
    rect->Left   = (long)((double)screenX - (double)halfExtent);
    rect->Top    = (long)((double)screenY - (double)halfExtent);
    rect->Right  = (long)((double)screenX + (double)halfExtent);
    rect->Bottom = (long)((double)screenY + (double)halfExtent);
    return 1;
}

// Helpers local to this file.
namespace
{
    // Only an ordered-equal zero length is skipped (NaN normalises).
    void NormalizeExplosionVector(Vector& v)
    {
        double const x = v.x;
        double const y = v.y;
        double const z = v.z;
        double const len = sqrt((x * x + y * y) + z * z);
        if (len == 0.0)
            return;

        double const inv = 1.0 / len;
        v.x = (float)(inv * v.x);
        v.y = (float)(inv * v.y);
        v.z = (float)(inv * v.z);
    }
} // namespace

// Uses the joint positions to find the impulse directions. For joint types outside
// the range from prismatic through spherical, the two directions are opposite.
// Retail: 0x062aa680
void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outLinear, Vector& outAngular1, Vector& outAngular2)
{
    const InstanceIndex instance = engineHandle;
    const InstanceIndex parent = DALib::g_Engine->GetInstanceParent(instance);
    EngineJointBlock const* const relative = DALib::g_Engine->GetInstanceRelative(instance);
    int const type = (int)relative->Type;
    if (type > JOINT_TYPE_FIX && type <= JOINT_TYPE_SPHERE)
    {
        // Transform the child hardpoint into world space.
        Matrix const* const orient = DALib::g_Engine->GetInstanceOrientation(instance);
        Vector local;
        Acquire3DMathEngine()->TransformMatrix(local, *orient, relative->ChildPos);
        outAngular2.x = local.x;
        outAngular2.y = local.y;
        outAngular2.z = local.z;
        const Vector* pos = DALib::g_Engine->GetInstancePosition(instance);
        outAngular2.x = pos->x + outAngular2.x;
        outAngular2.y = pos->y + outAngular2.y;
        outAngular2.z = pos->z + outAngular2.z;

        Matrix const* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
        Acquire3DMathEngine()->TransformMatrix(local, *parentOrient, relative->ParentPos);
        outAngular1.x = local.x;
        outAngular1.y = local.y;
        outAngular1.z = local.z;
        NormalizeExplosionVector(outAngular1);

        pos = DALib::g_Engine->GetInstancePosition(instance);
        outLinear.x = outAngular2.x - pos->x;
        outLinear.y = outAngular2.y - pos->y;
        outLinear.z = outAngular2.z - pos->z;
        NormalizeExplosionVector(outLinear);
        return;
    }

    const Vector* const pos = DALib::g_Engine->GetInstancePosition(instance);
    outAngular2.x = pos->x;
    outAngular2.y = pos->y;
    outAngular2.z = pos->z;

    // This branch rotates the child position with the parent orientation.
    Matrix const* const parentOrient = DALib::g_Engine->GetInstanceOrientation(parent);
    Vector local;
    Acquire3DMathEngine()->TransformMatrix(local, *parentOrient, relative->ChildPos);
    outAngular1.x = local.x;
    outAngular1.y = local.y;
    outAngular1.z = local.z;
    NormalizeExplosionVector(outAngular1);

    outLinear.x = -outAngular1.x;
    outLinear.y = -outAngular1.y;
    outLinear.z = -outAngular1.z;
}
