// Functions for lists of ids.
//
// Retail: Content.dll.

#pragma once

#include <algorithm>
#include <vector>

template <typename ValueType>
bool Contains(std::vector<ValueType> const& values,
              typename std::vector<ValueType>::value_type const& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

template <typename ValueType>
void AppendUnique(std::vector<ValueType>* values,
                  typename std::vector<ValueType>::value_type const& value)
{
    if (!Contains(*values, value))
        values->push_back(value);
}

// Removes the first entry with this value. False when there is none.
template <typename ValueType>
bool RemoveFirst(std::vector<ValueType>* values,
                 typename std::vector<ValueType>::value_type const& value)
{
    typename std::vector<ValueType>::iterator const it =
        std::find(values->begin(), values->end(), value);
    if (it == values->end())
        return false;
    values->erase(it);
    return true;
}

// The ids that are in both lists, each once, in the order of first.
inline std::vector<unsigned int> IntersectIDs(std::vector<unsigned int> const& first,
                                              std::vector<unsigned int> const& second)
{
    std::vector<unsigned int> result;
    for (unsigned int id : first)
    {
        if (Contains(second, id))
            AppendUnique(&result, id);
    }
    return std::vector<unsigned int>(result.begin(), result.end());
}
