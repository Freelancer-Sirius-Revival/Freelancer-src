// The keys of decomp_extended.ini, the file for values that the original has in its code.
//
// A module declares its keys in a table next to the code that reads them and registers the table
// with a Registration object at file scope. A variable has its default from static initialisation
// and keeps it when the file does not set the key. A value outside its range, of a wrong type or
// with an unknown name is logged once and not used. The file is read from the data folder and from
// the folder of the EXE (LoadAtStart).
//
// tools/decomp_extended/generate.py makes docs/ini/decomp_extended.md, the template
// bin/decomp_extended.ini and Core/DecompExtendedNames.inc from the tables.

#pragma once

#include "Exports.h"

#include <cfloat>
#include <climits>

namespace DecompExtended
{
    enum KeyType : unsigned char
    {
        TYPE_FLOAT,
        TYPE_DOUBLE,
        TYPE_INT,
        TYPE_BOOL,
        // A char buffer.
        TYPE_TEXT,
        // Four bytes in a ColourLayout.
        TYPE_COLOUR,
        // An int with the value of one of the names.
        TYPE_ENUM,
        // An unsigned int with the values of the names combined.
        TYPE_FLAGS,
        // An int array.
        TYPE_INT_LIST,
    };

    // CONVERSION_SQUARE: the file has the plain distance, the variable its square.
    enum Conversion : unsigned char
    {
        CONVERSION_NONE,
        CONVERSION_SQUARE,
    };

    // Who reads the key. With SIDE_MUST_MATCH client and server need the same value.
    enum KeySide : unsigned char
    {
        SIDE_CLIENT,
        SIDE_SERVER,
        SIDE_BOTH,
        SIDE_MUST_MATCH,
    };

    enum TextForm : unsigned char
    {
        // Also the empty text.
        TEXT_ANY,
        // One file or folder without a path.
        TEXT_FILE_NAME,
        // An existing file, relative to the data folder.
        TEXT_DATA_FILE,
        // Names separated by commas, or nothing. Read it with NextListItem.
        TEXT_LIST,
    };

    // The order of the bytes in the variable, from the lowest address.
    enum ColourLayout : unsigned char
    {
        // An unsigned char[4], or 0xAABBGGRR.
        COLOUR_RGBA,
        // 0xAARRGGBB (D3DCOLOR).
        COLOUR_BGRA,
        // 0xBBGGRRxx. The low byte keeps its value.
        COLOUR_XRGB,
    };

    // A colour as the file has it, 0 to 255 each. With Rgb the file has no alpha and the variable
    // keeps its own. With Rgba the alpha can be left out in the file.
    class ColourInfo
    {
    public:
        unsigned char Red;
        unsigned char Green;
        unsigned char Blue;
        unsigned char Alpha;
        bool AlphaInFile;

        // Red in the low byte.
        constexpr unsigned int Packed() const
        {
            return (unsigned int)Red | (unsigned int)Green << 8 | (unsigned int)Blue << 16 |
                   (unsigned int)Alpha << 24;
        }
    };

    constexpr ColourInfo Rgb(unsigned char red, unsigned char green, unsigned char blue)
    {
        return ColourInfo{red, green, blue, 0xff, false};
    }

    constexpr ColourInfo Rgba(unsigned char red, unsigned char green, unsigned char blue,
                              unsigned char alpha)
    {
        return ColourInfo{red, green, blue, alpha, true};
    }

    class EnumName
    {
    public:
        char const* Name;
        int Value;
    };

    // Default, minimum and maximum are in the unit of the file. Minimum and maximum are allowed
    // values.
    class Key
    {
    public:
        char const* Section;
        char const* Name;
        KeyType Type;
        void* Variable;
        double Default;
        double Min;
        double Max;
        Conversion ValueConversion;
        KeySide Side;
        char const* Unit;
        char const* Description;
        // Text and IntList only.
        char const* DefaultText = nullptr;
        // Text: the size of the buffer. IntList: the entries of the array.
        unsigned int Capacity = 0;
        unsigned char Form = 0;
        // Colour only.
        bool AlphaInFile = false;
        // Enum and Flags only.
        EnumName const* Names = nullptr;
        unsigned int NameCount = 0;
        // IntList: receives the number of values. Null when the file must give a value for every
        // entry.
        unsigned int* Count = nullptr;

        // Limits the value, for IntList each value.
        constexpr Key Range(double min, double max) const
        {
            Key key = *this;
            key.Min = min;
            key.Max = max;
            return key;
        }

        constexpr Key AtLeast(double min) const
        {
            Key key = *this;
            key.Min = min;
            return key;
        }

        // The variable has the square of the value.
        constexpr Key Squared() const
        {
            Key key = *this;
            key.ValueConversion = CONVERSION_SQUARE;
            return key;
        }

        constexpr Key FileName() const
        {
            Key key = *this;
            key.Form = TEXT_FILE_NAME;
            return key;
        }

        constexpr Key DataFile() const
        {
            Key key = *this;
            key.Form = TEXT_DATA_FILE;
            return key;
        }

        constexpr Key List() const
        {
            Key key = *this;
            key.Form = TEXT_LIST;
            return key;
        }
    };

    constexpr Key Float(char const* section, char const* name, float* variable,
                        float defaultValue, KeySide side, char const* unit,
                        char const* description)
    {
        return Key{section, name, TYPE_FLOAT, variable, defaultValue, -FLT_MAX, FLT_MAX,
                   CONVERSION_NONE, side, unit, description};
    }

