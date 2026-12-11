// DecompExtended: the keys of decomp_extended.ini, the decomp's data file for values the original
// keeps in its code.
//
// The loader in Common.dll reads decomp_extended.ini from the data folder and from the EXE's
// folder at process start, the EXE's values taking precedence; [Data] decomp_extended in freelancer.ini can name another file or switch it off
// (LoadAtStart). A module declares its keys in a table next to the code that
// reads them and registers the table with a CRegistration object at file scope. Each variable
// holds the original value from static initialisation and keeps it without the file or without
// its key; a table registered after the file was read gets its values at registration. A value
// outside its range, of the wrong type, or under an unknown section or key is logged once through
// FDUMP and the variable keeps its value.
//
// tools/decomp_extended/generate.py reads the tables and writes the reference
// docs/ini/decomp_extended.md, the template bin/decomp_extended.ini and the name list
// src/Game/Common/Core/DecompExtendedNames.inc the loader checks the file against.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Exports.h"

#include <cfloat>
#include <climits>

namespace DecompExtended
{
    // The type of a key's variable.
    enum KeyType : unsigned char
    {
        TYPE_FLOAT,
        TYPE_DOUBLE,
        TYPE_INT,
        TYPE_BOOL,
        // A char buffer holding a zero-terminated text.
        TYPE_TEXT,
        // Four bytes holding a colour in a ColourLayout.
        TYPE_COLOUR,
        // An int holding the value of one of the key's names.
        TYPE_ENUM,
        // An unsigned int holding the values of the names the file lists, combined with OR.
        TYPE_FLAGS,
        // An int array holding a list of whole numbers.
        TYPE_INT_LIST,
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

    // What the text of a Text key has to be.
    enum TextForm : unsigned char
    {
        // Any text that fits the buffer, the empty text included.
        TEXT_ANY,
        // The name of one file or folder: not empty, no path, none of the characters Windows
        // refuses in a name.
        TEXT_FILE_NAME,
        // The path of an existing file, relative to the data folder like the files
        // freelancer.ini names.
        TEXT_DATA_FILE,
        // Names separated by commas, or nothing; the variable holds them separated by a comma
        // alone (NextListItem reads them).
        TEXT_LIST,
    };

    // The order of a colour's four bytes in its variable, from the lowest address.
    enum ColourLayout : unsigned char
    {
        // R, G, B, A: an unsigned char[4], or a 32-bit value 0xAABBGGRR.
        COLOUR_RGBA,
        // B, G, R, A: a 32-bit value 0xAARRGGBB (D3DCOLOR).
        COLOUR_BGRA,
        // A byte that is not the colour's, then R, G, B: a 32-bit value 0xBBGGRRxx (text render
        // attributes, flags in the low byte). The first byte keeps its value; no alpha.
        COLOUR_XRGB,
    };

    // A colour as the file writes it, each component 0 to 255. A colour made with Rgb gives the
    // key no alpha: the file takes r, g, b and the variable's alpha byte keeps its value. A
    // colour made with Rgba takes r, g, b, a, or r, g, b with the default's alpha.
    class CColour
    {
    public:
        unsigned char m_Red;
        unsigned char m_Green;
        unsigned char m_Blue;
        unsigned char m_Alpha;
        bool m_HasAlpha;

        // Red in the low byte, then green, blue, alpha.
        constexpr unsigned int Packed() const
        {
            return (unsigned int)m_Red | (unsigned int)m_Green << 8 | (unsigned int)m_Blue << 16 |
                   (unsigned int)m_Alpha << 24;
        }
    };

    constexpr CColour Rgb(unsigned char red, unsigned char green, unsigned char blue)
    {
        return CColour{red, green, blue, 0xff, false};
    }

    constexpr CColour Rgba(unsigned char red, unsigned char green, unsigned char blue,
                           unsigned char alpha)
    {
        return CColour{red, green, blue, alpha, true};
    }

    // One name an Enum or Flags key takes, and the value it stands for.
    class CEnumName
    {
    public:
        char const* m_Name;
        int m_Value;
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
        // Text and IntList: the default as the file writes it.
        char const* m_DefaultText = nullptr;
        // Text: the size of the variable's buffer, its closing zero included. IntList: the
        // entries of the variable's array.
        unsigned int m_Capacity = 0;
        // Text: a TextForm; Colour: a ColourLayout.
        unsigned char m_Form = 0;
        // Colour: the file gives alpha too.
        bool m_HasAlpha = false;
        // Enum and Flags: the names the file takes.
        CEnumName const* m_Names = nullptr;
        unsigned int m_NameCount = 0;
        // IntList: receives the number of values the file gives; null when the file has to give
        // one value per entry.
        unsigned int* m_Count = nullptr;

        // The key with its value limited to [min, max] (IntList: each value).
        constexpr CKey Range(double min, double max) const
        {
            CKey key = *this;
            key.m_Min = min;
            key.m_Max = max;
            return key;
        }

        // The key with its value limited to min or more (IntList: each value).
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

        // The Text key taking the name of one file or folder (TEXT_FILE_NAME).
        constexpr CKey FileName() const
        {
            CKey key = *this;
            key.m_Form = TEXT_FILE_NAME;
            return key;
        }

        // The Text key taking the path of a data file (TEXT_DATA_FILE).
        constexpr CKey DataFile() const
        {
            CKey key = *this;
            key.m_Form = TEXT_DATA_FILE;
            return key;
        }

