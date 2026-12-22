// The server mutex: taken around every access to the server's data from another thread than the
// server thread. Defined in FLServerApp.cpp; this header does not need MFC.
//
// Retail: FLServer.exe.

#pragma once

void LockServer();
void UnlockServer();
