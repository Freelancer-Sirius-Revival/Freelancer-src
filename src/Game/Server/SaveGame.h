// CSaveGameWriter writes a save file, SaveFileBuffer reads one. A save is plain text or an FLS1
// file.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#pragma once

#include <windows.h>
#include <cstdio>
#include <string>

#include "Server/ISave.h"

// A file and its contents. The destructor does not close the file.
struct SaveFile // retail: SaveGame
{
    SaveFile();

    void CloseFile();

    // Reads from offset to the end.
    void ReadTail(long offset);

    // Encodes or decodes.
    void Encode();

    FILE* File;
    std::string Contents;
};

struct CSaveGameWriter : public SaveFile, public ISave // retail: SaveGame_Writer
{
public:
    CSaveGameWriter();

    // Calls Close.
    ~CSaveGameWriter();

    // Replaces the file.
    bool Open(const char* path);

    // Encodes the file when [Saves] encrypt_saves is set. false when a write failed.
    bool Close();

    FILE* GetFile() const override;
    void WriteSection(const char* name) override;
    void WriteFloat(const char* key, float value) override;
    void WriteUInt(const char* key, unsigned int value) override;
    void WriteInt(const char* key, int value) override;
    void WriteString(const char* key, const char* value) override;
    void WriteLine(const char* text) override;

private:
    bool ReadBackAndEncode();
    bool RewriteEncoded();

    std::string m_Path;

    CSaveGameWriter(const CSaveGameWriter&);
    CSaveGameWriter& operator=(const CSaveGameWriter&);
};

// An FLS1 file is these four bytes without a terminator and then the encoded text.
constexpr int SAVE_MAGIC_SIZE = 4;
extern const char SERVER_FLS1_MAGIC[SAVE_MAGIC_SIZE + 1];

// Closes the file.
struct SaveFileBuffer : public SaveFile
{
    // Reads the whole file into Contents and decodes it. false when it cannot be opened, and for a
    // file of the form FLSG, which is not supported.
    bool Load(const char* path);

    ~SaveFileBuffer()
    {
        CloseFile();
    }
};

// data[i] ^= (key[i & 3] + i) | 0x80 in 8 bits. The same function encodes and decodes.
void Server_FLS1Transform(char* data, int length);

// The result is a static buffer.
const char* Server_GetAccountsRoot();

// "%02x-%08x": length and CRC of the lower-case name.
void Server_AccountDirName(char* out, const wchar_t* accountName);

// The full path of an account folder, MAX_PATH characters. The folder has the name of
// Server_AccountDirName in multiplayer and the name of the account in single player.
void Server_BuildAccountDir(char* out, const wchar_t* accountName);

// Width 31, polynomial 0x8005, reflected, start value and final XOR 0, bytes swapped at the end.
// Its low 16 bits are the key of the name and password files.
unsigned int Server_AccountCRC(const unsigned char* bytes, unsigned int byteCount);

// The file that was written last.
extern char g_ServerLastSavePath[MAX_PATH];

// Name of the restart save without the extension: [Saves] restart_file_name of
// decomp_extended.ini.
constexpr int RESTART_FILENAME_SIZE = 64;
extern char g_RestartFileName[RESTART_FILENAME_SIZE];
