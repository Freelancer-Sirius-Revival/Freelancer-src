// The INI parser: the lexer, the list of sections and keys, and the "ProfileParser" and
// "ProfileParser2" components that serve them. The manager in DACOM.cpp loads DACOM.INI with it.
//
// Retail: dacom.dll, the profile parser code.

#include "DACOMInternal.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "LuaProfile/LuaProfile.h"
#include "Decomp/MsvcrtCompat.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string>
#include <vector>

// Types and helpers local to this file.
namespace
{
    constexpr int KEY_VALUE_SEPARATOR_LENGTH = 3;
    // The longest key, value or section name, terminator included.
    constexpr int PHRASE_MAX_LENGTH = 0x400;

    // ---------------------------------------------------------------------------------------
    // INI database (the built-in profile parser's storage)

    struct INIKeyValue
    {
        std::string Key;
        std::string Value;
        bool HasValue; // false for a line without '='

        // Null for a line without '='.
        const char* GetValue() const { return HasValue ? Value.c_str() : nullptr; }
    };

    // A section and its lines in file order. Its address is the section handle of IProfileParser.
    class INISection
    {
    public:
        // Retail: 0x065b10b0
        explicit INISection(const char* nameIn) : Name(nameIn) {}

        // Retail: 0x065b11c0
        void AddKey(const char* key, const char* value)
        {
            Keys.push_back({key, value != nullptr ? value : "", value != nullptr});
        }

        // lineNumber starts at 1. A line that does not fit is cut.
        // Retail: 0x065b1230
        bool GetLine(int lineNumber, unsigned int bufferSize, char* buffer) const
        {
            const INIKeyValue* const pair = FindLine(lineNumber);
            if (pair == nullptr)
                return false;
            if (pair->HasValue)
                _snprintf(buffer, bufferSize, "%s = %s", pair->Key.c_str(), pair->Value.c_str());
            else
                strncpy(buffer, pair->Key.c_str(), bufferSize);
            buffer[bufferSize - 1] = '\0';
            return true;
        }

        // Retail: 0x065b12a0
        int GetLineLength(int lineNumber) const
        {
            const INIKeyValue* const pair = FindLine(lineNumber);
            if (pair == nullptr)
                return 0;
            const int keyLength = (int)pair->Key.size();
            return pair->HasValue ? keyLength + KEY_VALUE_SEPARATOR_LENGTH + (int)pair->Value.size() : keyLength;
        }

        // The first key with the name, in upper or lower case. A key without a value gives "".
        // Retail: 0x065b1300
        bool GetValue(const char* key, unsigned int bufferSize, char* buffer) const
        {
            const INIKeyValue* const pair = FindKey(key);
            if (pair == nullptr)
                return false;
            strncpy(buffer, pair->Value.c_str(), bufferSize);
            buffer[bufferSize - 1] = '\0';
            return true;
        }

        // Retail: 0x065b1380
        int GetValueLength(const char* key) const
        {
            const INIKeyValue* const pair = FindKey(key);
            return pair != nullptr ? (int)pair->Value.size() : 0;
        }

        std::string Name;
        std::vector<INIKeyValue> Keys;

    private:
        const INIKeyValue* FindLine(int lineNumber) const
        {
            return lineNumber >= 1 && lineNumber <= (int)Keys.size() ? &Keys[lineNumber - 1] : nullptr;
        }

        const INIKeyValue* FindKey(const char* key) const
        {
            for (const INIKeyValue& pair : Keys)
            {
                if (_stricmp(pair.Key.c_str(), key) == 0)
                    return &pair;
            }
            return nullptr;
        }
    };

    enum INIToken : int
    {
        INI_TOKEN_WORD = 0,
        INI_TOKEN_INCLUDE = 1,
        INI_TOKEN_OPEN_BRACKET = 2,
        INI_TOKEN_CLOSE_BRACKET = 3,
        INI_TOKEN_EQUALS = 4,
        INI_TOKEN_OVERFLOW = 100,
        INI_TOKEN_NEWLINE = 0x65,
        INI_TOKEN_END = 0x66,
    };

