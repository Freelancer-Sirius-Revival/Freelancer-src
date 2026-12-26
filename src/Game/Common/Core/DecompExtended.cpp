// Reads decomp_extended.ini and sets the variables of the key tables (Common/DecompExtended.h).
//
// The lines of the files are kept in reading order, because Server.dll and Content.dll register
// their tables after the files are read. DecompExtendedNames.inc has the keys of all modules, so
// that a key of a module that is not loaded is not reported as unknown.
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
        const size_t COLOUR_COMPONENTS = 3;
        const size_t COLOUR_COMPONENTS_WITH_ALPHA = 4;
        const unsigned int COLOUR_ALPHA_MASK = 0xff000000u;
        const unsigned int COLOUR_RGBA_MASK = 0xffffffffu;
        const unsigned int COLOUR_RGB_MASK = 0x00ffffffu;
        const unsigned int COLOUR_XRGB_MASK = 0xffffff00u;

        struct KeyName
        {
            const char* Section;
            const char* Name;
        };

        // The keys of all modules.
        const KeyName KEY_NAMES[] = {
#include "DecompExtendedNames.inc"
        };

        struct Entry
        {
            std::string File;
            std::string Section;
            std::string Name;
            std::string Value;
            // The line was logged.
            bool Reported;
        };

        struct Table
        {
            const Key* Keys;
            unsigned int Count;
            void (*Changed)();
        };

        struct PendingLine
        {
            int Severity;
            std::string Text;
        };

        struct Registry
        {
            std::mutex Lock;
            std::vector<Table> Tables;
            std::vector<Entry> Entries;
            // Kept until ReportCollected.
            std::vector<PendingLine> Pending;
            bool HandlerReady = false;
            bool ConfigRead = false;
        };

        // Built at the first use: static initialisers of other files register their tables.
        Registry& GetRegistry()
        {
            static Registry registry;
            return registry;
        }

        // Keeps the line until ReportCollected: before the game sets its FDUMP handler, DACOM's
        // default handler shows a message box. The caller holds the lock.
        void WriteLine(int severity, const char* format, va_list args)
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

        void Report(const char* format, ...)
        {
            va_list args;
            va_start(args, format);
            WriteLine(FDUMP_ERROR, format, args);
            va_end(args);
        }

        void Notice(const char* format, ...)
        {
            va_list args;
            va_start(args, format);
            WriteLine(FDUMP_NOTICE, format, args);
            va_end(args);
        }

        // Sets the FPU to double precision while it exists. Direct3D switches the main thread of
        // the client to single precision, and a computed value would then differ from the default
        // in the code.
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

            DoublePrecision(const DoublePrecision&) = delete;
            DoublePrecision& operator=(const DoublePrecision&) = delete;

        private:
            unsigned int m_Saved = 0;
        };

        bool IsKnownSection(const char* section)
        {
            for (const KeyName& known : KEY_NAMES)
            {
                if (_stricmp(known.Section, section) == 0)
                    return true;
            }
            return false;
        }

        bool IsKnownKey(const char* section, const char* name)
        {
            for (const KeyName& known : KEY_NAMES)
            {
                if (_stricmp(known.Section, section) == 0 && _stricmp(known.Name, name) == 0)
                    return true;
            }
            return false;
        }

        bool IsBlank(const char* text)
        {
            while (*text == ' ' || *text == '\t')
                ++text;
            return *text == '\0';
        }

        // Without blanks at both ends.
        std::string Trim(const char* begin, const char* end)
        {
            while (begin < end && (*begin == ' ' || *begin == '\t'))
                ++begin;
            while (end > begin && (end[-1] == ' ' || end[-1] == '\t'))
                --end;
            return std::string(begin, end);
        }

        std::string Trim(const char* text)
        {
            return Trim(text, text + strlen(text));
        }

        // A blank text is an empty list. False when an item is empty.
        bool SplitList(const char* text, std::vector<std::string>& items)
        {
            items.clear();
            if (IsBlank(text))
                return true;
            for (;;)
            {
                const char* const comma = strchr(text, ',');
                const char* const end = comma != nullptr ? comma : text + strlen(text);
                items.push_back(Trim(text, end));
                if (items.back().empty())
                    return false;
                if (comma == nullptr)
                    return true;
                text = comma + 1;
            }
        }

        bool ParseNumber(const char* text, double& out)
        {
            char* end = nullptr;
            const double value = strtod(text, &end);
            if (end == text || !IsBlank(end) || !std::isfinite(value))
                return false;
            out = value;
            return true;
        }

        bool ParseInt(const char* text, int& out)
        {
            char* end = nullptr;
            errno = 0;
            const long value = strtol(text, &end, 10);
            if (end == text || !IsBlank(end) || errno == ERANGE)
                return false;
            out = (int)value;
            return true;
        }

        bool ParseBool(const char* text, bool& out)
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

        bool ParseIntList(const Key& key, const char* text, std::vector<int>& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            if (key.Count == nullptr ? items.size() != key.Capacity
                                       : items.size() > key.Capacity)
                return false;
            out.clear();
            for (const std::string& item : items)
            {
                int value = 0;
                if (!ParseInt(item.c_str(), value) || value < key.Min || value > key.Max)
                    return false;
                out.push_back(value);
            }
            return true;
        }

        const EnumName* FindName(const Key& key, const char* name)
        {
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                if (_stricmp(key.Names[index].Name, name) == 0)
                    return &key.Names[index];
            }
            return nullptr;
        }

        bool ParseFlags(const Key& key, const char* text, unsigned int& out)
        {
            std::vector<std::string> items;
            if (!SplitList(text, items))
                return false;
            unsigned int value = 0;
            for (const std::string& item : items)
            {
                const EnumName* const name = FindName(key, item.c_str());
                if (name == nullptr)
                    return false;
                value |= (unsigned int)name->Value;
            }
            out = value;
            return true;
        }

        const EnumName* FindValue(const Key& key, int value)
        {
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                if (key.Names[index].Value == value)
                    return &key.Names[index];
            }
            return nullptr;
        }

        // The names whose bits are all set, separated by ", ".
        std::string FlagNames(const Key& key, unsigned int value)
        {
            std::string names;
            for (unsigned int index = 0; index < key.NameCount; ++index)
            {
                const unsigned int bits = (unsigned int)key.Names[index].Value;
                if (bits == 0 || (value & bits) != bits)
                    continue;
                if (!names.empty())
                    names += ", ";
                names += key.Names[index].Name;
            }
            return names;
        }

        // Red in the low byte. Without an alpha in the file the default's alpha is used.
        bool ParseColour(const Key& key, const char* text, unsigned int& out)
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
                const unsigned int shift = index * 8;
                packed = (packed & ~(0xffu << shift)) | (unsigned int)component << shift;
            }
            out = packed;
            return true;
        }

        // mask receives the bytes that the key owns. The others keep the value of the variable.
        unsigned int ColourInLayout(const Key& key, unsigned int rgba, unsigned int& mask)
        {
            const unsigned int red = rgba & 0xff;
            const unsigned int green = rgba >> 8 & 0xff;
            const unsigned int blue = rgba >> 16 & 0xff;
            const unsigned int alpha = rgba >> 24 & 0xff;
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

        unsigned int ReadColourBytes(const Key& key)
        {
            unsigned int bytes = 0;
            memcpy(&bytes, key.Variable, sizeof(bytes));
            return bytes;
        }

        unsigned int MergeColour(const Key& key, unsigned int rgba)
        {
            unsigned int mask = 0;
            const unsigned int value = ColourInLayout(key, rgba, mask);
            return (ReadColourBytes(key) & ~mask) | (value & mask);
        }

        std::string FormatColour(const Key& key, unsigned int rgba)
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

        // A valid name for a file or folder in Windows.
        bool IsFileName(const std::string& text)
        {
            if (text.empty() || text.back() == '.' || text.back() == ' ')
                return false;
            for (const char character : text)
            {
                if ((unsigned char)character < ' ' || strchr("<>:\"/\\|?*", character) != nullptr)
                    return false;
            }
            return true;
        }

        bool ParseText(const Key& key, const char* text, std::string& out)
        {
            if (key.Form == TEXT_LIST)
            {
                std::vector<std::string> items;
                if (!SplitList(text, items))
                    return false;
                out.clear();
                for (const std::string& item : items)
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

        double Convert(const Key& key, double value)
        {
            if (key.ValueConversion == CONVERSION_SQUARE)
                return value * value;
            return value;
        }

        std::string FormatNumber(const char* format, double value)
        {
            char text[0x40];
            snprintf(text, sizeof(text), format, value);
            return text;
        }

        // For the message about a refused value.
        std::string DescribeRange(const Key& key, double lowest, double highest, const char* each)
        {
            const bool hasMin = key.Min > lowest;
            const bool hasMax = key.Max < highest;
            if (hasMin && hasMax)
                return std::string(each) + "from " + FormatNumber("%.9g", key.Min) + " to " +
                       FormatNumber("%.9g", key.Max);
            if (hasMin)
                return std::string(each) + "of at least " + FormatNumber("%.9g", key.Min);
            if (hasMax)
                return std::string(each) + "of at most " + FormatNumber("%.9g", key.Max);
            return "";
        }

        std::string JoinNames(const Key& key)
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

        // For the message about a refused value.
        std::string DescribeAllowed(const Key& key)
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

        std::string DescribeDefault(const Key& key)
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
                const EnumName* const name = FindValue(key, (int)key.Default);
                return name != nullptr ? name->Name : FormatNumber("%.0f", key.Default);
            }
            case TYPE_FLAGS:
            {
                const std::string names = FlagNames(key, (unsigned int)key.Default);
                return names.empty() ? "nothing" : names;
            }
            default:
                return FormatNumber("%.9g", key.Default);
            }
        }

        // Reports a line only once, also when several tables have the key.
        void ReportEntry(Entry& entry, const char* problem)
        {
            if (entry.Reported)
                return;
            entry.Reported = true;
            Report("%s : *** ERROR: [%s] %s = %s: %s\n", entry.File.c_str(),
                   entry.Section.c_str(), entry.Name.c_str(), entry.Value.c_str(), problem);
        }

        // standing is the line of an earlier file whose value the variable has, null for the
        // default.
        std::string DescribeKept(const Key& key, const Entry* standing)
        {
            if (standing == nullptr)
                return "the default " + DescribeDefault(key) + " stays";
            return "the value " + standing->Value + " of " + standing->File + " stays";
        }

        void ReportRejected(const Key& key, Entry& entry, const Entry* standing)
        {
            const std::string problem =
                "allowed is " + DescribeAllowed(key) + "; " + DescribeKept(key, standing);
            ReportEntry(entry, problem.c_str());
        }

        // False when the value is refused. For standing see DescribeKept.
        bool ApplyText(const Key& key, Entry& entry, const Entry* standing)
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
                    const std::string problem = std::string("file not found (") + fullPath +
                                                "); " + DescribeKept(key, standing);
                    ReportEntry(entry, problem.c_str());
                    return false;
                }
            }
            memcpy(key.Variable, value.c_str(), value.size() + 1);
            return true;
        }

        // False when the value is refused. For standing see DescribeKept.
        bool ApplyEntry(const Key& key, Entry& entry, const Entry* standing)
        {
            const char* const text = entry.Value.c_str();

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
                const unsigned int bytes = MergeColour(key, rgba);
                memcpy(key.Variable, &bytes, sizeof(bytes));
                return true;
            }
            case TYPE_ENUM:
            {
                const EnumName* const name = FindName(key, Trim(text).c_str());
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
            const double stored = Convert(key, value);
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

        // The last line of a key counts within a file, and a later file wins over an earlier one. A
        // refused value leaves the earlier one. True when a variable was set.
        bool ApplyEntries(const Table& table, std::vector<Entry>& entries)
        {
            bool written = false;
            for (unsigned int index = 0; index < table.Count; ++index)
            {
                const Key& key = table.Keys[index];
                // The last line of each file.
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

                const Entry* standing = nullptr;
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

        void ReportDeclaration(const Key& key, const char* problem)
        {
            Report("decomp_extended : *** ERROR: [%s] %s: %s\n", key.Section,
                             key.Name, problem);
        }

        void ReportHeld(const Key& key, const std::string& held, const std::string& expected)
        {
            Report("decomp_extended : *** ERROR: the variable of [%s] %s holds %s, its "
                             "declaration gives %s\n",
                             key.Section, key.Name, held.c_str(), expected.c_str());
        }

        void CheckOtherDeclaration(const Key& key)
        {
            switch (key.Type)
            {
            case TYPE_TEXT:
            {
                const char* const held = static_cast<const char*>(key.Variable);
                if (strlen(key.DefaultText) + 1 > key.Capacity)
                    ReportDeclaration(key, "the default does not fit the buffer");
                else if (strcmp(held, key.DefaultText) != 0)
                    ReportHeld(key, std::string("'") + held + "'", DescribeDefault(key));
                break;
            }
            case TYPE_COLOUR:
            {
                const unsigned int rgba = (unsigned int)key.Default;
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
                const int held = *static_cast<int*>(key.Variable);
                if (FindValue(key, (int)key.Default) == nullptr)
                    ReportDeclaration(key, "the default is none of the names' values");
                else if (held != (int)key.Default)
                    ReportHeld(key, FormatNumber("%.0f", held), DescribeDefault(key));
                break;
            }
            case TYPE_FLAGS:
            {
                const unsigned int held = *static_cast<unsigned int*>(key.Variable);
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
                const int* const array = static_cast<const int*>(key.Variable);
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

        // Reports mistakes in the code: a key missing from DecompExtendedNames.inc, or a variable
        // that does not have its default. The key works all the same.
        void CheckDeclaration(const Key& key)
        {
            if (!IsKnownKey(key.Section, key.Name))
            {
                Report(
                    "decomp_extended : *** ERROR: [%s] %s is missing from DecompExtendedNames.inc "
                    "(tools/decomp_extended/generate.py writes it)\n",
                    key.Section, key.Name);
            }

            const double expected = Convert(key, key.Default);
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

        bool SameKeyName(const Key& left, const Key& right)
        {
            return _stricmp(left.Section, right.Section) == 0 &&
                   _stricmp(left.Name, right.Name) == 0;
        }

        bool SameDeclaration(const Key& left, const Key& right)
        {
            if (left.Type != right.Type || left.Default != right.Default)
                return false;
            if (left.DefaultText == nullptr || right.DefaultText == nullptr)
                return left.DefaultText == right.DefaultText;
            return strcmp(left.DefaultText, right.DefaultText) == 0;
        }

        // Another table can have the same key for a variable of its own, with the same type and
        // default.
        void CheckDuplicate(const Registry& registry, const Key* keys, unsigned int index)
        {
            const Key& key = keys[index];
            for (unsigned int other = 0; other < index; ++other)
            {
                if (!SameKeyName(key, keys[other]))
                    continue;
                ReportDeclaration(key, "declared twice in one table");
                return;
            }
            for (const Table& table : registry.Tables)
            {
                for (unsigned int other = 0; other < table.Count; ++other)
                {
                    const Key& declared = table.Keys[other];
                    if (!SameKeyName(key, declared) || SameDeclaration(key, declared))
                        continue;
                    ReportDeclaration(key, "another table declares it with another type or "
                                           "default");
                    return;
                }
            }
        }

        const char DEFAULT_FILE_NAME[] = "decomp_extended.ini";
        // An empty value does the same.
        const char OFF_VALUE[] = "none";

        std::string TrimBlanks(const char* text)
        {
            if (text == nullptr)
                return std::string();
            std::string trimmed(text);
            const std::string::size_type first = trimmed.find_first_not_of(" \t");
            if (first == std::string::npos)
                return std::string();
            const std::string::size_type last = trimmed.find_last_not_of(" \t");
            return trimmed.substr(first, last - first + 1);
        }

        bool IsAbsolutePath(const char* path)
        {
            return path[0] == '\\' || path[0] == '/' || (path[0] != '\0' && path[1] == ':');
        }

        // Empty when the folder is not known. With dataFileSystem name is relative to the data
        // folder.
        void FullPath(char* fullPath, const char* folder, const char* name, bool dataFileSystem)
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

        bool FileExists(const char* path)
        {
            if (path[0] == '\0')
                return false;
            const DWORD attributes = GetFileAttributesA(path);
            return attributes != INVALID_FILE_ATTRIBUTES &&
                   (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
        }

        void GetExeFolder(char* folder)
        {
            folder[0] = '\0';
            const DWORD length = GetModuleFileNameA(nullptr, folder, PATH_CHARS);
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

    // changed runs while the lock is held.
    void Register(const Key* keys, unsigned int count, void (*changed)())
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        DoublePrecision precision;

        for (unsigned int index = 0; index < count; ++index)
        {
            CheckDeclaration(keys[index]);
            CheckDuplicate(registry, keys, index);
        }

        const Table table = {keys, count, changed};
        registry.Tables.push_back(table);
        if (ApplyEntries(table, registry.Entries) && changed != nullptr)
            changed();
    }

    void Unregister(const Key* keys)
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

    namespace
    {
        // The caller holds the lock.
        const Key* FindRegistered(const Registry& registry, const char* section, const char* name)
        {
            for (const Table& table : registry.Tables)
            {
                for (unsigned int index = 0; index < table.Count; ++index)
                {
                    const Key& key = table.Keys[index];
                    if (_stricmp(key.Section, section) == 0 && _stricmp(key.Name, name) == 0)
                        return &key;
                }
            }
            return nullptr;
        }

        // The reverse of ColourInLayout.
        unsigned int HeldColour(const Key& key)
        {
            const unsigned int bytes = ReadColourBytes(key);
            const unsigned int alpha = key.AlphaInFile ? bytes >> 24 & 0xff : 0xff;
            if (key.Form == COLOUR_BGRA)
                return (bytes >> 16 & 0xff) | (bytes & 0xff00) | (bytes & 0xff) << 16 | alpha << 24;
            if (key.Form == COLOUR_XRGB)
                return (bytes >> 8 & 0xff) | (bytes >> 16 & 0xff) << 8 | (bytes >> 24) << 16 |
                       0xffu << 24;
            return (bytes & 0x00ffffffu) | alpha << 24;
        }

        // As the file has it.
        std::string HeldValue(const Key& key)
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
                std::string text = static_cast<const char*>(key.Variable);
                if (key.Form != TEXT_LIST)
                    return text;
                std::string spaced;
                for (const char character : text)
                    spaced += character == ',' ? std::string(", ") : std::string(1, character);
                return spaced;
            }
            case TYPE_COLOUR:
                return FormatColour(key, HeldColour(key));
            case TYPE_ENUM:
            {
                const int value = *static_cast<int*>(key.Variable);
                const EnumName* const name = FindValue(key, value);
                return name != nullptr ? name->Name : FormatNumber("%.0f", value);
            }
            case TYPE_FLAGS:
                return FlagNames(key, *static_cast<unsigned int*>(key.Variable));
            case TYPE_INT_LIST:
            {
                const int* const array = static_cast<const int*>(key.Variable);
                const unsigned int count = key.Count != nullptr ? *key.Count : key.Capacity;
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

    int GetText(const char* section, const char* name, char* buffer, unsigned int capacity)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        const Key* const key = FindRegistered(registry, section, name);
        if (key == nullptr)
        {
            if (buffer != nullptr && capacity > 0)
                buffer[0] = '\0';
            return -1;
        }
        DoublePrecision precision;
        const std::string value = HeldValue(*key);
        if (buffer != nullptr && capacity > 0)
            strncpy_s(buffer, capacity, value.c_str(), _TRUNCATE);
        return (int)value.size();
    }

    bool SetText(const char* section, const char* name, const char* text, const char* origin,
                 bool mustMatchAllowed)
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        DoublePrecision precision;

        Entry entry = {origin, section, name, text, false};
        const Key* const first = FindRegistered(registry, section, name);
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
        // A refused value changes no variable.
        if (!ApplyEntry(*first, entry, nullptr))
            return false;

        for (const Table& table : registry.Tables)
        {
            bool written = false;
            for (unsigned int index = 0; index < table.Count; ++index)
            {
                const Key& key = table.Keys[index];
                if (_stricmp(key.Section, section) != 0 || _stricmp(key.Name, name) != 0)
                    continue;
                if (&key == first || ApplyEntry(key, entry, nullptr))
                    written = true;
            }
            if (written && table.Changed != nullptr)
                table.Changed();
        }

        // Tables registered later need the value.
        std::vector<Entry>& entries = registry.Entries;
        for (std::vector<Entry>::iterator it = entries.begin(); it != entries.end();)
        {
            const bool same = it->File == entry.File && _stricmp(it->Section.c_str(), section) == 0 &&
                              _stricmp(it->Name.c_str(), name) == 0;
            it = same ? entries.erase(it) : it + 1;
        }
        entries.push_back(entry);
        return true;
    }

    void ReportCollected()
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.Lock);
        registry.HandlerReady = true;
        for (const PendingLine& line : registry.Pending)
            g_Fdump(line.Severity, "%s", line.Text.c_str());
        registry.Pending.clear();
    }

    namespace
    {
        // Adds the lines of the file to the kept ones. The caller holds the lock.
        bool ReadFile(Registry& registry, const char* fullPath)
        {
            INIReader reader;
            if (!reader.Open(fullPath, false))
            {
                Report("%s : *** ERROR: decomp_extended file not found\n", fullPath);
                return false;
            }

            while (reader.ReadHeader())
            {
                const char* const section = reader.GetHeaderPtr();
                if (!IsKnownSection(section))
                {
                    Report("%s : *** ERROR: [%s]: unknown section, its keys are ignored\n",
                           fullPath, section);
                    continue;
                }
                while (reader.ReadValue())
                {
                    const char* const value = reader.GetValueString();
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

        // The caller holds the lock.
        void ApplyAll(Registry& registry)
        {
            for (const Table& table : registry.Tables)
            {
                if (ApplyEntries(table, registry.Entries) && table.Changed != nullptr)
                    table.Changed();
            }
        }
    } // namespace

    void LoadAtStart(const char* iniPath, const char* dataPath)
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

    bool LoadConfigured(const char* iniPath, const char* exeFolder, const char* dataPath)
    {
        // The last decomp_extended line counts.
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

        // The file in the folder of the EXE comes last and wins.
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

        const char* found[2] = {nullptr, nullptr};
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

    bool Load(const char* relPath, const char* dataPath)
    {
        char fullPath[PATH_CHARS];
        const bool absolute = relPath[0] == '\\' || (relPath[0] != '\0' && relPath[1] == ':');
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
