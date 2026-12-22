// The exported client objects of freelancer.exe. Their functions are in IClientImpl.cpp and
// IClientS.cpp.
//
// Retail: freelancer.exe, the exports of Client.

#include "Freelancer/IClientImpl.h"
// This include exports the copy constructor, operator=, GetStatePtr and the vtable of CMD5Hash from
// freelancer.exe.
#include "DALib/MD5Hash.h"

// remoteserver.dll imports it by the name `Client`.
IClientImpl g_Client;

// Retail: 0x005b0860
extern "C" __declspec(dllexport) IClient* GetClientInterface()
{
    return static_cast<IClient*>(&g_Client);
}

// Retail: 0x005b0870
extern "C" __declspec(dllexport) IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&g_Client);
}