    constexpr Key Double(char const* section, char const* name, double* variable,
                         double defaultValue, KeySide side, char const* unit,
                         char const* description)
    {
        return Key{section, name, TYPE_DOUBLE, variable, defaultValue, -DBL_MAX, DBL_MAX,
                   CONVERSION_NONE, side, unit, description};
    }

    constexpr Key Int(char const* section, char const* name, int* variable, int defaultValue,
                      KeySide side, char const* unit, char const* description)
    {
        return Key{section, name, TYPE_INT, variable, (double)defaultValue, (double)INT_MIN,
                   (double)INT_MAX, CONVERSION_NONE, side, unit, description};
    }

    constexpr Key Bool(char const* section, char const* name, bool* variable,
                       bool defaultValue, KeySide side, char const* description)
    {
        return Key{section, name, TYPE_BOOL, variable, defaultValue ? 1.0 : 0.0, 0.0, 1.0,
                   CONVERSION_NONE, side, "", description};
    }

    // A longer text is refused.
    template <unsigned int CAPACITY>
    constexpr Key Text(char const* section, char const* name, char (&variable)[CAPACITY],
                       char const* defaultValue, KeySide side, char const* description)
    {
        Key key = {section, name, TYPE_TEXT, variable, 0.0, 0.0, 0.0, CONVERSION_NONE, side, "",
                   description};
        key.DefaultText = defaultValue;
        key.Capacity = CAPACITY;
        return key;
    }

    // variable is an unsigned char[4], an unsigned long or an unsigned int.
    template <typename VARIABLE>
    constexpr Key Colour(char const* section, char const* name, VARIABLE* variable,
                         ColourInfo defaultValue, ColourLayout layout, KeySide side,
                         char const* description)
    {
        static_assert(sizeof(VARIABLE) == 4, "a colour variable has four bytes");
        Key key = {section, name, TYPE_COLOUR, variable, (double)defaultValue.Packed(), 0.0,
                   255.0, CONVERSION_NONE, side, "", description};
        key.Form = layout;
        key.AlphaInFile = defaultValue.AlphaInFile;
        return key;
    }

    template <unsigned int COUNT>
    constexpr Key Enum(char const* section, char const* name, int* variable, int defaultValue,
                       EnumName const (&names)[COUNT], KeySide side, char const* description)
    {
        Key key = {section, name, TYPE_ENUM, variable, (double)defaultValue, (double)INT_MIN,
                   (double)INT_MAX, CONVERSION_NONE, side, "", description};
        key.Names = names;
        key.NameCount = COUNT;
        return key;
    }

    // The names are separated by commas. Nothing gives 0.
    template <unsigned int COUNT>
    constexpr Key Flags(char const* section, char const* name, unsigned int* variable,
                        unsigned int defaultValue, EnumName const (&names)[COUNT],
                        KeySide side, char const* description)
    {
        Key key = {section, name, TYPE_FLAGS, variable, (double)defaultValue, 0.0,
                   (double)UINT_MAX, CONVERSION_NONE, side, "", description};
        key.Names = names;
        key.NameCount = COUNT;
        return key;
    }

    // With count null the file must give a value for every entry. Else it gives up to COUNT values,
    // and the other entries become 0. defaultValue is the start value of the array as text.
    template <unsigned int COUNT>
    constexpr Key IntList(char const* section, char const* name, int (&variable)[COUNT],
                          unsigned int* count, char const* defaultValue, KeySide side,
                          char const* unit, char const* description)
    {
        Key key = {section, name, TYPE_INT_LIST, variable, 0.0, (double)INT_MIN,
                   (double)INT_MAX, CONVERSION_NONE, side, unit, description};
        key.DefaultText = defaultValue;
        key.Capacity = COUNT;
        key.Count = count;
        return key;
    }

    // Copies the item at cursor and returns the text after it, null when there is none. An item
    // that is too long is cut.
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

    // When the file was read before, its values are set now. changed is called after a value of the
    // table was set; it can be null.
    COMMON_API void Register(Key const* keys, unsigned int count, void (*changed)());

    COMMON_API void Unregister(Key const* keys);

    // The value as the file has it, cut to fit capacity. Returns the length of the whole text, -1
    // for an unknown key.
    COMMON_API int GetText(char const* section, char const* name, char* buffer,
                           unsigned int capacity);

    // Sets the key in all tables, with the rules of the file, and keeps the value for tables
    // registered later. origin names the source in the log when the value is refused.
    // mustMatchAllowed permits keys with SIDE_MUST_MATCH.
    COMMON_API bool SetText(char const* section, char const* name, char const* text,
                            char const* origin, bool mustMatchAllowed);

    // Reads the file from dataPath (null: the folder of the data file system), then from the folder
    // of the EXE, which wins. The last decomp_extended line in [Data] of iniPath can name another
    // file, or switch the file off with "none" or an empty value. Only the first call reads. Errors
    // are kept until ReportCollected.
    COMMON_API void LoadAtStart(char const* iniPath, char const* dataPath);

    // Logs the errors found so far. Later ones are logged at once. Call it when the log file is
    // open.
    COMMON_API void ReportCollected();

    // One object at file scope per table.
    class Registration
    {
    public:
        template <unsigned int COUNT>
        explicit Registration(Key const (&keys)[COUNT], void (*changed)() = nullptr)
            : m_Keys(keys)
        {
            Register(keys, COUNT, changed);
        }

        ~Registration()
        {
            Unregister(m_Keys);
        }

        Registration(Registration const&) = delete;
        Registration& operator=(Registration const&) = delete;

    private:
        Key const* m_Keys;
    };
} // namespace DecompExtended