    class INILexer
    {
    public:
        // Retail: 0x065b1b40
        INILexer() { Reset(); }

        INILexer(const INILexer&) = delete;
        INILexer& operator=(const INILexer&) = delete;

        // Retail: 0x065b1b80
        bool LoadFile(const char* path)
        {
            FILE* file = fopen(path, "rb");
            if (file == nullptr)
                return false;
            fseek(file, 0, SEEK_END);
            const long fileSize = ftell(file);
            fseek(file, 0, SEEK_SET);
            m_Buffer.resize((size_t)fileSize);
            const bool complete = fread(m_Buffer.data(), 1, m_Buffer.size(), file) == m_Buffer.size();
            fclose(file);
            Reset();
            return complete;
        }

        // Retail: 0x065b1c30
        void LoadBuffer(const char* source, unsigned int sourceSize)
        {
            m_Buffer.assign(source, source + sourceSize);
            Reset();
        }

        // Retail: 0x065b1f70
        int Next()
        {
            return Scan();
        }

        // m_Current is -1 at the end.
        void Advance()
        {
            if (m_Position < m_Buffer.size())
                m_Current = (signed char)m_Buffer[m_Position++];
            else
                m_Current = -1;
        }

        const char* GetText() const { return m_Text; }
        int GetLength() const { return m_Length; }

    private:
        char m_Text[0x400];
        int m_Length;

        // Starts with a line end, as if one came before the text.
        // Retail: 0x065b1ca0
        void Reset()
        {
            m_Length = 0;
            m_Current = '\n';
            m_Position = 0;
        }

        // Retail: 0x065b1c90
        void TerminateText() { m_Text[m_Length] = '\0'; }

        int SingleCharToken(int token)
        {
            m_Text[0] = (char)m_Current;
            ++m_Length;
            TerminateText();
            Advance();
            return token;
        }

        // Skips spaces and comments. Line ends are tokens, since they end keys and values.
        // Retail: 0x065b1cc0
        int Scan()
        {
            m_Length = 0;
            for (;;)
            {
                switch (m_Current)
                {
                case -1:
                    return INI_TOKEN_END;
                case '\t':
                case '\r':
                case ' ':
                    Advance();
                    continue;
                case ';':
                    while (m_Current != '\n' && m_Current != -1)
                        Advance();
                    continue;
                case '\n':
                    return SingleCharToken(INI_TOKEN_NEWLINE);
                case '[':
                    return SingleCharToken(INI_TOKEN_OPEN_BRACKET);
                case ']':
                    return SingleCharToken(INI_TOKEN_CLOSE_BRACKET);
                case '=':
                    return SingleCharToken(INI_TOKEN_EQUALS);
                default:
                    break;
                }

                // A word ends at a delimiter, at a NUL byte (strchr finds the terminator) or at
                // the end. A word that does not fit is skipped.
                bool fits = true;
                do
                {
                    if (m_Length < (int)sizeof(m_Text) - 1)
                    {
                        m_Text[m_Length] = (char)m_Current;
                        ++m_Length;
                    }
                    else
                        fits = false;
                    Advance();
                } while (std::strchr(" \r\n\t[];=", m_Current) == nullptr && m_Current != -1);
                TerminateText();
                if (!fits)
                    return INI_TOKEN_OVERFLOW;
                return _stricmp(m_Text, "@include") == 0 ? INI_TOKEN_INCLUDE : INI_TOKEN_WORD;
            }
        }

        std::vector<char> m_Buffer;
        size_t m_Position; // of the character after m_Current
        int m_Current;
    };

    // Sections are sorted by name; new keys go to m_CurrentSection.
    class INIDatabase
    {
    public:
        // Retail: 0x065b13e0
        INIDatabase() : m_CurrentSection(nullptr) {}