        // The Text key taking a list of names (TEXT_LIST).
        constexpr CKey List() const
        {
            CKey key = *this;
            key.m_Form = TEXT_LIST;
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

    // A text in a char buffer; the file's text has to fit it with its closing zero.
    template <unsigned int CAPACITY>
    constexpr CKey Text(char const* section, char const* name, char (&variable)[CAPACITY],
                        char const* defaultValue, KeySide side, char const* description)
    {
        CKey key = {section, name, TYPE_TEXT, variable, 0.0, 0.0, 0.0, CONVERSION_NONE, side, "",
                    description};
        key.m_DefaultText = defaultValue;
        key.m_Capacity = CAPACITY;
        return key;
    }

    // A colour in four bytes in the given layout: an unsigned char[4] (pass its address), an
    // unsigned long or an unsigned int.
    template <typename VARIABLE>
    constexpr CKey Colour(char const* section, char const* name, VARIABLE* variable,
                          CColour defaultValue, ColourLayout layout, KeySide side,
                          char const* description)
    {
        static_assert(sizeof(VARIABLE) == 4, "a colour variable has four bytes");
        CKey key = {section, name, TYPE_COLOUR, variable, (double)defaultValue.Packed(), 0.0,
                    255.0, CONVERSION_NONE, side, "", description};
        key.m_Form = layout;
        key.m_HasAlpha = defaultValue.m_HasAlpha;
        return key;
    }

    // One of the names; the variable holds its value. defaultValue is one of the values.
    template <unsigned int COUNT>
    constexpr CKey Enum(char const* section, char const* name, int* variable, int defaultValue,
                        CEnumName const (&names)[COUNT], KeySide side, char const* description)
    {
        CKey key = {section, name, TYPE_ENUM, variable, (double)defaultValue, (double)INT_MIN,
                    (double)INT_MAX, CONVERSION_NONE, side, "", description};
        key.m_Names = names;
        key.m_NameCount = COUNT;
        return key;
    }

    // Any of the names, separated by commas, or nothing; the variable holds their values
    // combined with OR (0 for nothing). defaultValue is a combination of the values.
    template <unsigned int COUNT>
    constexpr CKey Flags(char const* section, char const* name, unsigned int* variable,
                         unsigned int defaultValue, CEnumName const (&names)[COUNT],
                         KeySide side, char const* description)
    {
        CKey key = {section, name, TYPE_FLAGS, variable, (double)defaultValue, 0.0,
                    (double)UINT_MAX, CONVERSION_NONE, side, "", description};
        key.m_Names = names;
        key.m_NameCount = COUNT;
        return key;
    }

    // Whole numbers separated by commas into an int array. With count null the file gives one
    // value per entry; otherwise it gives up to COUNT values, count receives their number and
    // the entries after them are set to 0. defaultValue is the array's static initialiser as
    // the file writes it ("1338, 1339").
    template <unsigned int COUNT>
    constexpr CKey IntList(char const* section, char const* name, int (&variable)[COUNT],
                           unsigned int* count, char const* defaultValue, KeySide side,
                           char const* unit, char const* description)
    {
        CKey key = {section, name, TYPE_INT_LIST, variable, 0.0, (double)INT_MIN,
                    (double)INT_MAX, CONVERSION_NONE, side, unit, description};
        key.m_DefaultText = defaultValue;
        key.m_Capacity = COUNT;
        key.m_Count = count;
        return key;
    }

    // Copies the item of a TEXT_LIST variable that starts at cursor into item (cut to fit
    // capacity, which is at least 1) and returns the text after it; null when no item is left.
    //     char const* cursor = s_List;
    //     while ((cursor = NextListItem(cursor, item, sizeof(item))) != nullptr) ...
    inline char const* NextListItem(char const* cursor, char* item, unsigned int capacity)
    {
        if (cursor == nullptr || *cursor == '\0')
            return nullptr;
        unsigned int length = 0;
        while (*cursor != '\0' && *cursor != ',')
        {
            if (length + 1 < capacity)
                item[length++] = *cursor;
            ++cursor;
        }
        item[length] = '\0';
        return *cursor == ',' ? cursor + 1 : cursor;
    }

    // Adds a table of count keys. When the file was already read, its values are written into
    // the table's variables now. changed (may be null) is called after the loader has written
    // a value into one of the table's variables, for values the module derives from them.
    COMMON_API void Register(CKey const* keys, unsigned int count, void (*changed)());

    // Removes the table that starts at keys (a module that is unloaded).
    COMMON_API void Unregister(CKey const* keys);

    // Reads decomp_extended.ini from dataPath, the data folder (null: the data file system's
    // folder), and from beside the EXE; when both exist the data folder's is read first and the
    // EXE's values take precedence for a key both set. The last [Data] decomp_extended line of
    // iniPath (freelancer.ini), wherever it stands in the section, names another file instead (a
    // relative name is looked for in the same two folders, an absolute path reads that file
    // alone); an empty value or "none" reads no file. One notice line says which files are read,
    // or that none is. Only the first call reads: a host calls it at
    // process start, before the first reader of a key, and DataConfig::Startup calls it for a
    // host that did not. Error lines, and the declaration errors registration finds, are kept
    // until ReportCollected.
    COMMON_API void LoadAtStart(char const* iniPath, char const* dataPath);

    // The game's FDUMP handler and its log files are in place: writes the error lines kept so
    // far through FDUMP, and any later one at once. Each line is written once; a second call
    // writes nothing. freelancer.exe calls it once the spew log is open, DataConfig::Startup for
    // every host.
    COMMON_API void ReportCollected();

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
} // namespace DecompExtended
