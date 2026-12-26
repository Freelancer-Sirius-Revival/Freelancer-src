// FixedString<N>, a text of at most N - 1 characters with its length. Packets and saves contain it.
//
// Retail: Common.dll, template TString.

#pragma once

#include <cstring>

template <unsigned n>
struct FixedString  // retail: TString
{
    unsigned Length;
    char Data[n];

    // The rest of Data stays as it is.
    void Clear()
    {
        Length = 0;
        Data[0] = '\0';
    }

    // Case-sensitive. A null str is the empty text.
    bool operator==(const char* str) const
    {
        if (str == nullptr)
            return Length == 0;
        unsigned i = 0;
        for (;; ++i)
        {
            if (Data[i] != str[i])
                return false;
            if (Data[i] == '\0')
                return true;
        }
    }

    // A longer text is cut. Null gives the empty text.
    FixedString& operator=(const char* str)
    {
        if (str == nullptr)
        {
            Length = 0;
            Data[0] = '\0';
            return *this;
        }
        unsigned len = (unsigned)strlen(str);
        if (len >= n)
            len = n - 1;
        memcpy(Data, str, len);
        Data[len] = '\0';
        Length = len;
        return *this;
    }

    // A text that does not fit is cut.
    void Append(const char* tail)
    {
        if (tail == nullptr)
            return;
        const unsigned int room = n - Length;
        unsigned int count = (unsigned int)strlen(tail);
        if (count >= room)
            count = room - 1;
        memcpy(Data + Length, tail, count);
        Data[Length + count] = '\0';
        Length += count;
    }
};
