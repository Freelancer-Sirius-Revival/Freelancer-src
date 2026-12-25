// Writes and reads save files. By default they are plain text; [Saves] encrypt_saves of
// decomp_extended.ini encodes them as FLS1. Both forms load.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#include "SaveGame.h"
#include "Common/DecompExtended.h"

#include <windows.h>
#include <cstring>

char const SERVER_FLS1_MAGIC[SAVE_MAGIC_SIZE + 1] = "FLS1";

// Constants local to this file.
namespace
{
    constexpr int FLS1_KEY_INDEX_MASK = 3;
    constexpr unsigned int FLS1_KEY_HIGH_BIT = 0x80u;
    char const* const FLS1_KEY_STRING =
        "Genesis - In the beginning Yahweh created the heavens and the ea";

    // [Saves] encrypt_saves of decomp_extended.ini
    bool s_EncryptSaves = false;

    const DecompExtended::Key SAVE_GAME_KEYS[] = {
        DecompExtended::Bool("Saves", "encrypt_saves", &s_EncryptSaves, false,
                           DecompExtended::SIDE_SERVER,
                           "Character files (saves, Restart.fl, multiplayer characters) are "
                           "written in the FLS1 cipher, as in the original. Off: they stay plain "
                           "text; both forms load."),
    };

    DecompExtended::Registration s_SaveGameKeysRegistration(SAVE_GAME_KEYS);
} // namespace

void Server_FLS1Transform(char* data, int length)
{
    if (length <= 0)
        return;

    for (int i = 0; i < length; ++i)
    {
        unsigned char const keyByte = (unsigned char)FLS1_KEY_STRING[i & FLS1_KEY_INDEX_MASK];
        unsigned char const mask = (unsigned char)(
            (unsigned char)(keyByte + (unsigned char)i) | FLS1_KEY_HIGH_BIT);
        data[i] = (char)((unsigned char)data[i] ^ mask);
    }
}

// Retail: 0x06d4eac0
SaveFile::SaveFile()
    : File(nullptr), Contents()
{
}

// Retail: 0x06d4eae0
void SaveFile::CloseFile()
{
    if (File != nullptr)
    {
        fclose(File);
        File = nullptr;
    }
}

// In text mode fewer bytes are read than the file has, because CRLF becomes LF.
// Retail: 0x06d48960
void SaveFile::ReadTail(long offset)
{
    fseek(File, 0, SEEK_END);
    long const size = ftell(File) - offset;
    fseek(File, offset, SEEK_SET);
    Contents.resize((size_t)size);
    size_t const read = fread(&Contents[0], 1, (size_t)size, File);
    Contents.resize(read);
}

// Retail: 0x06d48b60
void SaveFile::Encode()
{
    int const length = (int)Contents.size();
    Server_FLS1Transform(&Contents[0], length);
}

bool SaveFileBuffer::Load(char const* path)
{
    File = fopen(path, "rt");
    if (File == nullptr)
        return false;
    char magic[SAVE_MAGIC_SIZE] = { 0, 0, 0, 0 };
    fread(magic, 1, sizeof(magic), File);
    if (memcmp(magic, "FLSG", sizeof(magic)) == 0)
    {
        CloseFile();
        return false;
    }
    if (memcmp(magic, SERVER_FLS1_MAGIC, sizeof(magic)) == 0)
    {
        // The encoded text is read without the conversion of line ends.
        CloseFile();
        File = fopen(path, "rb");
        if (File == nullptr)
            return false;
        ReadTail(SAVE_MAGIC_SIZE);
        Encode();
    }
    else
    {
        ReadTail(0);
    }
    CloseFile();
    return true;
}

CSaveGameWriter::CSaveGameWriter()
    : SaveFile(), ISave(), m_Path()
{
}

// Retail: 0x06d4c310
CSaveGameWriter::~CSaveGameWriter()
{
    // Writes the save when Close was not called.
    Close();
}

bool CSaveGameWriter::Open(char const* path)
{
    m_Path = path;
    // Close reads the file through the same handle. Text mode turns CRLF into LF, so an encoded
    // save contains only LF.
    File = fopen(path, "w+t");
    return File != nullptr;
}

// false when a write failed.
// Retail: 0x06d4eb00
bool CSaveGameWriter::Close()
{
    if (File == nullptr)
        return true;

    bool const complete = !ferror(File) && (!s_EncryptSaves || ReadBackAndEncode());
    int const result = fclose(File);
    File = nullptr;
    if (!complete || result != 0)
        return false;
    return !s_EncryptSaves || RewriteEncoded();
}

// Retail: 0x06d53b90
bool CSaveGameWriter::ReadBackAndEncode()
{
    if (fflush(File) != 0 || fseek(File, 0, SEEK_END) != 0)
        return false;
    long const size = ftell(File);
    if (size < 0 || fseek(File, 0, SEEK_SET) != 0)
        return false;

    Contents.resize((size_t)size);
    size_t const got = fread(&Contents[0], 1, (size_t)size, File);
    if (ferror(File))
        return false;
    Contents.resize(got);
    Encode();
    return true;
}

bool CSaveGameWriter::RewriteEncoded()
{
    FILE* const output = fopen(m_Path.c_str(), "wb");
    if (output == nullptr)
        return false;

    bool const complete = fwrite(SERVER_FLS1_MAGIC, 1, SAVE_MAGIC_SIZE, output) == SAVE_MAGIC_SIZE &&
                          fwrite(Contents.data(), 1, Contents.size(), output) == Contents.size();
    int const result = fclose(output);
    return complete && result == 0;
}

// Retail: 0x06ce10f0
FILE* CSaveGameWriter::GetFile() const
{
    return File;
}

// The file must be open for all writers.
// Retail: 0x06d4c260
void CSaveGameWriter::WriteSection(char const* name)
{
    fprintf(File, "\n[%s]\n", name);
}

// Retail: 0x06d4c2e0
void CSaveGameWriter::WriteFloat(char const* key, float value)
{
    fprintf(File, "%s = %g\n", key, (double)value);
}

// Retail: 0x06d4c2c0
void CSaveGameWriter::WriteUInt(char const* key, unsigned int value)
{
    fprintf(File, "%s = %u\n", key, value);
}

// Retail: 0x06d4c2a0
void CSaveGameWriter::WriteInt(char const* key, int value)
{
    fprintf(File, "%s = %d\n", key, value);
}

// Retail: 0x06d4c280
void CSaveGameWriter::WriteString(char const* key, char const* value)
{
    fprintf(File, "%s = %s\n", key, value);
}

// text is a format string. null writes an empty line.
// Retail: 0x06d4c230
void CSaveGameWriter::WriteLine(char const* text)
{
    if (text != nullptr)
        fprintf(File, text);
    fprintf(File, "\n");
}
