// CheapSet, a set for few elements, kept as an unsorted vector.
//
// Retail: Common.dll, struct CheapSet.

#pragma once

#include <functional>
#include <utility>
#include <vector>

// PredType is not used.
template <class T, class PredType = std::less<T>>
struct CheapSet
{
    typedef typename std::vector<T>::iterator Iterator;
    typedef typename std::vector<T>::const_iterator ConstIterator;

    Iterator Find(const T& value)
    {
        Iterator it = Items.begin();
        for (; it != Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return Items.end();
    }

    ConstIterator Find(const T& value) const
    {
        ConstIterator it = Items.begin();
        for (; it != Items.end(); ++it)
        {
            if (*it == value)
                return it;
        }
        return Items.end();
    }

    // The bool is false when the value was there before.
    std::pair<Iterator, bool> Insert(const T& value)
    {
        Iterator it = Find(value);
        if (it != Items.end())
            return std::pair<Iterator, bool>(it, false);
        return std::pair<Iterator, bool>(Items.insert(Items.end(), value), true);
    }

    int Num() const { return (int)Items.size(); }

    std::vector<T> Items;
};
