// Text helpers of the list server: UTF-8 checks, cleaning and escaping of values that pass from
// one peer to another, the protocol's numbers and its 64-character coding.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include <stddef.h>

#include <string>
#include <vector>

const unsigned char UTF8_CONTINUATION_MASK = 0xc0;
const unsigned char UTF8_CONTINUATION_BITS = 0x80;

// Refuses overlong forms, surrogates, values above U+10FFFF and a sequence cut at the end.
bool IsUTF8(const char* text, size_t length);

// text must be well-formed UTF-8. A character above U+FFFF counts two.
size_t UTF16Length(const std::string& text);

// Replaces with a space: control characters (U+0000..U+001F, U+007F..U+009F), line and paragraph
// separators (U+2028, U+2029) and bidirectional controls (U+061C, U+200E, U+200F, U+202A..U+202E,
// U+2066..U+2069).
std::string CleanText(const std::string& text);

// In double quotes, with '"' and '\' written as \" and \\.
std::string QuoteForLog(const std::string& text);

// 0x20..0x7e.
bool IsPrintableASCII(const std::string& text);

// Uses the four entities of the protocol (&amp; &lt; &gt; &quot;).
void AppendEscaped(std::string* out, const std::string& value);

// "%d": an optional '-' and 1 to 10 digits within the signed 32-bit range.
bool ParseInt(const std::string& text, long* value);

// "0x%x": "0x" and 1 to 8 hexadecimal digits.
bool ParseHex(const std::string& text, unsigned long* value);

bool IsIPv4(const char* text);

// The alphabet is a-z A-Z 0-9 '!' '.'. Three bytes as one little-endian 24-bit number give four
// characters, least significant first, without padding.
void Encode64(const unsigned char* data, size_t length, std::string* out);
// False for a character outside the alphabet, left-over bits that are not zero, or more than
// maxBytes bytes.
bool Decode64(const std::string& text, size_t maxBytes, std::vector<unsigned char>* out);
