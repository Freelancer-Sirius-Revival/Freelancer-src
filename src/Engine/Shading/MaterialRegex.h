// Regular expressions for the patterns of [MaterialMap] and [BatchedMaterials], in the dialect of
// Henry Spencer's regexp.
//
// Retail: Shading.dll, the regular expression code.

#pragma once

#include <memory>
#include <vector>

enum RegexOpcode
{
    REGEX_END = 0,
    REGEX_BOL = 1,       // '^'
    REGEX_EOL = 2,       // '$'
    REGEX_ANY = 3,       // '.'
    REGEX_ANY_OF = 4,
    REGEX_ANY_BUT = 5,
    REGEX_BRANCH = 6,    // one alternative of '|'
    REGEX_BACK = 7,      // the link points backwards
    REGEX_EXACTLY = 8,   // text
    REGEX_NOTHING = 9,
    REGEX_STAR = 10,     // '*' after a single character
    REGEX_PLUS = 11,     // '+' after a single character
    REGEX_WORD_START = 12,
    REGEX_WORD_END = 13,
    REGEX_OPEN = 20,     // + group number 1 to 9
    REGEX_CLOSE = 30,    // + group number 1 to 9
};

enum { REGEX_MAGIC = 0x9c };

enum RegexPieceFlag
{
    REGEX_HAS_WIDTH = 0x1,
    REGEX_SIMPLE = 0x2,   // a single character
    REGEX_STARTS_OPTIONAL = 0x4, // starts with * or ?
};

class MaterialRegex
{
public:
    static std::unique_ptr<MaterialRegex> Compile(const char* pattern);
    static bool Search(const MaterialRegex* expression, const char* text);

private:
    void FindSearchHints(bool startsOptional);

    std::vector<unsigned char> m_Program;
    unsigned char m_StartCharacter = 0;
    bool m_Anchored = false;
    // The place of the longest text that each match contains.
    static constexpr int NO_MUST_OFFSET = -1;
    int m_MustOffset = NO_MUST_OFFSET;
    int m_MustLength = 0;
};