        INIDatabase(const INIDatabase&) = delete;
        INIDatabase& operator=(const INIDatabase&) = delete;

        // A null path empties the database.
        // Retail: 0x065b1480
        bool LoadFile(const char* path)
        {
            Clear();
            if (path == nullptr)
                return true;
            return ParseFile(path);
        }

        // Retail: 0x065b14b0
        bool LoadBuffer(const char* source, unsigned int sourceSize)
        {
            Clear();
            if (source == nullptr)
                return true;
            return ParseBuffer(source, sourceSize);
        }

        // Retail: 0x065b14f0
        void Clear()
        {
            Sections.clear();
            m_CurrentSection = nullptr;
        }

        // Retail: 0x065b1570
        INISection* FindSection(const char* name)
        {
            for (INISection& section : Sections)
            {
                if (_stricmp(section.Name.c_str(), name) == 0)
                    return &section;
            }
            return nullptr;
        }

        // Retail: 0x065b1560
        static INISection* SectionFromHandle(void* handle) { return static_cast<INISection*>(handle); }

        std::list<INISection> Sections;

    private:
        // Sections with the same name are all kept, in file order; FindSection returns the first.
        // Retail: 0x065b15c0
        INISection* AddSection(const char* name)
        {
            std::list<INISection>::iterator position = Sections.begin();
            while (position != Sections.end() && _stricmp(position->Name.c_str(), name) <= 0)
                ++position;
            return &*Sections.emplace(position, name);
        }

        // Joins words with spaces until stopToken or the end of the line. INI_TOKEN_OVERFLOW when
        // they do not fit.
        // Retail: 0x065b1650
        static int ReadPhrase(INILexer& lexer, int stopToken, std::string* out)
        {
            out->clear();
            for (;;)
            {
                const int token = lexer.Next();
                if (token == INI_TOKEN_END)
                    return INI_TOKEN_NEWLINE;
                if (token == INI_TOKEN_OVERFLOW || token == INI_TOKEN_NEWLINE || token == stopToken)
                    return token;
                if ((int)out->size() + lexer.GetLength() + 1 >= PHRASE_MAX_LENGTH - 1)
                    return INI_TOKEN_OVERFLOW;
                if (!out->empty())
                    *out += ' ';
                // A word can start with a NUL byte. It ends the phrase, but counts for the length.
                out->append(lexer.GetText(), (size_t)lexer.GetLength());
            }
        }

        // A file that is being parsed is not parsed again, so that an "@include" of itself ends.
        // Retail: 0x065b16f0
        bool ParseFile(const char* path)
        {
            char fullPath[MAX_PATH];
            if (_fullpath(fullPath, path, sizeof(fullPath)) == nullptr)
                return false;
            for (const std::string& openFile : m_OpenFiles)
            {
                if (_stricmp(openFile.c_str(), fullPath) == 0)
                {
                    WarnSyntax(path, "the file includes itself; the @include is skipped");
                    return false;
                }
            }
            INILexer lexer;
            if (!lexer.LoadFile(path))
                return false;
            m_OpenFiles.push_back(fullPath);
            const bool parsed = Parse(lexer, path);
            m_OpenFiles.pop_back();
            return parsed;
        }

        // Retail: 0x065b1760
        bool ParseBuffer(const char* source, unsigned int sourceSize)
        {
            INILexer lexer;
            lexer.LoadBuffer(source, sourceSize);
            return Parse(lexer, "(local buffer)");
        }

        static void WarnSyntax(const char* sourceName, const char* problem)
        {
            char message[FDUMP_TEXT_SIZE];
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                    FormatFdumpText(message, "DACOM: INI '%s': %s\n", sourceName, problem));
        }

