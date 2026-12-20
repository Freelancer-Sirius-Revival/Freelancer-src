// Text helpers of the list server.
//
// Decomp-only: the original game has no list server program.

#include "Text.h"

#include "GunDll/Protocol.h"

#include <limits.h>

// Constants local to this file.
namespace
{
    // The positions in GUN_TEXT_ALPHABET after the lower-case letters.
    constexpr int ALPHABET_UPPER_FIRST = 26;
    constexpr int ALPHABET_DIGIT_FIRST = 52;
    constexpr int ALPHABET_EXCLAMATION = 62;
    constexpr int ALPHABET_DOT = 63;

    // The 64-character coding: a character carries six bits, a group three bytes.
    constexpr int CODING_BITS_PER_CHARACTER = 6;
    constexpr unsigned long CODING_CHARACTER_MASK = 0x3f;
    constexpr size_t CODING_GROUP_BYTES = 3;

    // The lead byte of a four-byte UTF-8 sequence starts at 0xf0: a character above U+FFFF.
    constexpr unsigned char UTF8_FOUR_BYTE_LEAD = 0xf0;

    // The longest decimal number of the protocol (32 bits) and the hexadecimal form: "0x" and at
    // most eight digits.
    constexpr size_t MAX_DECIMAL_DIGITS = 10;
    constexpr size_t HEX_PREFIX_CHARS = 2;
    constexpr size_t MAX_HEX_DIGITS = 8;

    // A dotted IPv4 address: four numbers of at most three digits, each at most 255.
    constexpr int IPV4_PARTS = 4;
    constexpr int IPV4_MAX_PART_DIGITS = 3;
    constexpr int IPV4_MAX_PART = 255;
} // namespace

// Helpers local to this file.
namespace
{
    int AlphabetIndex(char character)
    {
        if (character >= 'a' && character <= 'z')
            return character - 'a';
        if (character >= 'A' && character <= 'Z')
            return character - 'A' + ALPHABET_UPPER_FIRST;
        if (character >= '0' && character <= '9')
            return character - '0' + ALPHABET_DIGIT_FIRST;
        if (character == '!')
            return ALPHABET_EXCLAMATION;
        if (character == '.')
            return ALPHABET_DOT;
        return -1;
    }

    bool IsContinuation(unsigned char byte)
    {
        return (byte & UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_BITS;
    }
} // namespace

bool IsUTF8(const char* text, size_t length)
{
    const unsigned char* const bytes = reinterpret_cast<const unsigned char*>(text);
    size_t index = 0;
    while (index < length)
    {
        const unsigned char lead = bytes[index];
        if (lead < 0x80)
        {
            ++index;
            continue;
        }
        // The range of the second byte depends on the lead byte (Unicode, table 3-7).
        size_t count = 0;
        unsigned char low = 0x80;
        unsigned char high = 0xbf;
        if (lead >= 0xc2 && lead <= 0xdf)
        {
            count = 1;
        }
        else if (lead == 0xe0)
        {
            count = 2;
            low = 0xa0;
        }
        else if ((lead >= 0xe1 && lead <= 0xec) || lead == 0xee || lead == 0xef)
        {
            count = 2;
        }
        else if (lead == 0xed)
        {
            count = 2;
            high = 0x9f;
        }
        else if (lead == 0xf0)
        {
            count = 3;
            low = 0x90;
        }
        else if (lead >= 0xf1 && lead <= 0xf3)
        {
            count = 3;
        }
        else if (lead == 0xf4)
        {
            count = 3;
            high = 0x8f;
        }
        else
        {
            return false;
        }
        if (length - index <= count)
            return false;
        if (bytes[index + 1] < low || bytes[index + 1] > high)
            return false;
        for (size_t next = 2; next <= count; ++next)
        {
            if (!IsContinuation(bytes[index + next]))
                return false;
        }
        index += count + 1;
    }
    return true;
}

size_t UTF16Length(const std::string& text)
{
    size_t count = 0;
    for (unsigned char byte : text)
    {
        if (!IsContinuation(byte))
            count += byte >= UTF8_FOUR_BYTE_LEAD ? 2 : 1;
    }
    return count;
}

std::string CleanText(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t index = 0; index < text.size(); ++index)
    {
        const unsigned char byte = (unsigned char)text[index];
        const unsigned char second = index + 1 < text.size() ? (unsigned char)text[index + 1] : 0;
        const unsigned char third = index + 2 < text.size() ? (unsigned char)text[index + 2] : 0;
        if (byte < 0x20 || byte == 0x7f)
        {
            out += ' ';
        }
        else if ((byte == 0xc2 && second >= 0x80 && second <= 0x9f) || (byte == 0xd8 && second == 0x9c))
        {
            // U+0080..U+009F, U+061C
            out += ' ';
            ++index;
        }
        else if (byte == 0xe2 && ((second == 0x80 && (third == 0x8e || third == 0x8f || (third >= 0xa8 && third <= 0xae))) ||
                                  (second == 0x81 && third >= 0xa6 && third <= 0xa9)))
        {
            // U+200E, U+200F, U+2028..U+202E, U+2066..U+2069
            out += ' ';
            index += 2;
        }
        else
        {
            out += text[index];
        }
    }
    return out;
}

