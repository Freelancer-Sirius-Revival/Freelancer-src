// The loader of decomp_extended.ini and the registry of the key tables the modules declare
// (Common/DecompExtended.h).
//
// The files' lines are kept after reading, in reading order (the data folder's file, then the
// one beside the EXE, which takes precedence), so a table registered later (Server.dll and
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

#include <windows.h>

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
        const unsigned long PATH_CHARS = MAX_PATH;
        const int COLOUR_MAX = 0xff;
        // A Colour value has three components (red, green, blue), or four with alpha.
        const size_t COLOUR_COMPONENTS = 3;
        const size_t COLOUR_COMPONENTS_WITH_ALPHA = 4;
        // The alpha byte of a colour, and the bytes of the other layouts.
        const unsigned int COLOUR_ALPHA_MASK = 0xff000000u;
        const unsigned int COLOUR_RGBA_MASK = 0xffffffffu;
        const unsigned int COLOUR_RGB_MASK = 0x00ffffffu;
        const unsigned int COLOUR_XRGB_MASK = 0xffffff00u;

        struct KeyName
        {
            char const* Section;
            char const* Name;
        };

        // The section and name of every key the tables of all modules declare.
        const KeyName KEY_NAMES[] = {
#include "DecompExtendedNames.inc"
        };

        // One "name = value" line of the file.
        struct Entry
        {
            std::string File;
            std::string Section;
            std::string Name;
            std::string Value;
            // A message about the line was logged.
            bool Reported;
        };

        struct Table
        {
            Key const* Keys;
            unsigned int Count;
            void (*Changed)();
        };

        // A message kept until the game's FDUMP handler is in place.
        struct PendingLine
        {
            int Severity;
            std::string Text;
        };

        // The registered tables and the lines of the files read so far.
        struct Registry
        {
            std::mutex Lock;
            std::vector<Table> Tables;
            std::vector<Entry> Entries;
            // Messages written before the game's FDUMP handler was in place (ReportCollected).
            std::vector<PendingLine> Pending;
            bool HandlerReady = false;
            // LoadAtStart has run.
            bool ConfigRead = false;
        };

        // A module registers its tables from its static initialisers, possibly before this
        // file's own statics are constructed.
        Registry& GetRegistry()
        {
            static Registry registry;
            return registry;
        }

        // Writes a line of the given severity through FDUMP. Registration runs from static
        // initialisers and LoadAtStart before the game installs its FDUMP handler (DACOM's
        // default one shows a message box and may abort), so until ReportCollected the line is
        // kept. The caller holds the registry's lock.
        void WriteLine(int severity, char const* format, va_list args)
        {
            char line[0x400];
            _vsnprintf(line, sizeof(line), format, args);
            line[sizeof(line) - 1] = '\0';

            Registry& registry = GetRegistry();
            if (registry.HandlerReady)
                g_Fdump(severity, "%s", line);
            else
                registry.Pending.push_back(PendingLine{severity, line});
        }

        // Writes an error line (WriteLine).
        void Report(char const* format, ...)
        {
            va_list args;
            va_start(args, format);
            WriteLine(FDUMP_ERROR, format, args);
            va_end(args);
        }

        // Writes a notice line (WriteLine).
        void Notice(char const* format, ...)
        {
            va_list args;
            va_start(args, format);
            WriteLine(FDUMP_NOTICE, format, args);
            va_end(args);
        }

        // The x87 precision control at 53 bits for the lifetime of the object, so a value the
        // loader computes (a square, a value a changed function derives) is the double the
        // compiler folds from the same constants. The client's main thread runs at 24 bits
        // after Direct3D creates its device.
        class DoublePrecision
        {
        public:
            DoublePrecision()
            {
                _controlfp_s(&m_Saved, 0, 0);
                unsigned int ignored = 0;
                _controlfp_s(&ignored, _PC_53, _MCW_PC);
            }

            ~DoublePrecision()
            {
                unsigned int ignored = 0;
                _controlfp_s(&ignored, m_Saved, _MCW_PC);
            }

            DoublePrecision(DoublePrecision const&) = delete;
            DoublePrecision& operator=(DoublePrecision const&) = delete;

        private:
            unsigned int m_Saved = 0;
        };

        bool IsKnownSection(char const* section)
        {
            for (KeyName const& known : KEY_NAMES)
            {
                if (_stricmp(known.Section, section) == 0)
                    return true;
            }
            return false;
        }

        bool IsKnownKey(char const* section, char const* name)
        {
            for (KeyName const& known : KEY_NAMES)
            {
                if (_stricmp(known.Section, section) == 0 && _stricmp(known.Name, name) == 0)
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
        bool ParseIntList(Key const& key, char const* text, std::vector<int>& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            if (key.Count == nullptr ? items.size() != key.Capacity
                                       : items.size() > key.Capacity)
                return false;
            out.clear();
            for (std::string const& item : items)
            {
                int value = 0;
                if (!ParseInt(item.c_str(), value) || value < key.Min || value > key.Max)
                    return false;
                out.push_back(value);
            }
            return true;
        }

        EnumName const* FindName(Key const& key, char const* name)
        {
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                if (_stricmp(key.Names[index].Name, name) == 0)
                    return &key.Names[index];
            }
            return nullptr;
        }

        // The combined bits of the names of a Flags value.
        bool ParseFlags(Key const& key, char const* text, unsigned int& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            unsigned int value = 0;
            for (std::string const& item : items)
            {
                EnumName const* const name = FindName(key, item.c_str());
                if (name == nullptr)
                    return false;
                value |= (unsigned int)name->Value;
            }
            out = value;
            return true;
        }

        EnumName const* FindValue(Key const& key, int value)
        {
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                if (key.Names[index].Value == value)
                    return &key.Names[index];
            }
            return nullptr;
        }

        // The names of a Flags value, separated by ", ": each name whose value's bits are all
        // set. Empty when no name's bits are set.
        std::string FlagNames(Key const& key, unsigned int value)
        {
            std::string names;
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                unsigned int const bits = (unsigned int)key.Names[index].Value;
                if (bits == 0 || (value & bits) != bits)
                    continue;
                if (!names.empty())
                    names += ", ";
                names += key.Names[index].Name;
            }
            return names;
        }

        // A colour as red, green, blue and alpha bytes from the low byte up; the default's
        // alpha when the file gives three components.
        bool ParseColour(Key const& key, char const* text, unsigned int& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            if (items.size() != COLOUR_COMPONENTS &&
                !(items.size() == COLOUR_COMPONENTS_WITH_ALPHA && key.AlphaInFile))
                return false;
            unsigned int packed = (unsigned int)key.Default & COLOUR_ALPHA_MASK;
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
        unsigned int ColourInLayout(Key const& key, unsigned int rgba, unsigned int& mask)
        {
            unsigned int const red = rgba & 0xff;
            unsigned int const green = rgba >> 8 & 0xff;
            unsigned int const blue = rgba >> 16 & 0xff;
            unsigned int const alpha = rgba >> 24 & 0xff;
            mask = key.AlphaInFile ? COLOUR_RGBA_MASK : COLOUR_RGB_MASK;
            if (key.Form == COLOUR_BGRA)
                return blue | green << 8 | red << 16 | alpha << 24;
            if (key.Form == COLOUR_XRGB)
            {
                mask = COLOUR_XRGB_MASK;

                return red << 8 | green << 16 | blue << 24;
            }
            return rgba;
        }

        unsigned int ReadColourBytes(Key const& key)
        {
            unsigned int bytes = 0;
            memcpy(&bytes, key.Variable, sizeof(bytes));
            return bytes;
        }

        // The variable's bytes with the key's bytes set to the colour.
        unsigned int MergeColour(Key const& key, unsigned int rgba)
        {
            unsigned int mask = 0;
            unsigned int const value = ColourInLayout(key, rgba, mask);
            return (ReadColourBytes(key) & ~mask) | (value & mask);
        }

        std::string FormatColour(Key const& key, unsigned int rgba)
        {
            char text[0x20];
            if (key.AlphaInFile)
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
        bool ParseText(Key const& key, char const* text, std::string& out)
        {
            if (key.Form == TEXT_LIST)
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
            if (out.size() + 1 > key.Capacity)
                return false;
            if (key.Form == TEXT_FILE_NAME)
                return IsFileName(out);
            if (key.Form == TEXT_DATA_FILE)
                return !out.empty();
            return true;
        }

        double Convert(Key const& key, double value)
        {
            if (key.ValueConversion == CONVERSION_SQUARE)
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
        std::string DescribeRange(Key const& key, double lowest, double highest, char const* each)
        {
            bool const hasMin = key.Min > lowest;
            bool const hasMax = key.Max < highest;
            if (hasMin && hasMax)
                return std::string(each) + "from " + FormatNumber("%.9g", key.Min) + " to " +
                       FormatNumber("%.9g", key.Max);
            if (hasMin)
                return std::string(each) + "of at least " + FormatNumber("%.9g", key.Min);
            if (hasMax)
                return std::string(each) + "of at most " + FormatNumber("%.9g", key.Max);
            return "";
        }

        std::string JoinNames(Key const& key)
        {
            std::string names;
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                if (index != 0)
                    names += ", ";
                names += key.Names[index].Name;
            }
            return names;
        }

        // What the key takes, for the message about a line it rejects.
        std::string DescribeAllowed(Key const& key)
        {
            char text[0x100];
            switch (key.Type)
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
                if (key.Form == TEXT_FILE_NAME)
                    snprintf(text, sizeof(text),
                             "the name of one file or folder, without \\ / : * ? \" < > |, of at "
                             "most %u characters",
                             key.Capacity - 1);
                else if (key.Form == TEXT_DATA_FILE)
                    snprintf(text, sizeof(text),
                             "the path of an existing file relative to the data folder, of at "
                             "most %u characters",
                             key.Capacity - 1);
                else if (key.Form == TEXT_LIST)
                    snprintf(text, sizeof(text),
                             "names separated by commas, of at most %u characters together",
                             key.Capacity - 1);
                else
                    snprintf(text, sizeof(text), "a text of at most %u characters",
                             key.Capacity - 1);
                return text;
            case TYPE_COLOUR:
                return key.AlphaInFile ? "r, g, b or r, g, b, a, each from 0 to 255"
                                      : "r, g, b, each from 0 to 255";
            case TYPE_ENUM:
                return "one of " + JoinNames(key);
            case TYPE_FLAGS:
                return "any of " + JoinNames(key) + " separated by commas, or nothing";
            case TYPE_INT_LIST:
                snprintf(text, sizeof(text), "%s%u whole numbers separated by commas",
                         key.Count == nullptr ? "" : "up to ", key.Capacity);
                return text + DescribeRange(key, INT_MIN, INT_MAX, ", each ");
            }
            return "";
        }

        // The key's default as the file writes it.
        std::string DescribeDefault(Key const& key)
        {
            switch (key.Type)
            {
            case TYPE_BOOL:
                return key.Default != 0.0 ? "true" : "false";
            case TYPE_TEXT:
            case TYPE_INT_LIST:
                return std::string("'") + key.DefaultText + "'";
            case TYPE_COLOUR:
                return FormatColour(key, (unsigned int)key.Default);
            case TYPE_ENUM:
            {
                EnumName const* const name = FindValue(key, (int)key.Default);
                return name != nullptr ? name->Name : FormatNumber("%.0f", key.Default);
            }
            case TYPE_FLAGS:
            {
                std::string const names = FlagNames(key, (unsigned int)key.Default);
                return names.empty() ? "nothing" : names;
            }
            default:
                return FormatNumber("%.9g", key.Default);
            }
        }

        // Reports a bad line only once, even when several tables use the same key.
        void ReportEntry(Entry& entry, char const* problem)
        {
            if (entry.Reported)
                return;
            entry.Reported = true;
            Report("%s : *** ERROR: [%s] %s = %s: %s\n", entry.File.c_str(),
                   entry.Section.c_str(), entry.Name.c_str(), entry.Value.c_str(), problem);
        }

        // What the variable keeps when a line is rejected: the value of standing, an earlier
        // file's line the variable holds, or with a null standing the default.
        std::string DescribeKept(Key const& key, Entry const* standing)
        {
            if (standing == nullptr)
                return "the default " + DescribeDefault(key) + " stays";
            return "the value " + standing->Value + " of " + standing->File + " stays";
        }

        void ReportRejected(Key const& key, Entry& entry, Entry const* standing)
        {
            std::string const problem =
                "allowed is " + DescribeAllowed(key) + "; " + DescribeKept(key, standing);
            ReportEntry(entry, problem.c_str());
        }

        // Writes the entry's text into a Text key's buffer; false (and a message) when the
        // value is not one the key takes. standing: the line whose value the variable holds
        // (null: the default).
        bool ApplyText(Key const& key, Entry& entry, Entry const* standing)
        {
            std::string value;
            if (!ParseText(key, entry.Value.c_str(), value))
            {
                ReportRejected(key, entry, standing);
                return false;
            }
            if (key.Form == TEXT_DATA_FILE)
            {
                char fullPath[PATH_CHARS];
                GetFileSysPath(fullPath, value.c_str(), DALib::g_DataFileSystem);
                if (_access(fullPath, ACCESS_EXISTS) != 0)
                {
                    std::string const problem = std::string("file not found (") + fullPath +
                                                "); " + DescribeKept(key, standing);
                    ReportEntry(entry, problem.c_str());
                    return false;
                }
            }
            memcpy(key.Variable, value.c_str(), value.size() + 1);
            return true;
        }

        // Writes the entry's value into the key's variable; false (and a message) when the
        // value is not one the key takes. standing: the line whose value the variable holds
        // (null: the default).
        bool ApplyEntry(Key const& key, Entry& entry, Entry const* standing)
        {
            char const* const text = entry.Value.c_str();

            switch (key.Type)
            {
            case TYPE_BOOL:
            {
                bool value = false;
                if (!ParseBool(text, value))
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                *static_cast<bool*>(key.Variable) = value;
                return true;
            }
            case TYPE_INT:
            {
                int value = 0;
                if (!ParseInt(text, value) || value < key.Min || value > key.Max)
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                *static_cast<int*>(key.Variable) = value;
                return true;
            }
            case TYPE_TEXT:
                return ApplyText(key, entry, standing);
            case TYPE_COLOUR:
            {
                unsigned int rgba = 0;
                if (!ParseColour(key, text, rgba))
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                unsigned int const bytes = MergeColour(key, rgba);
                memcpy(key.Variable, &bytes, sizeof(bytes));
                return true;
            }
            case TYPE_ENUM:
            {
                EnumName const* const name = FindName(key, Trim(text).c_str());
                if (name == nullptr)
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                *static_cast<int*>(key.Variable) = name->Value;
                return true;
            }
            case TYPE_FLAGS:
            {
                unsigned int value = 0;
                if (!ParseFlags(key, text, value))
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                *static_cast<unsigned int*>(key.Variable) = value;
                return true;
            }
            case TYPE_INT_LIST:
            {
                std::vector<int> values;
                if (!ParseIntList(key, text, values))
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                int* const array = static_cast<int*>(key.Variable);
                for (unsigned int index = 0; index < key.Capacity; ++index)
                    array[index] = index < values.size() ? values[index] : 0;
                if (key.Count != nullptr)
                    *key.Count = (unsigned int)values.size();
                return true;
            }
            default:
                break;
            }

            double value = 0.0;
            if (!ParseNumber(text, value) || value < key.Min || value > key.Max)
            {
                ReportRejected(key, entry, standing);
                return false;
            }
            double const stored = Convert(key, value);
            if (key.Type == TYPE_FLOAT)
            {
                if (std::fabs(stored) > FLT_MAX)
                {
                    ReportRejected(key, entry, standing);
                    return false;
                }
                *static_cast<float*>(key.Variable) = (float)stored;
                return true;
            }
            *static_cast<double*>(key.Variable) = stored;
            return true;
        }

        // Writes the values of the files' lines into the table's variables. Within one file a
        // key named on several lines takes the last; the files apply in the order they were
        // read, so a later file's valid value replaces an earlier one's and a rejected one leaves
        // it. True when a variable was written.
        bool ApplyEntries(Table const& table, std::vector<Entry>& entries)
        {
            bool written = false;
            for (unsigned int index = 0; index < table.Count; ++index)
            {
                Key const& key = table.Keys[index];
                // The last line of the key in each run of one file's lines, in reading order.
                std::vector<Entry*> lastOfFile;
                for (Entry& entry : entries)
                {
                    if (_stricmp(entry.Section.c_str(), key.Section) != 0 ||
                        _stricmp(entry.Name.c_str(), key.Name) != 0)
                    {
                        continue;
                    }
                    if (!lastOfFile.empty() && lastOfFile.back()->File == entry.File)
                        lastOfFile.back() = &entry;
                    else
                        lastOfFile.push_back(&entry);
                }

                Entry const* standing = nullptr;
                for (Entry* entry : lastOfFile)
                {
                    if (!ApplyEntry(key, *entry, standing))
                        continue;
                    standing = entry;
                    written = true;
                }
            }
            return written;
        }

        void ReportDeclaration(Key const& key, char const* problem)
        {
            Report("decomp_extended : *** ERROR: [%s] %s: %s\n", key.Section,
                             key.Name, problem);
        }

        void ReportHeld(Key const& key, std::string const& held, std::string const& expected)
        {
            Report("decomp_extended : *** ERROR: the variable of [%s] %s holds %s, its "
                             "declaration gives %s\n",
                             key.Section, key.Name, held.c_str(), expected.c_str());
        }

        // Checks a declaration of the types that are not plain numbers; see CheckDeclaration.
        void CheckOtherDeclaration(Key const& key)
        {
            switch (key.Type)
            {
            case TYPE_TEXT:
            {
                char const* const held = static_cast<char const*>(key.Variable);
                if (strlen(key.DefaultText) + 1 > key.Capacity)
                    ReportDeclaration(key, "the default does not fit the buffer");
                else if (strcmp(held, key.DefaultText) != 0)
                    ReportHeld(key, std::string("'") + held + "'", DescribeDefault(key));
                break;
            }
            case TYPE_COLOUR:
            {
                unsigned int const rgba = (unsigned int)key.Default;
                if (key.Form == COLOUR_XRGB && key.AlphaInFile)
                    ReportDeclaration(key, "a COLOUR_XRGB colour has no alpha (use Rgb)");
                else if (MergeColour(key, rgba) != ReadColourBytes(key))
                    ReportHeld(key, FormatNumber("0x%08x", ReadColourBytes(key)),
                               DescribeDefault(key) + " (" +
                                   FormatNumber("0x%08x", MergeColour(key, rgba)) + ")");
                break;
            }
            case TYPE_ENUM:
            {
                int const held = *static_cast<int*>(key.Variable);
                if (FindValue(key, (int)key.Default) == nullptr)
                    ReportDeclaration(key, "the default is none of the names' values");
                else if (held != (int)key.Default)
                    ReportHeld(key, FormatNumber("%.0f", held), DescribeDefault(key));
                break;
            }
            case TYPE_FLAGS:
            {
                unsigned int const held = *static_cast<unsigned int*>(key.Variable);
                if (held != (unsigned int)key.Default)
                    ReportHeld(key, FormatNumber("%.0f", held), DescribeDefault(key));
                break;
            }
            case TYPE_INT_LIST:
            {
                std::vector<int> values;
                if (!ParseIntList(key, key.DefaultText, values))
                {
                    ReportDeclaration(key, "the default is not a list the key takes");
                    break;
                }
                int const* const array = static_cast<int const*>(key.Variable);
                bool same = key.Count == nullptr || *key.Count == values.size();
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
        void CheckDeclaration(Key const& key)
        {
            if (!IsKnownKey(key.Section, key.Name))
            {
                Report(
                    "decomp_extended : *** ERROR: [%s] %s is missing from DecompExtendedNames.inc "
                    "(tools/decomp_extended/generate.py writes it)\n",
                    key.Section, key.Name);
            }

            double const expected = Convert(key, key.Default);
            double held = 0.0;
            bool same = false;
            switch (key.Type)
            {
            case TYPE_FLOAT:
                held = *static_cast<float*>(key.Variable);
                same = *static_cast<float*>(key.Variable) == (float)expected;
                break;
            case TYPE_DOUBLE:
                held = *static_cast<double*>(key.Variable);
                same = held == expected;
                break;
            case TYPE_INT:
                held = *static_cast<int*>(key.Variable);
                same = held == expected;
                break;
            case TYPE_BOOL:
                held = *static_cast<bool*>(key.Variable) ? 1.0 : 0.0;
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
                                 key.Section, key.Name, held, expected);
            }
        }

        bool SameKeyName(Key const& left, Key const& right)
        {
            return _stricmp(left.Section, right.Section) == 0 &&
                   _stricmp(left.Name, right.Name) == 0;
        }

        // Tables in different modules may bind the same type and default to separate variables.
        bool SameDeclaration(Key const& left, Key const& right)
        {
            if (left.Type != right.Type || left.Default != right.Default)
                return false;
            if (left.DefaultText == nullptr || right.DefaultText == nullptr)
                return left.DefaultText == right.DefaultText;
            return strcmp(left.DefaultText, right.DefaultText) == 0;
        }

        // A key twice in one table is a mistake. Another module may declare the same key for its
        // own variable (each side's copy), but with the same type and default.
        void CheckDuplicate(Registry const& registry, Key const* keys, unsigned int index)
        {
            Key const& key = keys[index];
            for (unsigned int other = 0; other < index; ++other)
            {
                if (!SameKeyName(key, keys[other]))
                    continue;
                ReportDeclaration(key, "declared twice in one table");
                return;
            }
            for (Table const& table : registry.Tables)
            {
                for (unsigned int other = 0; other < table.Count; ++other)
                {
                    Key const& declared = table.Keys[other];
                    if (!SameKeyName(key, declared) || SameDeclaration(key, declared))
                        continue;
                    ReportDeclaration(key, "another table declares it with another type or "
                                           "default");
                    return;
                }
            }
        }

        // The file name looked for when freelancer.ini names none.
        const char DEFAULT_FILE_NAME[] = "decomp_extended.ini";
        // The [Data] decomp_extended value that switches the file off (an empty value does too).
        const char OFF_VALUE[] = "none";

        // The text without blanks or tabs at either end; null gives the empty text.
        std::string TrimBlanks(char const* text)
        {
            if (text == nullptr)
                return std::string();
            std::string trimmed(text);
            std::string::size_type const first = trimmed.find_first_not_of(" \t");
            if (first == std::string::npos)
                return std::string();
            std::string::size_type const last = trimmed.find_last_not_of(" \t");
            return trimmed.substr(first, last - first + 1);
        }

        bool IsAbsolutePath(char const* path)
        {
            return path[0] == '\\' || path[0] == '/' || (path[0] != '\0' && path[1] == ':');
        }

        // The full path of name in folder; with dataFileSystem, in the data file system's folder.
        // Empty when there is no such folder.
        void FullPath(char* fullPath, char const* folder, char const* name, bool dataFileSystem)
        {
            char joined[PATH_CHARS];
            if (dataFileSystem)
                GetFileSysPath(joined, name, DALib::g_DataFileSystem);
            else if (folder != nullptr)
                _makepath(joined, nullptr, folder, name, nullptr);
            else
                strcpy_s(joined, name);

            fullPath[0] = '\0';
            if (joined[0] == '\0')
                return;
            if (_fullpath(fullPath, joined, PATH_CHARS) == nullptr)
                strcpy_s(fullPath, PATH_CHARS, joined);
        }

        // A file (not a folder) exists at path.
        bool FileExists(char const* path)
        {
            if (path[0] == '\0')
                return false;
            DWORD const attributes = GetFileAttributesA(path);
            return attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        }

        // The folder of the process's EXE, empty when it cannot be found.
        void GetExeFolder(char* folder)
        {
            folder[0] = '\0';
            DWORD const length = GetModuleFileNameA(nullptr, folder, PATH_CHARS);
            if (length == 0 || length >= PATH_CHARS)
            {
                folder[0] = '\0';
                return;
            }
            char* const lastSlash = strrchr(folder, '\\');
            if (lastSlash != nullptr)
                *lastSlash = '\0';
            else
                folder[0] = '\0';
        }
    } // namespace

    // Applies previously read settings to the new table. The callback runs under the lock.
    void Register(Key const* keys, unsigned int count, void (*changed)())
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        DoublePrecision precision;

        for (unsigned int index = 0; index < count; ++index)
        {
            CheckDeclaration(keys[index]);
            CheckDuplicate(registry, keys, index);
        }

        Table const table = {keys, count, changed};
        registry.Tables.push_back(table);
        if (ApplyEntries(table, registry.Entries) && changed != nullptr)
            changed();
    }

    void Unregister(Key const* keys)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        for (std::vector<Table>::iterator it = registry.Tables.begin();
             it != registry.Tables.end(); ++it)
        {
            if (it->Keys == keys)
            {
                registry.Tables.erase(it);
                return;
            }
        }
    }

    // Helpers of GetText and SetText.
    namespace
    {
        // The first registered declaration of the key; null when none declares it. The caller
        // holds the registry's lock.
        Key const* FindRegistered(Registry const& registry, char const* section, char const* name)
        {
            for (Table const& table : registry.Tables)
            {
                for (unsigned int index = 0; index < table.Count; ++index)
                {
                    Key const& key = table.Keys[index];
                    if (_stricmp(key.Section, section) == 0 && _stricmp(key.Name, name) == 0)
                        return &key;
                }
            }
            return nullptr;
        }

        // The colour a variable holds, red in the low byte (the reverse of ColourInLayout).
        unsigned int HeldColour(Key const& key)
        {
            unsigned int const bytes = ReadColourBytes(key);
            unsigned int const alpha = key.AlphaInFile ? bytes >> 24 & 0xff : 0xff;
            if (key.Form == COLOUR_BGRA)
                return (bytes >> 16 & 0xff) | (bytes & 0xff00) | (bytes & 0xff) << 16 | alpha << 24;
            if (key.Form == COLOUR_XRGB)
                return (bytes >> 8 & 0xff) | (bytes >> 16 & 0xff) << 8 | (bytes >> 24) << 16 |
                       0xffu << 24;
            return (bytes & 0x00ffffffu) | alpha << 24;
        }

        // The value a variable holds as the file writes it.
        std::string HeldValue(Key const& key)
        {
            switch (key.Type)
            {
            case TYPE_FLOAT:
            {
                double value = *static_cast<float*>(key.Variable);
                if (key.ValueConversion == CONVERSION_SQUARE)
                    value = std::sqrt(value);
                return FormatNumber("%.7g", value);
            }
            case TYPE_DOUBLE:
            {
                double value = *static_cast<double*>(key.Variable);
                if (key.ValueConversion == CONVERSION_SQUARE)
                    value = std::sqrt(value);
                return FormatNumber("%.15g", value);
            }
            case TYPE_INT:
                return FormatNumber("%.0f", *static_cast<int*>(key.Variable));
            case TYPE_BOOL:
                return *static_cast<bool*>(key.Variable) ? "true" : "false";
            case TYPE_TEXT:
            {
                std::string text = static_cast<char const*>(key.Variable);
                if (key.Form != TEXT_LIST)
                    return text;
                std::string spaced;
                for (char const character : text)
                    spaced += character == ',' ? std::string(", ") : std::string(1, character);
                return spaced;
            }
            case TYPE_COLOUR:
                return FormatColour(key, HeldColour(key));
            case TYPE_ENUM:
            {
                int const value = *static_cast<int*>(key.Variable);
                EnumName const* const name = FindValue(key, value);
                return name != nullptr ? name->Name : FormatNumber("%.0f", value);
            }
            case TYPE_FLAGS:
                return FlagNames(key, *static_cast<unsigned int*>(key.Variable));
            case TYPE_INT_LIST:
            {
                int const* const array = static_cast<int const*>(key.Variable);
                unsigned int const count = key.Count != nullptr ? *key.Count : key.Capacity;
                std::string list;
                for (unsigned int index = 0; index < count && index < key.Capacity; ++index)
                {
                    if (index != 0)
                        list += ", ";
                    list += FormatNumber("%.0f", array[index]);
                }
                return list;
            }
            }
            return "";
        }
    } // namespace

    int GetText(char const* section, char const* name, char* buffer, unsigned int capacity)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        Key const* const key = FindRegistered(registry, section, name);
        if (key == nullptr)
        {
            if (buffer != nullptr && capacity > 0)
                buffer[0] = '\0';
            return -1;
        }
        DoublePrecision precision;
        std::string const value = HeldValue(*key);
        if (buffer != nullptr && capacity > 0)
            strncpy_s(buffer, capacity, value.c_str(), _TRUNCATE);
        return (int)value.size();
    }

    // Every table that declares the key gets the value; the entry stays for later tables.
    bool SetText(char const* section, char const* name, char const* text, char const* origin,
                 bool mustMatchAllowed)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        DoublePrecision precision;

        Entry entry = {origin, section, name, text, false};
        Key const* const first = FindRegistered(registry, section, name);
        if (first == nullptr)
        {
            ReportEntry(entry, "unknown key, or its module is not loaded");
            return false;
        }
        if (first->Side == SIDE_MUST_MATCH && !mustMatchAllowed)
        {
            ReportEntry(entry, "client and server must agree on this key; it is set at start only");
            return false;
        }
        // The text is checked on the first declaration; a refused text changes no variable.
        if (!ApplyEntry(*first, entry, nullptr))
            return false;

        for (Table const& table : registry.Tables)
        {
            bool written = false;
            for (unsigned int index = 0; index < table.Count; ++index)
            {
                Key const& key = table.Keys[index];
                if (_stricmp(key.Section, section) != 0 || _stricmp(key.Name, name) != 0)
                    continue;
                if (&key == first || ApplyEntry(key, entry, nullptr))
                    written = true;
            }
            if (written && table.Changed != nullptr)
                table.Changed();
        }

        // The latest value of this origin replaces the earlier one of the same key.
        std::vector<Entry>& entries = registry.Entries;
        for (std::vector<Entry>::iterator it = entries.begin(); it != entries.end();)
        {
            bool const same = it->File == entry.File && _stricmp(it->Section.c_str(), section) == 0 &&
                              _stricmp(it->Name.c_str(), name) == 0;
            it = same ? entries.erase(it) : it + 1;
        }
        entries.push_back(entry);
        return true;
    }

    // Switches to live FDUMP output and flushes messages from early registration.
    void ReportCollected()
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        registry.HandlerReady = true;
        for (PendingLine const& line : registry.Pending)
            g_Fdump(line.Severity, "%s", line.Text.c_str());
        registry.Pending.clear();
    }

    // Helpers of the loading functions below.
    namespace
    {
        // Reads the file at fullPath and keeps its lines after those of the files read before.
        // False (and a message) when the file cannot be opened. The caller holds the registry's
        // lock.
        bool ReadFile(Registry& registry, char const* fullPath)
        {
            INIReader reader;
            if (!reader.Open(fullPath, false))
            {
                Report("%s : *** ERROR: decomp_extended file not found\n", fullPath);
                return false;
            }

            while (reader.ReadHeader())
            {
                char const* const section = reader.GetHeaderPtr();
                if (!IsKnownSection(section))
                {
                    Report("%s : *** ERROR: [%s]: unknown section, its keys are ignored\n",
                           fullPath, section);
                    continue;
                }
                while (reader.ReadValue())
                {
                    char const* const value = reader.GetValueString();
                    Entry entry = {fullPath, section, reader.GetNamePtr(),
                                   value != nullptr ? value : "", false};
                    if (!IsKnownKey(section, entry.Name.c_str()))
                    {
                        ReportEntry(entry, "unknown key");
                        continue;
                    }
                    registry.Entries.push_back(entry);
                }
            }
            return true;
        }

        // Writes the kept lines into every registered table's variables and calls the changed
        // function of each table that got a value, once. The caller holds the registry's lock.
        void ApplyAll(Registry& registry)
        {
            for (Table const& table : registry.Tables)
            {
                if (ApplyEntries(table, registry.Entries) && table.Changed != nullptr)
                    table.Changed();
            }
        }
    } // namespace

    // The first call claims the load even when the file is absent or disabled.
    void LoadAtStart(char const* iniPath, char const* dataPath)
    {
        {
            Registry& registry = GetRegistry();
            std::lock_guard<std::mutex> guard(registry.Lock);
            if (registry.ConfigRead)
                return;
            registry.ConfigRead = true;
        }

        char exeFolder[PATH_CHARS];
        GetExeFolder(exeFolder);
        LoadConfigured(iniPath, exeFolder, dataPath);
    }

    // Reads the selected files in order, then applies the combined entries once.
    bool LoadConfigured(char const* iniPath, char const* exeFolder, char const* dataPath)
    {
        // The last [Data] decomp_extended line of freelancer.ini, wherever it stands.
        bool named = false;
        std::string name;
        INIReader reader;
        if (iniPath != nullptr && reader.Open(iniPath, false))
        {
            while (reader.ReadHeader())
            {
                if (!reader.IsHeader("Data"))
                    continue;
                while (reader.ReadValue())
                {
                    if (!reader.IsValue("decomp_extended"))
                        continue;
                    named = true;
                    name = TrimBlanks(reader.GetValueString());
                }
            }
            reader.Close();
        }

        if (named && (name.empty() || _stricmp(name.c_str(), OFF_VALUE) == 0))
        {
            std::lock_guard<std::mutex> guard(GetRegistry().Lock);
            Notice("decomp_extended : switched off by [Data] decomp_extended in %s, every key "
                   "keeps its default\n",
                   iniPath);
            return false;
        }
        if (!named)
            name = DEFAULT_FILE_NAME;

        // An absolute path: that file alone. A relative name: the data folder's file, then the
        // one beside the EXE, whose lines come later and so take precedence.
        char candidates[2][PATH_CHARS];
        unsigned int candidateCount = 0;
        if (IsAbsolutePath(name.c_str()))
        {
            FullPath(candidates[candidateCount++], nullptr, name.c_str(), false);
        }
        else
        {
            FullPath(candidates[candidateCount++], dataPath, name.c_str(), dataPath == nullptr);
            if (exeFolder != nullptr && exeFolder[0] != '\0')
                FullPath(candidates[candidateCount++], exeFolder, name.c_str(), false);
        }

        char const* found[2] = {nullptr, nullptr};
        unsigned int foundCount = 0;
        for (unsigned int index = 0; index < candidateCount; ++index)
        {
            if (!FileExists(candidates[index]))
                continue;
            if (foundCount == 1 && _stricmp(candidates[index], found[0]) == 0)
                continue;
            found[foundCount++] = candidates[index];
        }

        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        if (foundCount == 0)
        {
            if (named)
            {
                Report("%s : *** ERROR: decomp_extended file not found (beside the EXE or in the "
                       "data folder), every key keeps its default\n",
                       name.c_str());
            }
            else
            {
                Notice("decomp_extended : no %s beside the EXE or in the data folder, every key "
                       "keeps its default\n",
                       DEFAULT_FILE_NAME);
            }
            return false;
        }

        if (foundCount == 1)
        {
            Notice("decomp_extended : reading %s\n", found[0]);
        }
        else
        {
            Notice("decomp_extended : reading %s, then %s; the values of the file beside the EXE "
                   "take precedence\n",
                   found[0], found[1]);
        }

        DoublePrecision precision;
        bool read = false;
        for (unsigned int index = 0; index < foundCount; ++index)
        {
            if (ReadFile(registry, found[index]))
                read = true;
        }
        if (read)
            ApplyAll(registry);
        return read;
    }

    // Appends one file and reapplies all saved entries to every registered table.
    bool Load(char const* relPath, char const* dataPath)
    {
        char fullPath[PATH_CHARS];
        bool const absolute = relPath[0] == '\\' || (relPath[0] != '\0' && relPath[1] == ':');
        if (dataPath == nullptr || absolute)
            GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);
        else
            _makepath(fullPath, nullptr, dataPath, relPath, nullptr);

        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        DoublePrecision precision;
        if (!ReadFile(registry, fullPath))
            return false;
        ApplyAll(registry);
        return true;
    }
} // namespace DecompExtended
