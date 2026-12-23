// second_player_module.cpp -- A DLL with the file name freelancer.exe for second_player.exe.
// remoteserver.dll imports the client object g_Client from freelancer.exe. This DLL exports
// memory under that name, and second_player.exe constructs its client object there before it
// loads remoteserver.dll.

extern "C" __declspec(dllexport) alignas(16) unsigned char g_Client[256] = {};
