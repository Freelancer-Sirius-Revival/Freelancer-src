// Writes and reads save files. They are plain text.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#include "SaveGame.h"

#include <cstring>

// Retail: 0x06d48960
bool SaveFileBuffer::Load(const char* path)
{
    FILE* const file = fopen(path, "rt");
    if (file == nullptr)
        return false;
    char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
    fread(magic, 1, sizeof(magic), file);
    if (memcmp(magic, "FLSG", sizeof(magic)) == 0)
    {
        fclose(file);
        return false;
    }

    // In text mode fewer bytes are read than the file has, because CRLF becomes LF.
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    Contents.resize((size_t)size);
    const size_t read = fread(&Contents[0], 1, (size_t)size, file);
    Contents.resize(read);
    fclose(file);
    return true;
}

CSaveGameWriter::CSaveGameWriter()
    : ISave(), File(nullptr)
{
}

// Retail: 0x06d4c310
CSaveGameWriter::~CSaveGameWriter()
{
    // Writes the save when Close was not called.
    Close();
}

bool CSaveGameWriter::Open(const char* path)
{
    File = fopen(path, "wt");
    return File != nullptr;
}

// false when a write failed.
// Retail: 0x06d4eb00
bool CSaveGameWriter::Close()
{
    if (File == nullptr)
        return true;

    const bool complete = !ferror(File);
    const int result = fclose(File);
    File = nullptr;
    return complete && result == 0;
}

// Retail: 0x06ce10f0
FILE* CSaveGameWriter::GetFile() const
{
    return File;
}

// The file must be open for all writers.
// Retail: 0x06d4c260
void CSaveGameWriter::WriteSection(const char* name)
{
    fprintf(File, "\n[%s]\n", name);
}

// Retail: 0x06d4c2e0
void CSaveGameWriter::WriteFloat(const char* key, float value)
{
    fprintf(File, "%s = %g\n", key, (double)value);
}

// Retail: 0x06d4c2c0
void CSaveGameWriter::WriteUInt(const char* key, unsigned int value)
{
    fprintf(File, "%s = %u\n", key, value);
}

// Retail: 0x06d4c2a0
void CSaveGameWriter::WriteInt(const char* key, int value)
{
    fprintf(File, "%s = %d\n", key, value);
}

// Retail: 0x06d4c280
void CSaveGameWriter::WriteString(const char* key, const char* value)
{
    fprintf(File, "%s = %s\n", key, value);
}

// text is a format string. null writes an empty line.
// Retail: 0x06d4c230
void CSaveGameWriter::WriteLine(const char* text)
{
    if (text != nullptr)
        fprintf(File, text);
    fprintf(File, "\n");
}
