// The loader of decomp_extended.ini and the registry of the key tables the modules declare
// (Common/DecompExtended.h).
//
// The file's lines are kept after reading, so a table registered later (Server.dll and
// Content.dll load after DataConfig has read freelancer.ini) gets its values at registration.
// Sections and keys are checked against the names of every module's tables
// (DecompExtendedNames.inc), so a key of a module this process never loads is not unknown.
//
// Decomp-only: no retail counterpart.

#include "Common/DecompExtended.h"
#include "DecompExtendedInternal.h"
#include "Common/CmnMisc.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <float.h>
#include <io.h>

#include <cerrno>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace DecompExtended
{
    // Types and helpers local to this file.
    namespace
    {
        const unsigned long PATH_CHARS = 0x104;
        const int COLOUR_MAX = 0xff;

        struct KeyName
        {
            char const* m_Section;
            char const* m_Name;
        };

        // The section and name of every key the tables of all modules declare.
        const KeyName KEY_NAMES[] = {
#include "DecompExtendedNames.inc"
        };

        // One "name = value" line of the file.
        struct Entry
        {
            std::string m_File;
            std::string m_Section;
            std::string m_Name;
            std::string m_Value;
            // A message about the line was logged.
            bool m_Reported;
        };

        struct Table
        {
            CKey const* m_Keys;
            unsigned int m_Count;
            void (*m_Changed)();
        };

        // The registered tables and the lines of the files read so far.
        struct Registry
        {
            std::mutex m_Lock;
            std::vector<Table> m_Tables;
            std::vector<Entry> m_Entries;
            // Messages written before the game's FDUMP handler was in place (ReportCollected).
            std::vector<std::string> m_Pending;
            bool m_HandlerReady = false;
            // LoadAtStart has run.
            bool m_ConfigRead = false;
        };

        // A module registers its tables from its static initialisers, possibly before this
        // file's own statics are constructed.
        Registry& GetRegistry()
        {
            static Registry registry;
            return registry;
        }

        // Writes an error line through FDUMP. Registration runs from static initialisers and
        // LoadAtStart before the game installs its FDUMP handler (DACOM's default one shows a
        // message box and may abort), so until ReportCollected the line is kept. The caller holds
        // the registry's lock.
        void Report(char const* format, ...)
        {
            char line[0x400];
            va_list args;
            va_start(args, format);
            _vsnprintf(line, sizeof(line), format, args);
            va_end(args);
            line[sizeof(line) - 1] = '\0';

            Registry& registry = GetRegistry();
            if (registry.m_HandlerReady)
                g_Fdump(FDUMP_ERROR, "%s", line);
            else
                registry.m_Pending.push_back(line);
        }

        // The x87 precision control at 53 bits for the lifetime of the object, so a value the
        // loader computes (a square, a value a changed function derives) is the double the
        // compiler folds from the same constants. The client's main thread runs at 24 bits
        // after Direct3D creates its device.
        class CDoublePrecision
        {
        public:
            CDoublePrecision()
            {
                _controlfp_s(&m_Saved, 0, 0);
                unsigned int ignored = 0;
                _controlfp_s(&ignored, _PC_53, _MCW_PC);
            }

            ~CDoublePrecision()
            {
                unsigned int ignored = 0;
                _controlfp_s(&ignored, m_Saved, _MCW_PC);
            }

            CDoublePrecision(CDoublePrecision const&) = delete;
            CDoublePrecision& operator=(CDoublePrecision const&) = delete;

        private:
            unsigned int m_Saved = 0;
        };

        bool IsKnownSection(char const* section)
        {
            for (KeyName const& known : KEY_NAMES)
            {
                if (_stricmp(known.m_Section, section) == 0)
                    return true;
            }
            return false;
        }

        bool IsKnownKey(char const* section, char const* name)
        {
            for (KeyName const& known : KEY_NAMES)
            {
                if (_stricmp(known.m_Section, section) == 0 && _stricmp(known.m_Name, name) == 0)
                    return true;
            }
            return false;
        }

        bool IsBlank(char const* text)
        {
            while (*text == ' ' || *text == '\t')
                ++text;
            return *text == '\0';
        }

        // The text between begin and end without the blanks at both ends.
        std::string Trim(char const* begin, char const* end)
        {
            while (begin < end && (*begin == ' ' || *begin == '\t'))
                ++begin;
            while (end > begin && (end[-1] == ' ' || end[-1] == '\t'))
                --end;
            return std::string(begin, end);
        }

        std::string Trim(char const* text)
        {
            return Trim(text, text + strlen(text));
        }

        // The items of a comma-separated list, each without its blanks; none for a blank text.
        // False when an item is empty.
        bool SplitList(char const* text, std::vector<std::string>& items)
        {
            items.clear();
            if (IsBlank(text))
                return true;
            for (;;)
            {
                char const* const comma = strchr(text, ',');
                char const* const end = comma != nullptr ? comma : text + strlen(text);
                items.push_back(Trim(text, end));
                if (items.back().empty())
                    return false;
                if (comma == nullptr)
                    return true;
                text = comma + 1;
            }
        }

        // A finite number and nothing after it.
        bool ParseNumber(char const* text, double& out)
        {
            char* end = nullptr;
            double const value = strtod(text, &end);
            if (end == text || !IsBlank(end) || !std::isfinite(value))
                return false;
            out = value;
            return true;
        }

        // A decimal whole number in the range of int and nothing after it.
        bool ParseInt(char const* text, int& out)
        {
            char* end = nullptr;
            errno = 0;
            long const value = strtol(text, &end, 10);
            if (end == text || !IsBlank(end) || errno == ERANGE)
                return false;
            out = (int)value;
            return true;
        }

        bool ParseBool(char const* text, bool& out)
        {
            if (_stricmp(text, "true") == 0 || _stricmp(text, "yes") == 0 || strcmp(text, "1") == 0)
            {
                out = true;
                return true;
            }
            if (_stricmp(text, "false") == 0 || _stricmp(text, "no") == 0 || strcmp(text, "0") == 0)
            {
                out = false;
                return true;
            }
            return false;
        }

        // The whole numbers of an IntList value, each in the key's range, as many as the key
        // takes.
        bool ParseIntList(CKey const& key, char const* text, std::vector<int>& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            if (key.m_Count == nullptr ? items.size() != key.m_Capacity
                                       : items.size() > key.m_Capacity)
                return false;
            out.clear();
            for (std::string const& item : items)
            {
                int value = 0;
                if (!ParseInt(item.c_str(), value) || value < key.m_Min || value > key.m_Max)
                    return false;
                out.push_back(value);
            }
            return true;
        }

        CEnumName const* FindName(CKey const& key, char const* name)
        {
            for (unsigned int index = 0; index < key.m_NameCount; ++index)
            {
                if (_stricmp(key.m_Names[index].m_Name, name) == 0)
                    return &key.m_Names[index];
            }
            return nullptr;
        }

        CEnumName const* FindValue(CKey const& key, int value)
        {
            for (unsigned int index = 0; index < key.m_NameCount; ++index)
            {
                if (key.m_Names[index].m_Value == value)
                    return &key.m_Names[index];
            }
            return nullptr;
        }

        // The names of a Flags value, separated by ", ": each name whose value's bits are all
        // set. Empty when no name's bits are set.
        std::string FlagNames(CKey const& key, unsigned int value)
        {
            std::string names;
            for (unsigned int index = 0; index < key.m_NameCount; ++index)
            {
                unsigned int const bits = (unsigned int)key.m_Names[index].m_Value;
                if (bits == 0 || (value & bits) != bits)
                    continue;
                if (!names.empty())
                    names += ", ";
                names += key.m_Names[index].m_Name;
            }
            return names;
        }

        // A colour as red, green, blue and alpha bytes from the low byte up; the default's
        // alpha when the file gives three components.
        bool ParseColour(CKey const& key, char const* text, unsigned int& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            if (items.size() != 3 && !(items.size() == 4 && key.m_HasAlpha))
                return false;
            unsigned int packed = (unsigned int)key.m_Default & 0xff000000u;
            for (unsigned int index = 0; index < items.size(); ++index)
            {
                int component = 0;
                if (!ParseInt(items[index].c_str(), component) || component < 0 ||
                    component > COLOUR_MAX)
                    return false;
                unsigned int const shift = index * 8;
                packed = (packed & ~(0xffu << shift)) | (unsigned int)component << shift;
            }
            out = packed;
            return true;
        }

        // The four bytes of a colour (red in the low byte) in the key's layout, and the mask of
        // the bytes the key owns; the other bytes keep the variable's value.
        unsigned int ColourInLayout(CKey const& key, unsigned int rgba, unsigned int& mask)
        {
            unsigned int const red = rgba & 0xff;
            unsigned int const green = rgba >> 8 & 0xff;
            unsigned int const blue = rgba >> 16 & 0xff;
            unsigned int const alpha = rgba >> 24 & 0xff;
            mask = key.m_HasAlpha ? 0xffffffffu : 0x00ffffffu;
            if (key.m_Form == COLOUR_BGRA)
                return blue | green << 8 | red << 16 | alpha << 24;
            if (key.m_Form == COLOUR_XRGB)
            {
                mask = 0xffffff00u;
                return red << 8 | green << 16 | blue << 24;
            }
            return rgba;
        }

        unsigned int ReadColourBytes(CKey const& key)
        {
            unsigned int bytes = 0;
            memcpy(&bytes, key.m_Variable, sizeof(bytes));
            return bytes;
        }

        // The variable's bytes with the key's bytes set to the colour.
        unsigned int MergeColour(CKey const& key, unsigned int rgba)
        {
            unsigned int mask = 0;
            unsigned int const value = ColourInLayout(key, rgba, mask);
            return (ReadColourBytes(key) & ~mask) | (value & mask);
        }

        std::string FormatColour(CKey const& key, unsigned int rgba)
        {
            char text[0x20];
            if (key.m_HasAlpha)
                snprintf(text, sizeof(text), "%u, %u, %u, %u", rgba & 0xff, rgba >> 8 & 0xff,
                         rgba >> 16 & 0xff, rgba >> 24 & 0xff);
            else
                snprintf(text, sizeof(text), "%u, %u, %u", rgba & 0xff, rgba >> 8 & 0xff,
                         rgba >> 16 & 0xff);
            return text;
        }

        // A name Windows takes for one file or folder.
        bool IsFileName(std::string const& text)
        {
            if (text.empty() || text.back() == '.' || text.back() == ' ')
                return false;
            for (char const character : text)
            {
                if ((unsigned char)character < ' ' || strchr("<>:\"/\\|?*", character) != nullptr)
                    return false;
            }
            return true;
        }

        // The text a Text key stores for the file's text; false when the form refuses it.
        bool ParseText(CKey const& key, char const* text, std::string& out)
        {
            if (key.m_Form == TEXT_LIST)
            {
                std::vector<std::string> items;
                if (!SplitList(text, items))
                    return false;
                out.clear();
                for (std::string const& item : items)
                {
                    if (!out.empty())
                        out += ',';
                    out += item;
                }
            }
            else
            {
                out = Trim(text);
            }
            if (out.size() + 1 > key.m_Capacity)
                return false;
            if (key.m_Form == TEXT_FILE_NAME)
                return IsFileName(out);
            if (key.m_Form == TEXT_DATA_FILE)
                return !out.empty();
            return true;
        }

        double Convert(CKey const& key, double value)
        {
            if (key.m_Conversion == CONVERSION_SQUARE)
                return value * value;
            return value;
        }

        std::string FormatNumber(char const* format, double value)
        {
            char text[0x40];
            snprintf(text, sizeof(text), format, value);
            return text;
        }

        // The limits of a number key, for the message about a line it rejects; empty without.
        std::string DescribeRange(CKey const& key, double lowest, double highest, char const* each)
        {
            bool const hasMin = key.m_Min > lowest;
            bool const hasMax = key.m_Max < highest;
            if (hasMin && hasMax)
                return std::string(each) + "from " + FormatNumber("%.9g", key.m_Min) + " to " +
                       FormatNumber("%.9g", key.m_Max);
            if (hasMin)
                return std::string(each) + "of at least " + FormatNumber("%.9g", key.m_Min);
            if (hasMax)
                return std::string(each) + "of at most " + FormatNumber("%.9g", key.m_Max);
            return "";
        }

        std::string JoinNames(CKey const& key)
        {
            std::string names;
            for (unsigned int index = 0; index < key.m_NameCount; ++index)
            {
                if (index != 0)
                    names += ", ";
                names += key.m_Names[index].m_Name;
            }
            return names;
        }

        // What the key takes, for the message about a line it rejects.
        std::string DescribeAllowed(CKey const& key)
        {
            char text[0x100];
            switch (key.m_Type)
            {
            case TYPE_BOOL:
                return "true or false";
            case TYPE_FLOAT:
                return "a number" + DescribeRange(key, -FLT_MAX, FLT_MAX, " ");
            case TYPE_DOUBLE:
                return "a number" + DescribeRange(key, -DBL_MAX, DBL_MAX, " ");
            case TYPE_INT:
                return "a whole number" + DescribeRange(key, INT_MIN, INT_MAX, " ");
            case TYPE_TEXT:
                if (key.m_Form == TEXT_FILE_NAME)
                    snprintf(text, sizeof(text),
                             "the name of one file or folder, without \\ / : * ? \" < > |, of at "
                             "most %u characters",
                             key.m_Capacity - 1);
                else if (key.m_Form == TEXT_DATA_FILE)
                    snprintf(text, sizeof(text),
                             "the path of an existing file relative to the data folder, of at "
                             "most %u characters",
                             key.m_Capacity - 1);
                else if (key.m_Form == TEXT_LIST)
                    snprintf(text, sizeof(text),
                             "names separated by commas, of at most %u characters together",
                             key.m_Capacity - 1);
                else
                    snprintf(text, sizeof(text), "a text of at most %u characters",
                             key.m_Capacity - 1);
                return text;
            case TYPE_COLOUR:
                return key.m_HasAlpha ? "r, g, b or r, g, b, a, each from 0 to 255"
                                      : "r, g, b, each from 0 to 255";
            case TYPE_ENUM:
                return "one of " + JoinNames(key);
            case TYPE_FLAGS:
                return "any of " + JoinNames(key) + " separated by commas, or nothing";
            case TYPE_INT_LIST:
                snprintf(text, sizeof(text), "%s%u whole numbers separated by commas",
                         key.m_Count == nullptr ? "" : "up to ", key.m_Capacity);
                return text + DescribeRange(key, INT_MIN, INT_MAX, ", each ");
            }
            return "";
        }

        // The key's default as the file writes it.
        std::string DescribeDefault(CKey const& key)
        {
            switch (key.m_Type)
            {
            case TYPE_BOOL:
                return key.m_Default != 0.0 ? "true" : "false";
            case TYPE_TEXT:
            case TYPE_INT_LIST:
                return std::string("'") + key.m_DefaultText + "'";
            case TYPE_COLOUR:
                return FormatColour(key, (unsigned int)key.m_Default);
            case TYPE_ENUM:
            {
                CEnumName const* const name = FindValue(key, (int)key.m_Default);
                return name != nullptr ? name->m_Name : FormatNumber("%.0f", key.m_Default);
            }
            case TYPE_FLAGS:
            {
                std::string const names = FlagNames(key, (unsigned int)key.m_Default);
                return names.empty() ? "nothing" : names;
            }
            default:
                return FormatNumber("%.9g", key.m_Default);
            }
        }

        void ReportEntry(Entry& entry, char const* problem)
        {
            if (entry.m_Reported)
                return;
            entry.m_Reported = true;
            Report("%s : *** ERROR: [%s] %s = %s: %s\n", entry.m_File.c_str(),
                   entry.m_Section.c_str(), entry.m_Name.c_str(), entry.m_Value.c_str(), problem);
        }

        void ReportRejected(CKey const& key, Entry& entry)
        {
            std::string const problem = "allowed is " + DescribeAllowed(key) + "; the default " +
                                        DescribeDefault(key) + " stays";
            ReportEntry(entry, problem.c_str());
        }

        // Writes the entry's text into a Text key's buffer; false (and a message) when the
        // value is not one the key takes.
        bool ApplyText(CKey const& key, Entry& entry)
        {
            std::string value;
            if (!ParseText(key, entry.m_Value.c_str(), value))
            {
                ReportRejected(key, entry);
                return false;
            }
            if (key.m_Form == TEXT_DATA_FILE)
            {
                char fullPath[PATH_CHARS];
                GetFileSysPath(fullPath, value.c_str(), DALib::g_DataFileSystem);
                if (_access(fullPath, 0) != 0)
                {
                    std::string const problem = std::string("file not found (") + fullPath +
                                                "); the default " + DescribeDefault(key) +
                                                " stays";
                    ReportEntry(entry, problem.c_str());
                    return false;
                }
            }
            memcpy(key.m_Variable, value.c_str(), value.size() + 1);
            return true;
        }

        // Writes the entry's value into the key's variable; false (and a message) when the
        // value is not one the key takes.
        bool ApplyEntry(CKey const& key, Entry& entry)
        {
            char const* const text = entry.m_Value.c_str();

            switch (key.m_Type)
            {
            case TYPE_BOOL:
            {
                bool value = false;
                if (!ParseBool(text, value))
                {
                    ReportRejected(key, entry);
                    return false;
                }
                *static_cast<bool*>(key.m_Variable) = value;
                return true;
            }
            case TYPE_INT:
            {
                int value = 0;
                if (!ParseInt(text, value) || value < key.m_Min || value > key.m_Max)
                {
                    ReportRejected(key, entry);
                    return false;
                }
                *static_cast<int*>(key.m_Variable) = value;
                return true;
            }
            case TYPE_TEXT:
                return ApplyText(key, entry);
            case TYPE_COLOUR:
            {
                unsigned int rgba = 0;
                if (!ParseColour(key, text, rgba))
                {
                    ReportRejected(key, entry);
                    return false;
                }
                unsigned int const bytes = MergeColour(key, rgba);
                memcpy(key.m_Variable, &bytes, sizeof(bytes));
                return true;
            }
            case TYPE_ENUM:
            {
                CEnumName const* const name = FindName(key, Trim(text).c_str());
                if (name == nullptr)
                {
                    ReportRejected(key, entry);
                    return false;
                }
                *static_cast<int*>(key.m_Variable) = name->m_Value;
                return true;
            }
            case TYPE_FLAGS:
            {
                std::vector<std::string> items;
                bool valid = SplitList(text, items);
                unsigned int value = 0;
                for (std::string const& item : items)
                {
                    CEnumName const* const name = FindName(key, item.c_str());
                    if (name == nullptr)
                    {
                        valid = false;
                        break;
                    }
                    value |= (unsigned int)name->m_Value;
                }
                if (!valid)
                {
                    ReportRejected(key, entry);
                    return false;
                }
                *static_cast<unsigned int*>(key.m_Variable) = value;
                return true;
            }
            case TYPE_INT_LIST:
            {
                std::vector<int> values;
                if (!ParseIntList(key, text, values))
                {
                    ReportRejected(key, entry);
                    return false;
                }
                int* const array = static_cast<int*>(key.m_Variable);
                for (unsigned int index = 0; index < key.m_Capacity; ++index)
                    array[index] = index < values.size() ? values[index] : 0;
                if (key.m_Count != nullptr)
                    *key.m_Count = (unsigned int)values.size();
                return true;
            }
            default:
                break;
            }

            double value = 0.0;
            if (!ParseNumber(text, value) || value < key.m_Min || value > key.m_Max)
            {
                ReportRejected(key, entry);
                return false;
            }
            double const stored = Convert(key, value);
            if (key.m_Type == TYPE_FLOAT)
            {
                if (std::fabs(stored) > FLT_MAX)
                {
                    ReportRejected(key, entry);
                    return false;
                }
                *static_cast<float*>(key.m_Variable) = (float)stored;
                return true;
            }
            *static_cast<double*>(key.m_Variable) = stored;
            return true;
        }

        // Writes the values of the file's lines into the table's variables; a key named on
        // several lines takes the last. True when a variable was written.
        bool ApplyEntries(Table const& table, std::vector<Entry>& entries)
        {
            bool written = false;
            for (unsigned int index = 0; index < table.m_Count; ++index)
            {
                CKey const& key = table.m_Keys[index];
                Entry* last = nullptr;
                for (Entry& entry : entries)
                {
                    if (_stricmp(entry.m_Section.c_str(), key.m_Section) == 0 &&
                        _stricmp(entry.m_Name.c_str(), key.m_Name) == 0)
                    {
                        last = &entry;
                    }
                }
                if (last != nullptr && ApplyEntry(key, *last))
                    written = true;
            }
            return written;
        }

        void ReportDeclaration(CKey const& key, char const* problem)
        {
            Report("decomp_extended : *** ERROR: [%s] %s: %s\n", key.m_Section,
                             key.m_Name, problem);
        }

        void ReportHeld(CKey const& key, std::string const& held, std::string const& expected)
        {
            Report("decomp_extended : *** ERROR: the variable of [%s] %s holds %s, its "
                             "declaration gives %s\n",
                             key.m_Section, key.m_Name, held.c_str(), expected.c_str());
        }

        // Checks a declaration of the types that are not plain numbers; see CheckDeclaration.
        void CheckOtherDeclaration(CKey const& key)
        {
            switch (key.m_Type)
            {
            case TYPE_TEXT:
            {
                char const* const held = static_cast<char const*>(key.m_Variable);
                if (strlen(key.m_DefaultText) + 1 > key.m_Capacity)
                    ReportDeclaration(key, "the default does not fit the buffer");
                else if (strcmp(held, key.m_DefaultText) != 0)
                    ReportHeld(key, std::string("'") + held + "'", DescribeDefault(key));
                break;
            }
            case TYPE_COLOUR:
            {
                unsigned int const rgba = (unsigned int)key.m_Default;
                if (key.m_Form == COLOUR_XRGB && key.m_HasAlpha)
                    ReportDeclaration(key, "a COLOUR_XRGB colour has no alpha (use Rgb)");
                else if (MergeColour(key, rgba) != ReadColourBytes(key))
                    ReportHeld(key, FormatNumber("0x%08x", ReadColourBytes(key)),
                               DescribeDefault(key) + " (" +
                                   FormatNumber("0x%08x", MergeColour(key, rgba)) + ")");
                break;
            }
            case TYPE_ENUM:
            {
                int const held = *static_cast<int*>(key.m_Variable);
                if (FindValue(key, (int)key.m_Default) == nullptr)
                    ReportDeclaration(key, "the default is none of the names' values");
                else if (held != (int)key.m_Default)
                    ReportHeld(key, FormatNumber("%.0f", held), DescribeDefault(key));
                break;
            }
            case TYPE_FLAGS:
            {
                unsigned int const held = *static_cast<unsigned int*>(key.m_Variable);
                if (held != (unsigned int)key.m_Default)
                    ReportHeld(key, FormatNumber("%.0f", held), DescribeDefault(key));
                break;
            }
            case TYPE_INT_LIST:
            {
                std::vector<int> values;
                if (!ParseIntList(key, key.m_DefaultText, values))
                {
                    ReportDeclaration(key, "the default is not a list the key takes");
                    break;
                }
                int const* const array = static_cast<int const*>(key.m_Variable);
                bool same = key.m_Count == nullptr || *key.m_Count == values.size();
                for (unsigned int index = 0; same && index < values.size(); ++index)
                    same = array[index] == values[index];
                if (!same)
                    ReportHeld(key, "other values", DescribeDefault(key));
                break;
            }
            default:
                break;
            }
        }

        // A declaration whose name is missing from DecompExtendedNames.inc, or whose variable does
        // not hold its default, is a mistake in the code: reported, the key still works.
        void CheckDeclaration(CKey const& key)
        {
            if (!IsKnownKey(key.m_Section, key.m_Name))
            {
                Report(
                    "decomp_extended : *** ERROR: [%s] %s is missing from DecompExtendedNames.inc "
                    "(tools/decomp_extended/generate.py writes it)\n",
                    key.m_Section, key.m_Name);
            }

            double const expected = Convert(key, key.m_Default);
            double held = 0.0;
            bool same = false;
            switch (key.m_Type)
            {
            case TYPE_FLOAT:
                held = *static_cast<float*>(key.m_Variable);
                same = *static_cast<float*>(key.m_Variable) == (float)expected;
                break;
            case TYPE_DOUBLE:
                held = *static_cast<double*>(key.m_Variable);
                same = held == expected;
                break;
            case TYPE_INT:
                held = *static_cast<int*>(key.m_Variable);
                same = held == expected;
                break;
            case TYPE_BOOL:
                held = *static_cast<bool*>(key.m_Variable) ? 1.0 : 0.0;
                same = held == expected;
                break;
            default:
                CheckOtherDeclaration(key);
                return;
            }
            if (!same)
            {
                Report("decomp_extended : *** ERROR: the variable of [%s] %s holds "
                                 "%.17g, its declaration gives %.17g\n",
                                 key.m_Section, key.m_Name, held, expected);
            }
        }

        bool SameKeyName(CKey const& left, CKey const& right)
        {
            return _stricmp(left.m_Section, right.m_Section) == 0 &&
                   _stricmp(left.m_Name, right.m_Name) == 0;
        }

        bool SameDeclaration(CKey const& left, CKey const& right)
        {
            if (left.m_Type != right.m_Type || left.m_Default != right.m_Default)
                return false;
            if (left.m_DefaultText == nullptr || right.m_DefaultText == nullptr)
                return left.m_DefaultText == right.m_DefaultText;
            return strcmp(left.m_DefaultText, right.m_DefaultText) == 0;
        }

        // A key twice in one table is a mistake. Another module may declare the same key for its
        // own variable (each side's copy), but with the same type and default.
        void CheckDuplicate(Registry const& registry, CKey const* keys, unsigned int index)
        {
            CKey const& key = keys[index];
            for (unsigned int other = 0; other < index; ++other)
            {
                if (!SameKeyName(key, keys[other]))
                    continue;
                ReportDeclaration(key, "declared twice in one table");
                return;
            }
            for (Table const& table : registry.m_Tables)
            {
                for (unsigned int other = 0; other < table.m_Count; ++other)
                {
                    CKey const& declared = table.m_Keys[other];
                    if (!SameKeyName(key, declared) || SameDeclaration(key, declared))
                        continue;
                    ReportDeclaration(key, "another table declares it with another type or "
                                           "default");
                    return;
                }
            }
        }
    } // namespace

    void Register(CKey const* keys, unsigned int count, void (*changed)())
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        CDoublePrecision precision;

        for (unsigned int index = 0; index < count; ++index)
        {
            CheckDeclaration(keys[index]);
            CheckDuplicate(registry, keys, index);
        }

        Table const table = {keys, count, changed};
        registry.m_Tables.push_back(table);
        if (ApplyEntries(table, registry.m_Entries) && changed != nullptr)
            changed();
    }

    void Unregister(CKey const* keys)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        for (std::vector<Table>::iterator it = registry.m_Tables.begin();
             it != registry.m_Tables.end(); ++it)
        {
            if (it->m_Keys == keys)
            {
                registry.m_Tables.erase(it);
                return;
            }
        }
    }

    void ReportCollected()
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        registry.m_HandlerReady = true;
        for (std::string const& line : registry.m_Pending)
            g_Fdump(FDUMP_ERROR, "%s", line.c_str());
        registry.m_Pending.clear();
    }

    void LoadAtStart(char const* iniPath, char const* dataPath)
    {
        {
            Registry& registry = GetRegistry();
            std::lock_guard<std::mutex> guard(registry.m_Lock);
            if (registry.m_ConfigRead)
                return;
            registry.m_ConfigRead = true;
        }

        INIReader reader;
        if (!reader.Open(iniPath, false))
            return;
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Data"))
                continue;
            while (reader.ReadValue())
            {
                if (reader.IsValue("decomp_extended"))
                    Load(reader.GetValueString(), dataPath);
            }
        }
    }

    bool Load(char const* relPath, char const* dataPath)
    {
        char fullPath[PATH_CHARS];
        bool const absolute = relPath[0] == '\\' || (relPath[0] != '\0' && relPath[1] == ':');
        if (dataPath == nullptr || absolute)
            GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);
        else
            _makepath(fullPath, nullptr, dataPath, relPath, nullptr);

        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        INIReader reader;
        if (!reader.Open(fullPath, false))
        {
            Report("%s : *** ERROR: decomp_extended file not found\n", fullPath);
            return false;
        }

        CDoublePrecision precision;

        std::vector<Entry> entries;
        while (reader.ReadHeader())
        {
            char const* const section = reader.GetHeaderPtr();
            if (!IsKnownSection(section))
            {
                Report("%s : *** ERROR: [%s]: unknown section, its keys are ignored\n", fullPath,
                       section);
                continue;
            }
            while (reader.ReadValue())
            {
                char const* const value = reader.GetValueString();
                Entry entry = {fullPath, section, reader.GetNamePtr(),
                               value != nullptr ? value : "", false};
                if (!IsKnownKey(section, entry.m_Name.c_str()))
                {
                    ReportEntry(entry, "unknown key");
                    continue;
                }
                entries.push_back(entry);
            }
        }

        // Lines of an earlier file stay; a later line of the same key wins.
        registry.m_Entries.insert(registry.m_Entries.end(), entries.begin(), entries.end());
        for (Table const& table : registry.m_Tables)
        {
            if (ApplyEntries(table, registry.m_Entries) && table.m_Changed != nullptr)
                table.m_Changed();
        }
        return true;
    }
} // namespace DecompExtended
