// CSaveGameWriter writes a save file, SaveFileBuffer reads one. A save is plain text.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#pragma once

#include <windows.h>
#include <cstdio>
#include <string>

#include "Server/ISave.h"

struct CSaveGameWriter : public ISave // retail: SaveGame_Writer
{
public:
    CSaveGameWriter();

    // Calls Close.
    ~CSaveGameWriter();

    // Replaces the file.
    bool Open(const char* path);

    // false when a write failed.
    bool Close();

    FILE* GetFile() const override;
    void WriteSection(const char* name) override;
    void WriteFloat(const char* key, float value) override;
    void WriteUInt(const char* key, unsigned int value) override;
    void WriteInt(const char* key, int value) override;
    void WriteString(const char* key, const char* value) override;
    void WriteLine(const char* text) override;

    FILE* File;

private:
    CSaveGameWriter(const CSaveGameWriter&);
    CSaveGameWriter& operator=(const CSaveGameWriter&);
};

// The form of a file is in its first four bytes.
constexpr int SAVE_MAGIC_SIZE = 4;

struct SaveFileBuffer // retail: SaveGame
{
    // Reads the whole file into Contents. false when it cannot be opened, and for a file of the form
    // FLSG, which is not supported.
    bool Load(const char* path);

    std::string Contents;
};

// File name of the restart save, with ".fl": [Saves] restart_file_name of decomp_extended.ini.
std::string Server_RestartFileName();
