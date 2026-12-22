// FLServer.exe crash reporting: an unhandled-exception filter that closes a hosted DirectPlay
// session and hands the crash to Dr. Watson (dw15.exe). This header does not need MFC.
//
// Retail: FLServer.exe. The same code is in freelancer.exe (the client's copy is in

#pragma once

// Installs the crash filter. appName is cut to 127 characters.
void InstallCrashHandler(const wchar_t* appName);
