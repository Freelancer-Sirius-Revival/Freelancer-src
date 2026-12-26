// INIReader, the reader of ini files in text and binary (BINI) form, with the file mapping and the
// line parser below it. docs/ini/parsers.md has the grammar and the rules.
//
// Retail: Common.dll, Common\Ini.cpp.

#pragma once

#include "Exports.h"

#include "Math/Math3D.h"

#include <cmath>
#include <string>

#include "Common/VectorOps.h"

#include "Common/StringCache.h"

#pragma pack(push, 1)
// The records of a BINI file: file header, section and value. After a value stand its ParamCount
// parameters.
struct BINI_Header
{
    unsigned int Magic;
    unsigned int Version;
    unsigned int StringTableOffset;
};

struct BINI_Block
{
    unsigned short NameOffset;
    unsigned short ValueCount;
};

struct BINI_Value
{
    unsigned short NameOffset;
    unsigned char ParamCount;
};

enum BiniParamType : unsigned char
{
    BINI_PARAM_BYTE = 0,
    BINI_PARAM_INT = 1,
    BINI_PARAM_FLOAT = 2,
    BINI_PARAM_STRING = 3, // offset into the string table
};

struct BiniParam
{
    BiniParamType Type;
    union
    {
        unsigned char Byte;
        int IntValue;
        float FloatValue;
        unsigned int StringOffset;
    };
};
#pragma pack(pop)

// As in winnt.h, so that this header does not need <windows.h>.
typedef void* HANDLE;

// A read-only view of a file, or of a copy of a memory buffer. m_FileHandle is INVALID_HANDLE_VALUE
// for a buffer.
struct COMMON_API FileMap
{
    FileMap();
    ~FileMap();

    FileMap(const FileMap&) = delete;
    FileMap& operator=(const FileMap&) = delete;

    bool Open(const char* path);  // retail: open
    bool OpenMemory(const void* buffer, unsigned int bytes);  // retail: open_memory
    void Close();  // retail: close
    void Seek(unsigned int pos);  // retail: seek
    unsigned int Tell() const;  // retail: tell
    bool Eof() const;  // retail: eof
    unsigned int GetFileLength() const;  // retail: get_file_length
    const char* GetFileName() const;  // retail: get_file_name
    // Moves the read position. bytes is reduced to what is left of the file.
    void* RequestPointer(unsigned int& bytes);  // retail: request_pointer
    unsigned int Read(void* dest, unsigned int bytes);  // retail: read
    bool ReadPtr(const BINI_Header*& out);  // retail: read_ptr
    bool ReadPtr(const BINI_Block*& out);  // retail: read_ptr
    bool ReadPtr(const BINI_Value*& out);  // retail: read_ptr
    // Moves the view and the handles to other, which must be closed.
    void HandoffTo(FileMap& other);  // retail: handoff_to

    // Without a view Tell returns 0, GetCursor the position.
    char* GetView() const { return m_View; }
    unsigned int GetCursor() const { return m_Cursor; }

protected:
    std::string m_FileName;
    HANDLE m_FileHandle;
    HANDLE m_MappingHandle;
    char* m_View;
    unsigned int m_Size;
    unsigned int m_Cursor;
};

// One line of text with a read position.
struct COMMON_API LineParser32
{
    static constexpr unsigned int MAX_CHARS = 0x3ff;

    LineParser32();

    void Clear();  // retail: clear
    void Set(const char* text, unsigned int count);  // retail: set
    bool Whitespace(char ch) const;  // retail: whitespace
    void SkipWhite();  // retail: skip_white
    char GetChar() const;  // retail: get_char
    bool SkipChar(char ch);  // retail: skip_char
    int FindChar(char ch) const;  // retail: find_char
    unsigned int ReadString(char* dest, const char* terminators);  // retail: read_string
    bool TerminateLine(char ch);  // retail: terminate_line
    unsigned int FetchString(char* dest, unsigned int endPos);  // retail: fetch_string
    unsigned int ReadTerminator(char* dest, char term);  // retail: read_terminator
    unsigned int ReadTerminator2(char* dest, char termA, char termB);  // retail: read_terminator2

private:
    char m_Buffer[MAX_CHARS + 1];
    unsigned int m_Length;
    unsigned int m_Position;
};

// A text file read line by line. LineNum is 0 before the first line.
struct COMMON_API TextFile32 : public FileMap
{
    TextFile32();
    ~TextFile32();

    unsigned int GetLineNum() const;  // retail: get_line_num
    bool ReadLine(LineParser32& line);  // retail: read_line

    unsigned int LineNum;
};

// Decomp-only. Why a name in a file gives no warning although the checking reader does not ask for
// it.
enum UnreadReason
{
    READ_ELSEWHERE,  // another reader of the same file uses it
    READ_NOWHERE,    // it is in a file of the original game and nothing uses it
};

inline constexpr const char* EVERY_SECTION = nullptr;
inline constexpr const char* WHOLE_SECTION = nullptr;

// Decomp-only. One row for INIReader::WarnUnknownNames. The reason is only for the person who reads
// the table.
//   {READ_NOWHERE, "Explosion", "strength"}          a key
//   {READ_ELSEWHERE, EVERY_SECTION, "LODranges"}     a key in any section
//   {READ_ELSEWHERE, "Debris", WHOLE_SECTION}        a section that the reader skips
//   {READ_ELSEWHERE, EVERY_SECTION, WHOLE_SECTION}   no warnings about sections
struct UnreadName
{
    UnreadReason Reason;
    const char* Section;
    const char* Key;
};

