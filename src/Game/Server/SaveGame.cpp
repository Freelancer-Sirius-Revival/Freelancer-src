// The writer that serialises a character to a save file (CSaveGameWriter, which prints ini
// sections and keys) and the "FLS1" container used by default in both game modes.
//
// Retail: Server.dll, classes SaveGame and SaveGame_Writer.

#include "SaveGame.h"
#include "Common/DecompExtended.h"

#include <windows.h>
#include <cstring>

// Four bytes, with no trailing newline in the file.
char const SERVER_FLS1_MAGIC[5] = "FLS1";

// Constants local to this file.
namespace
{
    // The encoder indexes it with `i & 3`, so only "Gene" is ever reachable; the whole
    // literal is kept as the original has it.
    char const* const FLS1_KEY_STRING =
        "Genesis - In the beginning Yahweh created the heavens and the ea";

    // RewriteEncoded replaces the plain text save with its FLS1 form ([Saves]
    // encrypt_saves); off, the plain text file stays.
    bool s_EncryptSaves = false;

    const DecompExtended::Key SAVE_GAME_KEYS[] = {
        DecompExtended::Bool("Saves", "encrypt_saves", &s_EncryptSaves, false,
                           DecompExtended::SIDE_SERVER,
                           "Character files (saves, Restart.fl, multiplayer characters) are "
                           "written in the FLS1 cipher. Off: they stay plain text; both forms "
                           "load."),
    };

    DecompExtended::Registration s_SaveGameKeysRegistration(SAVE_GAME_KEYS);
} // namespace

void Server_FLS1Transform(char* data, int length) {
    // The length test is signed, so a negative or zero length does nothing.
    if (length <= 0)
        return;

    for (int i = 0; i < length; ++i) {
        unsigned char const keyByte = (unsigned char)FLS1_KEY_STRING[i & 3];
        // 8-bit add that wraps; the forced top bit keeps the mask non-zero.
        unsigned char const mask = (unsigned char)(
            (unsigned char)(keyByte + (unsigned char)i) | 0x80u);
        data[i] = (char)((unsigned char)data[i] ^ mask);
    }
}

// ---------------------------------------------------------------------------
// CSaveGame, the { FILE*, std::string } pair.
// ---------------------------------------------------------------------------

// Retail: 0x06d4eac0
CSaveGame::CSaveGame()
    : File(nullptr), Contents() {
}

// Retail: 0x06d4eae0
void CSaveGame::CloseFile() {
    if (File != nullptr) {
        fclose(File);
        File = nullptr;
    }
}

// Keeps the byte count actually read, which can shrink in text mode as CRLF becomes LF.
// Retail: 0x06d48960
void CSaveGame::ReadTail(long offset) {
    fseek(File, 0, SEEK_END);
    long const size = ftell(File) - offset;
    fseek(File, offset, SEEK_SET);
    Contents.resize((size_t)size);
    size_t const read = fread(&Contents[0], 1, (size_t)size, File);
    Contents.resize(read);
}

// The same in-place transform decodes a loaded save and encodes a new one.
// Retail: 0x06d48b60
void CSaveGame::Encode() {
    // When the buffer is empty, the signed length test stops before any access.
    int const length = (int)Contents.size();
    Server_FLS1Transform(&Contents[0], length);
}

// ---------------------------------------------------------------------------
// CSaveGameWriter
// ---------------------------------------------------------------------------

CSaveGameWriter::CSaveGameWriter()
    : CSaveGame(), ISave(), m_Path() {
    // The path is set in Open().
}

// Retail: 0x06d4c310
CSaveGameWriter::~CSaveGameWriter() {
    // If the FILE* is still set, the same encode-and-rewrite as Close().
    Close();
}

bool CSaveGameWriter::Open(char const* inPath) {
    // No null test on inPath; all callers pass a local buffer.
    m_Path = inPath;
    // "w+t": the "+" lets Close() read the file back through this handle; the "t"
    // means the CRLFs the text write produces collapse on read-back, so the encoded
    // bytes are LF-only, as the original's saves are (newplayer.fl, encoded offline,
    // has CRLF).
    File = fopen(inPath, "w+t");
    return File != nullptr;
}

// Only publish a character save after the last buffered write succeeds.
// Retail: 0x06d4eb00
bool CSaveGameWriter::Close() {
    if (File == nullptr)
        return true;

    bool const complete = !ferror(File) && (!s_EncryptSaves || ReadBackAndEncode());
    int const result = fclose(File);
    File = nullptr;
    if (!complete || result != 0)
        return false;
    return !s_EncryptSaves || RewriteEncoded();
}

// Text mode translates CRLF to LF. Encode only the bytes read, not the on-disk size.
// Retail: 0x06d53b90
bool CSaveGameWriter::ReadBackAndEncode() {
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

bool CSaveGameWriter::RewriteEncoded() {
    FILE* const output = fopen(m_Path.c_str(), "wb");
    if (output == nullptr)
        return false;

    bool const complete = fwrite(SERVER_FLS1_MAGIC, 1, 4, output) == 4 &&
                          fwrite(Contents.data(), 1, Contents.size(), output) == Contents.size();
    int const result = fclose(output);
    return complete && result == 0;
}

// The original shares this body with CPlayerGroup::GetID.
// Retail: 0x06ce10f0
FILE* CSaveGameWriter::GetFile() const {
    return File;
}

// None of the six writers tests the FILE*: both callers (PlayerData::SerializeToFile,
// PlayerData::CreateNewCharacter) only write after a successful Open.
// Retail: 0x06d4c260
void CSaveGameWriter::WriteSection(char const* name) {
    fprintf(File, "\n[%s]\n", name);
}

// Retail: 0x06d4c2e0
void CSaveGameWriter::WriteFloat(char const* key, float value) {
    // Widened to double for %g.
    fprintf(File, "%s = %g\n", key, (double)value);
}

// Retail: 0x06d4c2c0
void CSaveGameWriter::WriteUInt(char const* key, unsigned int value) {
    fprintf(File, "%s = %u\n", key, value);
}

// Retail: 0x06d4c2a0
void CSaveGameWriter::WriteInt(char const* key, int value) {
    fprintf(File, "%s = %d\n", key, value);
}

// The method Server_WriteCostume calls.
// Retail: 0x06d4c280
void CSaveGameWriter::WriteString(char const* key, char const* value) {
    fprintf(File, "%s = %s\n", key, value);
}

// A null line still writes a newline. Otherwise the supplied text is the format string.
// Retail: 0x06d4c230
void CSaveGameWriter::WriteLine(char const* text) {
    // Passes the caller's string as the format string (no "%s"), skipped when null,
    // then a newline.
    if (text != nullptr)
        fprintf(File, text);
    fprintf(File, "\n");
}
