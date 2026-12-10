// PortExtended: the keys of port_extended.ini, the port's data file for values the original
// keeps in its code.
//
// freelancer.ini names the file in [Data] (port_extended = port_extended.ini); DataConfig hands
// it to the loader in Common.dll. A module declares its keys in a table next to the code that
// reads them and registers the table with a CRegistration object at file scope. Each variable
// holds the original value from static initialisation and keeps it without the file or without
// its key; a table registered after the file was read gets its values at registration. A value
// outside its range, of the wrong type, or under an unknown section or key is logged once through
// FDUMP and the variable keeps its value.
//
// tools/port_extended/generate.py reads the tables and writes the reference
// docs/ini/port_extended.md, the template bin/port_extended.ini and the name list
// src/Game/Common/Core/PortExtendedNames.inc the loader checks the file against.
//
// Port-only: no retail counterpart.

#pragma once

#include "Exports.h"

#include <cfloat>
#include <climits>

namespace PortExtended
{
    // The type of a key's variable.
    enum KeyType : unsigned char
    {
        TYPE_FLOAT,
        TYPE_DOUBLE,
        TYPE_INT,
        TYPE_BOOL,
    };

    // How the variable holds the file's value: as it is, or squared (a distance the code
    // compares squared is a plain distance in the file).
    enum Conversion : unsigned char
    {
        CONVERSION_NONE,
        CONVERSION_SQUARE,
    };

    // Who reads the key. SIDE_MUST_MATCH: client and server each read it, and both have to hold
    // the same value for the game to stay in step.
    enum KeySide : unsigned char
    {
        SIDE_CLIENT,
        SIDE_SERVER,
        SIDE_BOTH,
        SIDE_MUST_MATCH,
    };

    // One key: its place in the file, the variable it sets and the rules for its value. Default,
    // minimum and maximum are in the file's unit; the minimum and maximum are inclusive.
    class CKey
    {
    public:
        char const* m_Section;
        char const* m_Name;
        KeyType m_Type;
        void* m_Variable;
        double m_Default;
        double m_Min;
        double m_Max;
        Conversion m_Conversion;
        KeySide m_Side;
        char const* m_Unit;
        char const* m_Description;

        // The key with its value limited to [min, max].
        constexpr CKey Range(double min, double max) const
        {
            CKey key = *this;
            key.m_Min = min;
            key.m_Max = max;
            return key;
        }

        // The key with its value limited to min or more.
        constexpr CKey AtLeast(double min) const
        {
            CKey key = *this;
            key.m_Min = min;
            return key;
        }

        // The key with its variable holding the square of the file's value.
        constexpr CKey Squared() const
        {
            CKey key = *this;
            key.m_Conversion = CONVERSION_SQUARE;
            return key;
        }
    };

    constexpr CKey Float(char const* section, char const* name, float* variable,
                         float defaultValue, KeySide side, char const* unit,
                         char const* description)
    {
        return CKey{section, name, TYPE_FLOAT, variable, defaultValue, -FLT_MAX, FLT_MAX,
                    CONVERSION_NONE, side, unit, description};
    }

    constexpr CKey Double(char const* section, char const* name, double* variable,
                          double defaultValue, KeySide side, char const* unit,
                          char const* description)
    {
        return CKey{section, name, TYPE_DOUBLE, variable, defaultValue, -DBL_MAX, DBL_MAX,
                    CONVERSION_NONE, side, unit, description};
    }

    constexpr CKey Int(char const* section, char const* name, int* variable, int defaultValue,
                       KeySide side, char const* unit, char const* description)
    {
        return CKey{section, name, TYPE_INT, variable, (double)defaultValue, (double)INT_MIN,
                    (double)INT_MAX, CONVERSION_NONE, side, unit, description};
    }

    constexpr CKey Bool(char const* section, char const* name, bool* variable,
                        bool defaultValue, KeySide side, char const* description)
    {
        return CKey{section, name, TYPE_BOOL, variable, defaultValue ? 1.0 : 0.0, 0.0, 1.0,
                    CONVERSION_NONE, side, "", description};
    }

    // Adds a table of count keys. When the file was already read, its values are written into
    // the table's variables now. changed (may be null) is called after the loader has written
    // a value into one of the table's variables, for values the module derives from them.
    COMMON_API void Register(CKey const* keys, unsigned int count, void (*changed)());

    // Removes the table that starts at keys (a module that is unloaded).
    COMMON_API void Unregister(CKey const* keys);

    // Registers a table for the lifetime of the object; one object at file scope per table.
    class CRegistration
    {
    public:
        template <unsigned int COUNT>
        explicit CRegistration(CKey const (&keys)[COUNT], void (*changed)() = nullptr)
            : m_Keys(keys)
        {
            Register(keys, COUNT, changed);
        }

        ~CRegistration()
        {
            Unregister(m_Keys);
        }

        CRegistration(CRegistration const&) = delete;
        CRegistration& operator=(CRegistration const&) = delete;

    private:
        CKey const* m_Keys;
    };
} // namespace PortExtended