// Reads sections, values and parameters of a text file or a BINI file.
class INIReader  // retail: INI_Reader
{
    static const unsigned int NAME_CHARS = 0x400;

public:
    // A saved read position. For a BINI file only Cursor and BiniReader are set.
    struct State
    {
        struct Text
        {
            int LineNum;
            char Header[NAME_CHARS];
            char ValueName[NAME_CHARS];
            char ValueParams[NAME_CHARS];
        };
        // Offsets into the file, negative for "none".
        struct Bini
        {
            int BlockOffset;
            short ValueIndex;
            int ValueOffset;
            int ParamsOffset;
        };

        unsigned int Cursor;
        union
        {
            Text TextReader;
            Bini BiniReader;
        };
    };

    COMMON_API INIReader();
    COMMON_API ~INIReader();

    COMMON_API bool Open(const char* path, bool fatal);  // retail: open
    COMMON_API bool OpenMemory(const char* buffer, unsigned int bytes);  // retail: open_memory
    COMMON_API void Close();  // retail: close
    COMMON_API void Reset();  // retail: reset
    COMMON_API void Seek(unsigned int pos);  // retail: seek
    COMMON_API unsigned int Tell() const;  // retail: tell
    COMMON_API int GetLineNum() const;  // retail: get_line_num

    COMMON_API bool ReadHeader();  // retail: read_header
    COMMON_API bool ReadValue();  // retail: read_value
    COMMON_API bool FindHeader(const char* name);  // retail: find_header
    COMMON_API bool IsHeader(const char* name) const;  // retail: is_header
    COMMON_API bool IsValue(const char* name) const;  // retail: is_value
    COMMON_API bool IsEnd() const;  // retail: is_end

    COMMON_API const char* GetHeaderPtr() const;  // retail: get_header_ptr
    COMMON_API const char* GetNamePtr() const;  // retail: get_name_ptr
    COMMON_API const char* GetFileName() const;  // retail: get_file_name
    COMMON_API const char* GetLinePtr();  // retail: get_line_ptr

    COMMON_API unsigned int GetNumParameters() const;  // retail: get_num_parameters
    COMMON_API bool IsValueEmpty(unsigned int index) const;  // retail: is_value_empty
    COMMON_API bool GetValueBool(unsigned int index) const;  // retail: get_value_bool
    COMMON_API int GetValueInt(unsigned int index) const;  // retail: get_value_int
    COMMON_API double GetValueFloat(unsigned int index);  // retail: get_value_float
    COMMON_API const char* GetValueString(unsigned int index);  // retail: get_value_string
    // All parameters as one text, separated by ", " in a BINI file.
    COMMON_API const char* GetValueString();  // retail: get_value_string
    COMMON_API const wchar_t* GetValueWstring();  // retail: get_value_wstring
    // As GetValueFloat.
    COMMON_API double ValueNum(unsigned int index);  // retail: value_num
    // Three values in a row, starting with the one at first.
    COMMON_API Vector GetVector(unsigned int first = 0);  // retail: get_vector

    COMMON_API void GetState(State& out) const;  // retail: get_state
    COMMON_API void SetState(const State& in);  // retail: set_state
    COMMON_API bool IsNumber(const char* candidate) const;  // retail: is_number

    // Decomp-only. Call it after Open; it applies until Close. The log names each section for which
    // no IsHeader call was true, and each key for which no IsValue call was true, before the next
    // one is read, except for the names in the table. When several readers read a file, only one of
    // them warns about sections.
    void WarnUnknownNames() { WarnUnknownNames(nullptr, 0); }
    template <unsigned int COUNT>
    void WarnUnknownNames(const UnreadName (&names)[COUNT]) { WarnUnknownNames(names, COUNT); }
    COMMON_API void WarnUnknownNames(const UnreadName* names, unsigned int count);
    // Decomp-only. For a section or key that was recognised without IsHeader or IsValue.
    COMMON_API void AcceptName();

private:
    // The size of the buffer for all parameters of a BINI value. Longer texts are cut.
    static const unsigned int JOIN_CHARS = 0x1000;

    // A BINI file with the current section, value and parameters.
    struct BiniFile : public FileMap
    {
        void Init(const BINI_Header& header);
        const char* FormatParam(unsigned int index);
        const BiniParam* FindParam(unsigned int index) const;
        const char* String(unsigned int offset) const;
        const char* JoinParams();                           // separated by ", "
        const char* SectionNickname() const;                // empty without one

        friend class INIReader;

    private:
        const BINI_Header* m_FileHeader = nullptr;
        const char* m_StringBase = nullptr;
        const BINI_Block* m_Block = nullptr;
        short m_ValueIndex = 0;
        const BINI_Value* m_Value = nullptr;
        const BiniParam* m_Params = nullptr;  // m_Value->ParamCount entries
        char m_Joined[JOIN_CHARS] = {};
    };

    bool ReadTextHeader();
    bool ReadTextValue();
    bool ReadBiniHeader();
    bool ReadBiniValue();
    void CheckLastName();
    void WarnUnknownName(const char* key);

    TextFile32 m_Text;
    char m_Header[NAME_CHARS] = {};
    char m_ValueName[NAME_CHARS] = {};
    char m_ValueParams[NAME_CHARS] = {};
    wchar_t m_ValueWide[NAME_CHARS] = {};
    BiniFile m_Bini;
    bool m_BiniFlag = false;

    // For WarnUnknownNames. m_LastName* are about the section or key that was read last.
    bool m_WarnUnknownNames = false;
    const UnreadName* m_UnreadNames = nullptr;
    unsigned int m_UnreadNameCount = 0;
    bool m_LastNameIsKey = false;
    mutable bool m_LastNameAccepted = true;
    unsigned int m_UnknownNames = 0;
};