std::string QuoteForLog(const std::string& text)
{
    std::string out = "\"";
    for (char character : text)
    {
        if (character == '"' || character == '\\')
            out += '\\';
        out += character;
    }
    return out + "\"";
}

bool IsPrintableASCII(const std::string& text)
{
    for (unsigned char byte : text)
    {
        if (byte < 0x20 || byte > 0x7e)
            return false;
    }
    return true;
}

void AppendEscaped(std::string* out, const std::string& value)
{
    for (char character : value)
    {
        switch (character)
        {
        case '&':
            *out += "&amp;";
            break;
        case '<':
            *out += "&lt;";
            break;
        case '>':
            *out += "&gt;";
            break;
        case '"':
            *out += "&quot;";
            break;
        default:
            *out += character;
            break;
        }
    }
}

bool ParseInt(const std::string& text, long* value)
{
    const size_t start = !text.empty() && text[0] == '-' ? 1 : 0;
    const size_t digits = text.size() - start;
    if (digits == 0 || digits > MAX_DECIMAL_DIGITS)
        return false;
    long long number = 0;
    for (size_t index = start; index < text.size(); ++index)
    {
        if (text[index] < '0' || text[index] > '9')
            return false;
        number = number * 10 + (text[index] - '0');
    }
    if (start != 0)
        number = -number;
    if (number < LONG_MIN || number > LONG_MAX)
        return false;
    *value = (long)number;
    return true;
}

bool ParseHex(const std::string& text, unsigned long* value)
{
    if (text.size() < HEX_PREFIX_CHARS + 1 || text.size() > HEX_PREFIX_CHARS + MAX_HEX_DIGITS || text[0] != '0' ||
        (text[1] != 'x' && text[1] != 'X'))
        return false;
    unsigned long number = 0;
    for (size_t index = HEX_PREFIX_CHARS; index < text.size(); ++index)
    {
        const char character = text[index];
        unsigned long digit;
        if (character >= '0' && character <= '9')
            digit = character - '0';
        else if (character >= 'a' && character <= 'f')
            digit = character - 'a' + 10;
        else if (character >= 'A' && character <= 'F')
            digit = character - 'A' + 10;
        else
            return false;
        number = (number << 4) | digit;
    }
    *value = number;
    return true;
}

bool IsIPv4(const char* text)
{
    int parts = 0;
    const char* cursor = text;
    for (;;)
    {
        int digits = 0;
        int number = 0;
        // One digit more than a part may have is read, so that a longer number is refused.
        while (*cursor >= '0' && *cursor <= '9' && digits < IPV4_MAX_PART_DIGITS + 1)
        {
            number = number * 10 + (*cursor - '0');
            ++digits;
            ++cursor;
        }
        if (digits == 0 || digits > IPV4_MAX_PART_DIGITS || number > IPV4_MAX_PART)
            return false;
        ++parts;
        if (*cursor == 0)
            return parts == IPV4_PARTS;
        if (*cursor != '.' || parts == IPV4_PARTS)
            return false;
        ++cursor;
    }
}

void Encode64(const unsigned char* data, size_t length, std::string* out)
{
    for (size_t index = 0; index < length; index += CODING_GROUP_BYTES)
    {
        size_t count = length - index;
        unsigned long bits = data[index];
        if (count >= 2)
            bits |= (unsigned long)data[index + 1] << 8;
        if (count >= CODING_GROUP_BYTES)
        {
            bits |= (unsigned long)data[index + 2] << 16;
            count = CODING_GROUP_BYTES;
        }
        for (size_t digit = 0; digit <= count; ++digit)
            *out += GUN_TEXT_ALPHABET[(bits >> (CODING_BITS_PER_CHARACTER * digit)) & CODING_CHARACTER_MASK];
    }
}

bool Decode64(const std::string& text, size_t maxBytes, std::vector<unsigned char>* out)
{
    out->clear();
    unsigned long bits = 0;
    unsigned long count = 0;
    for (char character : text)
    {
        const int value = AlphabetIndex(character);
        if (value < 0)
            return false;
        bits |= (unsigned long)value << count;
        count += CODING_BITS_PER_CHARACTER;
        if (count < 8)
            continue;

        if (out->size() >= maxBytes)
            return false;
        out->push_back((unsigned char)(bits & 0xff));
        bits >>= 8;
        count -= 8;
    }
    return bits == 0;
}