        // value is null for a line without '='.
        void AddKey(const std::string& firstWord, const std::string& otherWords, const char* value,
                    const char* sourceName)
        {
            if (m_CurrentSection == nullptr)
            {
                WarnSyntax(sourceName, "a key before the first section is skipped");
                return;
            }
            std::string key = firstWord;
            if (otherWords.c_str()[0] != '\0')
                key = key + ' ' + otherWords.c_str();
            m_CurrentSection->AddKey(key.c_str(), value);
        }

        // False when no file name follows "@include".
        bool ParseInclude(INILexer& lexer, const char* sourceName)
        {
            char drive[0x100];
            char directory[0x100];
            char fileName[0x104];
            char extension[0x104];
            char line[0xc04];
            if (lexer.Next() != INI_TOKEN_WORD)
                return false;
            _splitpath(lexer.GetText(), drive, directory, fileName, extension);
            if (drive[0] == '\0' && directory[0] != '\\')
            {
                // Relative to the file that includes it.
                _splitpath(sourceName, drive, directory, fileName, extension);
                sprintf(line, "%s%s%s", drive, directory, lexer.GetText());
            }
            else
            {
                std::strcpy(line, lexer.GetText());
            }
            ParseFile(line); // a missing file is not an error
            lexer.Advance();
            return true;
        }

        // An included file continues the current section and can start others for the lines after
        // it.
        // Retail: 0x065b17d0
        bool Parse(INILexer& lexer, const char* sourceName)
        {
            std::string first;
            std::string tail;
            std::string value;

            int token = lexer.Next();
            while (token != INI_TOKEN_END)
            {
                switch (token)
                {
                case INI_TOKEN_WORD:
                {
                    first = lexer.GetText();
                    const int tailResult = ReadPhrase(lexer, INI_TOKEN_EQUALS, &tail);
                    if (tailResult == INI_TOKEN_EQUALS)
                    {
                        if (ReadPhrase(lexer, INI_TOKEN_NEWLINE, &value) != INI_TOKEN_NEWLINE)
                        {
                            WarnSyntax(sourceName, "a value does not end at the line end");
                            return false;
                        }
                        AddKey(first, tail, value.c_str(), sourceName);
                    }
                    else if (tailResult == INI_TOKEN_NEWLINE)
                    {
                        AddKey(first, tail, nullptr, sourceName);
                    }
                    else
                    {
                        WarnSyntax(sourceName, "a key is followed by neither '=' nor the line end");
                        return false;
                    }
                    break;
                }
                case INI_TOKEN_INCLUDE:
                    if (!ParseInclude(lexer, sourceName))
                        return false;
                    break;
                case INI_TOKEN_OPEN_BRACKET:
                {
                    const int nameResult = ReadPhrase(lexer, INI_TOKEN_CLOSE_BRACKET, &first);
                    if (nameResult == INI_TOKEN_CLOSE_BRACKET)
                    {
                        m_CurrentSection = AddSection(first.c_str());
                    }
                    else if (nameResult != INI_TOKEN_NEWLINE)
                    {
                        WarnSyntax(sourceName, "a section name does not end with ']'");
                        return false;
                    }
                    break;
                }
                case INI_TOKEN_NEWLINE:
                    break;
                default:
                    WarnSyntax(sourceName, "a stray ']' or '=', or a word that is too long");
                    break;
                }
                token = lexer.Next();
            }
            return true;
        }

