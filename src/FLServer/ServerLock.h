// The server mutex. Every thread but the server thread takes it around each access to the
// server's data. This header does not need MFC.
//
// Retail: FLServer.exe.

#pragma once

void LockServer();
void UnlockServer();
