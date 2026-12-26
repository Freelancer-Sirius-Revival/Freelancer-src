// BitCast and BitCopy: the bits of a value as another type of the same size, for example the bits
// of a float as an integer. Use BitCast to a float only for bits that are a normal float value:
// the x87 unit can change the bits of a signalling NaN. BitCopy is exact for all bits; use it to
// store an integer or a pointer in a float, or a field of a file or packet.

#pragma once

#include <cstring>
#include <type_traits>

template <class ToType, class FromType>
inline ToType BitCast(const FromType& value)
{
    static_assert(sizeof(ToType) == sizeof(FromType), "BitCast: both types must have the same size");
    static_assert(std::is_trivially_copyable<ToType>::value, "BitCast: To must be trivially copyable");
    static_assert(std::is_trivially_copyable<FromType>::value, "BitCast: From must be trivially copyable");
    ToType result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

template <class ToType, class FromType>
inline void BitCopy(ToType& to, const FromType& from)
{
    static_assert(sizeof(ToType) == sizeof(FromType), "BitCopy: both types must have the same size");
    static_assert(std::is_trivially_copyable<ToType>::value, "BitCopy: To must be trivially copyable");
    static_assert(std::is_trivially_copyable<FromType>::value, "BitCopy: From must be trivially copyable");
    std::memcpy(&to, &from, sizeof(to));
}
