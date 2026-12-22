// COMMON_API exports from Common.dll and imports in the other modules.
//
// Only Common.vcxproj defines COMMON_EXPORTS.

#pragma once

#ifdef COMMON_EXPORTS
#define COMMON_API __declspec(dllexport)
#else
#define COMMON_API __declspec(dllimport)
#endif

// For the members of CDeadReckonedVector and CRemotePhysicsSimulation: Common.dll, Server.dll and
// freelancer.exe are each built with a copy of them.
#if defined(COMMON_EXPORTS) || defined(SERVER_EXPORTS) || defined(FREELANCER_EXPORTS)
#define SHARED_INLINE_API __declspec(dllexport)
#else
#define SHARED_INLINE_API __declspec(dllimport)
#endif

#pragma warning(disable : 4251)
#pragma warning(disable : 4275)
