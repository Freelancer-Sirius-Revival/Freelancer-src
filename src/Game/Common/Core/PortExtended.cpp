// The loader of port_extended.ini and the registry of the key tables the modules declare
// (Common/PortExtended.h).
//
// The file's lines are kept after reading, so a table registered later (Server.dll and
// Content.dll load after DataConfig has read freelancer.ini) gets its values at registration.
// Sections and keys are checked against the names of every module's tables
// (PortExtendedNames.inc), so a key of a module this process never loads is not unknown.
//
// Port-only: no retail counterpart.

#include "Common/PortExtended.h"
#include "PortExtendedInternal.h"
#include "Common/CmnMisc.h"
#include "Common/INIReader.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <float.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace PortExtended
{
    // Types and helpers local to this file.
    namespace
    {
        const unsigned long PATH_CHARS = 0x104;

        struct KeyName
        {
            char const* m_Section;
            char const* m_Name;
        };

        // The section and name of every key the tables of all modules declare.
        const KeyName KEY_NAMES[] = {
#include "PortExtendedNames.inc"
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
        };

        // A module registers its tables from its static initialisers, possibly before this
        // file's own statics are constructed.
        Registry& GetRegistry()
        {
            static Registry registry;
            return registry;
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

        double Convert(CKey const& key, double value)
        {
            if (key.m_Conversion == CONVERSION_SQUARE)
                return value * value;
            return value;
        }

        // What the key takes, for the message about a line it rejects.
        void DescribeAllowed(CKey const& key, char* out, size_t size)
        {
            char const* kind = "a number";
            double lowest = -DBL_MAX;
            double highest = DBL_MAX;
            if (key.m_Type == TYPE_FLOAT)
            {
                lowest = -FLT_MAX;
                highest = FLT_MAX;
            }
            else if (key.m_Type == TYPE_INT)
            {
                kind = "a whole number";
                lowest = (double)INT_MIN;
                highest = (double)INT_MAX;
            }
            bool const hasMin = key.m_Min > lowest;
            bool const hasMax = key.m_Max < highest;

            if (key.m_Type == TYPE_BOOL)
                snprintf(out, size, "true or false");
            else if (hasMin && hasMax)
                snprintf(out, size, "%s from %.9g to %.9g", kind, key.m_Min, key.m_Max);
            else if (hasMin)
                snprintf(out, size, "%s of at least %.9g", kind, key.m_Min);
            else if (hasMax)
                snprintf(out, size, "%s of at most %.9g", kind, key.m_Max);
            else
                snprintf(out, size, "%s", kind);
        }

        void ReportEntry(Entry& entry, char const* problem)
        {
            if (entry.m_Reported)
                return;
            entry.m_Reported = true;
            g_Fdump(FDUMP_ERROR, "%s : *** ERROR: [%s] %s = %s: %s\n", entry.m_File.c_str(),
                    entry.m_Section.c_str(), entry.m_Name.c_str(), entry.m_Value.c_str(),
                    problem);
        }

        void ReportRejected(CKey const& key, Entry& entry)
        {
            char allowed[0x80];
            DescribeAllowed(key, allowed, sizeof(allowed));
            char problem[0x100];
            if (key.m_Type == TYPE_BOOL)
                snprintf(problem, sizeof(problem), "allowed is %s; the default %s stays",
                         allowed, key.m_Default != 0.0 ? "true" : "false");
            else
                snprintf(problem, sizeof(problem), "allowed is %s; the default %.9g stays",
                         allowed, key.m_Default);
            ReportEntry(entry, problem);
        }

        // Writes the entry's value into the key's variable; false (and a message) when the
        // value is not one the key takes.
        bool ApplyEntry(CKey const& key, Entry& entry)
        {
            char const* const text = entry.m_Value.c_str();

            if (key.m_Type == TYPE_BOOL)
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

            if (key.m_Type == TYPE_INT)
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

        // A declaration whose name is missing from PortExtendedNames.inc, or whose variable does
        // not hold its default, is a mistake in the code: reported, the key still works.
        void CheckDeclaration(CKey const& key)
        {
            if (!IsKnownKey(key.m_Section, key.m_Name))
            {
                g_Fdump(FDUMP_ERROR,
                        "port_extended : *** ERROR: [%s] %s is missing from PortExtendedNames.inc "
                        "(tools/port_extended/generate.py writes it)\n",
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
            }
            if (!same)
            {
                g_Fdump(FDUMP_ERROR,
                        "port_extended : *** ERROR: the variable of [%s] %s holds %.17g, its "
                        "declaration gives %.17g\n",
                        key.m_Section, key.m_Name, held, expected);
            }
        }
    } // namespace

    void Register(CKey const* keys, unsigned int count, void (*changed)())
    {
        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        CDoublePrecision precision;

        for (unsigned int index = 0; index < count; ++index)
            CheckDeclaration(keys[index]);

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

    bool Load(char const* relPath)
    {
        char fullPath[PATH_CHARS];
        GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

        INIReader reader;
        if (!reader.Open(fullPath, false))
        {
            g_Fdump(FDUMP_ERROR, "%s : *** ERROR: port_extended file not found\n", fullPath);
            return false;
        }

        Registry& registry = GetRegistry();
        std::lock_guard<std::mutex> guard(registry.m_Lock);
        CDoublePrecision precision;

        std::vector<Entry> entries;
        while (reader.ReadHeader())
        {
            char const* const section = reader.GetHeaderPtr();
            if (!IsKnownSection(section))
            {
                g_Fdump(FDUMP_ERROR,
                        "%s : *** ERROR: [%s]: unknown section, its keys are ignored\n",
                        fullPath, section);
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
} // namespace PortExtended
