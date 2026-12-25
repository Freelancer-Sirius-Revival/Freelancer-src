// The functions of Common.dll without a header of their own: strings, paths, random points, global
// flags and the start and shutdown of the file system.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "DACOM/DACOM.h"

#include <cstddef>
#include <cstdio>
#include <list>
#include "INIReader.h"
#include "FLIDMaker.h"
#include "Csys.h"
#include "Render/ICamera.h"

struct IFileSystem;
struct FmtStr;
namespace Universe { struct IZone; }
struct CObject;

struct COMMON_API OptionSpec  // retail: option_spec
{
    const char* Name;
    unsigned long Value;
};

// Cuts string at the first separator. Returns 0xffffffff when no option matches.
// retail: select_option_from_string
COMMON_API unsigned long __cdecl SelectOptionFromString(char* string, const OptionSpec* const options, int count);

// The copy is allocated with malloc. The old text of *dest is not freed.
COMMON_API const char* __cdecl MallocStrcpy(char** dest, const char* src);  // retail: malloc_strcpy

COMMON_API void __cdecl MallocStrfree(char** str);  // retail: malloc_strfree

// retail: malloc_wstrcpy
COMMON_API const wchar_t* __cdecl MallocWstrcpy(wchar_t** dest, const wchar_t* src);

COMMON_API void __cdecl MallocWstrfree(wchar_t** str);  // retail: malloc_wstrfree

// Client and server in single player take turns with two events, which start signalled. A wait that
// takes too long (5 s in the client, 500 ms in the server) sets its event again, so that the other
// side cannot block the game.

COMMON_API void __cdecl WaitForClientRunPermission();

COMMON_API void __cdecl WaitForServerRunPermission();

COMMON_API void __cdecl GiveClientRunPermission();

COMMON_API void __cdecl GiveServerRunPermission();

// Handles window messages while it waits. Returns WAIT_TIMEOUT when WM_QUIT arrives.
COMMON_API unsigned long __cdecl SafeWaitForSingleObject(HANDLE handle, unsigned long timeout);

// Text of hexadecimal digits only is read as UTF-16, four digits per character. Any other text is
// converted from the ANSI code page.
COMMON_API void __cdecl HexToWide(const char* src, wchar_t* dst);

// Four hexadecimal digits per character.
COMMON_API void __cdecl WideToHex(const wchar_t* src, char* dst);

// Short date and time of day, in a buffer that the next call overwrites.
struct _FILETIME;
// retail: filetime_to_wstring
COMMON_API const wchar_t* __cdecl FiletimeToWstring(const _FILETIME& time);

// Reads "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}". Returns null for the GUID of zeros.
struct _GUID;
COMMON_API _GUID* __cdecl ParseGUID(const char* text, _GUID* out);

#ifdef COMMON_EXPORTS
// True at start. Other modules use SinglePlayer() and SetMultiPlayer().
extern bool g_SinglePlayer;
#endif
COMMON_API extern bool g_PlayerTrailAvailable; // retail: PlayerTrailAvailable
// Whether players dock at and launch from mooring points ([Docking] players_use_moors of
// decomp_extended.ini). Defined in DockBehavior.cpp; Server and Content read it too.
COMMON_API extern bool g_PlayersUseMoors;

COMMON_API extern IDString g_DeathCommFuse;  // retail: DEATH_COMM_FUSE
COMMON_API extern IDString g_FireFailedSound;  // retail: FIRE_FAILED_SOUND
COMMON_API extern IDString g_SndCargoJettisoned;  // retail: SND_CARGO_JETTISONED
COMMON_API extern IDString g_SpaceflightLocationID;  // retail: SpaceflightLocationID

COMMON_API extern const unsigned short SUBOBJ_ID_NONE;
COMMON_API extern const unsigned short SUBOBJ_ID_ROOT;
COMMON_API extern const unsigned short SUBOBJ_ID_POWER;

// Message types of the state machines. They are drawn at static initialisation, SMM_CHANGE_STATE
// first.
COMMON_API extern const unsigned SMM_TIMEOUT;
COMMON_API extern const unsigned SMM_CHANGE_STATE;