        INISection* m_CurrentSection;
        std::vector<std::string> m_OpenFiles; // full paths, the file with the "@include" first
    };

    // ---------------------------------------------------------------------------------------
    // Built-in profile parser

    // The parser object: the IProfileParser and IProfileParser2 faces over one INI database.
    class CProfileParserObject final
        : public CAggregatedComponent<CProfileParserObject, IProfileParser, IProfileParser2>
    {
    public:
        CProfileParserObject() = default;

        // Retail: 0x065b4400
        ~CProfileParserObject() {}

        CProfileParserObject(const CProfileParserObject&) = delete;
        CProfileParserObject& operator=(const CProfileParserObject&) = delete;

        // Retail: 0x065b4860
        IDAComponent* FindInterface(const char* iid)
        {
            if (std::strcmp(iid, IID_IProfileParser) == 0)
                return static_cast<IProfileParser*>(this);
            if (std::strcmp(iid, IID_IProfileParser2) == 0)
                return static_cast<IProfileParser2*>(this);
            return nullptr;
        }

        // Load an INI file. Flag 1 is refused.
        // Retail: 0x065b4430
        Genresult DACOM_API LoadFile(const char* path, unsigned int flags) override
        {
            if ((flags & 1) != 0)
                return GR_GENERIC;
            return m_Database.LoadFile(path) ? GR_OK : GR_GENERIC;
        }

        // Calls back for each section in sorted order until the callback returns 0; the result is
        // then 0.
        // Retail: 0x065b4460
        int DACOM_API EnumerateSections(SectionEnumCallback callback, void* context) override
        {
            if (callback == nullptr)
                return 0;
            for (const INISection& section : m_Database.Sections)
            {
                if (callback(static_cast<IProfileParser*>(this), section.Name.c_str(), context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail: 0x065b45a0
        Genresult DACOM_API LoadFromMemory(const char* buffer, unsigned int size) override
        {
            return m_Database.LoadBuffer(buffer, size) ? GR_OK : GR_GENERIC;
        }

        // The handle is valid until the next load.
        // Retail: 0x065b44b0
        void* DACOM_API OpenSection(const char* name, unsigned int flags) override
        {
            if (flags != IProfileParser::OPEN_SECTION_FLAGS)
                return nullptr;
            return m_Database.FindSection(name);
        }

        // Retail: 0x065b44d0
        int DACOM_API CloseSection(void* /*Handle*/) override { return 1; }

        // index starts at 0. Returns the length of the line; a null buffer only asks for it.
        // Retail: 0x065b44e0
        int DACOM_API ReadLine(void* handle, int index, char* buffer, unsigned int bufferSize) override
        {
            const INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            if (buffer == nullptr)
                return section->GetLineLength(index + 1);
            if (!section->GetLine(index + 1, bufferSize, buffer))
                return 0;
            return (int)(std::strlen(buffer));
        }

        // Returns the length of the value; a null buffer only asks for it.
        // Retail: 0x065b4540
        int DACOM_API GetString(void* handle, const char* key, char* buffer, unsigned int bufferSize) override
        {
            const INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            if (buffer == nullptr)
                return section->GetValueLength(key);
            if (!section->GetValue(key, bufferSize, buffer))
                return 0;
            return (int)(std::strlen(buffer));
        }

        // Retail: 0x065b45c0
        int DACOM_API EnumerateSections(IProfileParserVisitor* visitor, void* context) override
        {
            if (visitor == nullptr)
                return 0;
            for (const INISection& section : m_Database.Sections)
            {
                if (visitor->Visit(static_cast<IProfileParser2*>(this), section.Name.c_str(), nullptr, context) == 0)
                    return 0;
            }
            return 1;
        }

        // Retail: 0x065b4620
        int DACOM_API EnumerateKeys(IProfileParserVisitor* visitor, void* handle, void* context) override
        {
            if (visitor == nullptr || handle == nullptr)
                return 0;
            const INISection* section = INIDatabase::SectionFromHandle(handle);
            if (section == nullptr)
                return 0;
            for (const INIKeyValue& pair : section->Keys)
            {
                if (visitor->Visit(static_cast<IProfileParser2*>(this), pair.Key.c_str(), pair.GetValue(), context) == 0)
                    return 0;
            }
            return 1;
        }

    private:
        INIDatabase m_Database;
    };
} // namespace

IComponentFactory* CreateProfileParserFactory(const char* name)
{
    return new (std::nothrow) CComponentFactoryOf<CProfileParserObject, IProfileParser>(name);
}
