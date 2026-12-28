// The folders of the accounts and the names of the files in them.
#pragma once

#include <string>

// The result is a static buffer.
char const* Server_GetAccountsRoot();

// "%02x-%08x": length and CRC of the lower-case name. For the folder of an account and the file of
// a character.
std::string Server_HashedName(wchar_t const* name);

// The file of a character, with ".fl".
std::string Server_CharacterFileName(wchar_t const* characterName);

// The full path of an account folder, MAX_PATH characters. The folder has the name of
// Server_HashedName in multiplayer and the name of the account in single player.
void Server_BuildAccountDir(char* out, wchar_t const* accountName);

// Width 31, polynomial 0x8005, reflected, start value and final XOR 0, bytes swapped at the end.
// Its low 16 bits are the key of the name and password files.
unsigned int Server_AccountCRC(unsigned char const* bytes, unsigned int byteCount);

// The key of the "name" file of an account folder.
unsigned short Server_AccountNameFileXorKey();

// Reads and decodes the "name" file of an account folder, at most 1024 characters. false when it
// cannot be opened.
bool Server_ReadAccountNameFile(char const* accountDir, std::wstring& outName);