COMMON_API Vector __cdecl RandomVector(float radius);
COMMON_API Vector __cdecl RandomOnUnitSphere();  // retail: random_on_unit_sphere
COMMON_API Vector __cdecl RandomInsideSphere(float radius);  // retail: random_inside_sphere
// The origin is a corner of the box.
COMMON_API Vector __cdecl RandomInsideBox(float x, float y, float z);  // retail: random_inside_box
// retail: random_inside_cylinder
COMMON_API Vector __cdecl RandomInsideCylinder(float radius, float halfHeight);   // around y
// retail: random_inside_ellipsoid
COMMON_API Vector __cdecl RandomInsideEllipsoid(float a, float b, float c);
// retail: random_inside_ring
COMMON_API Vector __cdecl RandomInsideRing(float outer, float inner, float halfHeight); // around y
// retail: random_sphere_constrained
COMMON_API Vector __cdecl RandomSphereConstrained(const Vector& dir, float angle);
// retail: random_sphere_constrained_2
COMMON_API Vector __cdecl RandomSphereConstrainedRange(const Vector& dir, float minAngle, float maxAngle);

// size is the size of dest in bytes, also for SafeWcscpy.
COMMON_API char* __cdecl SafeStrcpy(char* dest, int size, const char* src);  // retail: safe_strcpy
COMMON_API char* __cdecl SafeStrcat(char* dest, int size, const char* src);  // retail: safe_strcat
// retail: safe_wcscpy
COMMON_API wchar_t* __cdecl SafeWcscpy(wchar_t* dest, int size, const wchar_t* src);

// Case-sensitive. Two null pointers are equal.
COMMON_API bool __cdecl Strequal(const char* a, const char* b);  // retail: strequal

// Creates the folders above it too.
COMMON_API void __cdecl BuildDirectory(const char* path);

COMMON_API void __cdecl DebugPrint(const char* format, ...);

struct IFileSystem;

// True at start.
COMMON_API bool __cdecl SinglePlayer();
COMMON_API void __cdecl SetMultiPlayer(bool multiPlayer);
COMMON_API bool __cdecl IsMPServer();
COMMON_API void __cdecl SetIsMPServer(bool isMPServer);
// Frees only the reputation changes of a session (Reputation::Vibe::FreeDynamic).
// DataConfig::Shutdown frees the game data.
COMMON_API void __cdecl CleanUpDatabases();

COMMON_API void __cdecl GetFileSysPath(char* dest, const char* relOrAbs, IFileSystem* filesys);

// In a static buffer.
COMMON_API const char* __cdecl GetFullFilename(const char* relOrAbs);

// Creates the folder and writes its path to dest:
// - GetUserLocalDataPath: Freelancer in the local application data
// - GetUserDataPath: My Games\Freelancer in the documents
// - GetScreenShotPath: FreelancerShots in the pictures
COMMON_API bool __cdecl GetUserLocalDataPath(char* const dest);
COMMON_API bool __cdecl GetUserDataPath(char* const dest);
COMMON_API bool __cdecl GetScreenShotPath(char* const dest);

// _access tests only whether the path exists.
constexpr int ACCESS_EXISTS = 0;

// retail: DAEngine_create_filesystem
COMMON_API void __cdecl DAEngineCreateFilesystem(const char* path, IFileSystem** out,
                                        const char* implementation);
// retail: DAEngine_release_filesystem
COMMON_API void __cdecl DAEngineReleaseFilesystem(IFileSystem** filesys);

COMMON_API float __cdecl GetSphereIntersectVol(float dist, float radiusA, float radiusB);
// In front of the near plane the outputs are set, in pixels and with the depth in the camera's
// space, also when the sphere is outside the viewport.
// retail: get_projected_bounding_sphere
COMMON_API long __cdecl GetProjectedBoundingSphere(const ICamera* camera, const Vector& center, float radius,
                                                  float& outScreenX, float& outScreenY,
                                                  float& outRadius, float& outDepth);
struct ViewRect;
// retail: get_projected_bounding_box
COMMON_API long __cdecl GetProjectedBoundingBox(const ICamera* camera, const Vector& center, float radius, ViewRect* rect, float& outZ);
COMMON_API void __cdecl ComputeExplosiveImpulses(long engineHandle, Vector& outParentPush, Vector& outChildPush,
                                                 Vector& outPoint);
