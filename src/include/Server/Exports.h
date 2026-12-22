// SERVER_API: export in Server.dll, import in every other module. Only Server.vcxproj may define
// SERVER_EXPORTS.

#pragma once


#ifdef SERVER_EXPORTS
#define SERVER_API __declspec(dllexport)
#else
#define SERVER_API __declspec(dllimport)
#endif

// Exported classes with members of the standard library.
#pragma warning(disable : 4251)
#pragma warning(disable : 4275)
