// Vc6Sort: std::sort of Visual C++ 6, for places where the order of equal elements matters or where
// the comparison is not a strict weak order. Do not change the steps: that order follows from them.
// less(a, b) is true when a goes first.

#pragma once

namespace Vc6Sort
{
    template <class T, class PredType>
    T Median(T const& a, T const& b, T const& c, PredType less)
    {
        if (less(a, b))
            return less(b, c) ? b : (less(a, c) ? c : a);
        return less(a, c) ? a : (less(b, c) ? c : b);
    }

    template <class T, class PredType>
    T* UnguardedPartition(T* first, T* last, T const& pivot, PredType less)
    {
        for (;; ++first)
        {
            while (less(*first, pivot))
                ++first;
            do
            {
                --last;
            } while (less(pivot, *last));
            if (last <= first)
                return first;
            T const swap = *first;
            *first = *last;
            *last = swap;
        }
    }

    // Moves value down to its place. There must be an element in front of it that value does not go
    // before.
    template <class T, class PredType>
    void UnguardedInsert(T* last, T value, PredType less)
    {
        T* prev = last - 1;
        while (less(value, *prev))
        {
            *last = *prev;
            last = prev;
            --prev;
        }
        *last = value;
    }

    template <class T, class PredType>
    void InsertionSort(T* first, T* last, PredType less)
    {
        if (first == last)
            return;
        for (T* current = first + 1; current != last; ++current)
        {
            T const value = *current;
            if (less(value, *first))
            {
                for (T* move = current; move != first; --move)
                    *move = *(move - 1);
                *first = value;
            }
            else
            {
                UnguardedInsert(current, value, less);
            }
        }
    }

    // Quicksort until 16 or fewer elements are left in a range.
    template <class T, class PredType>
    void SortRange(T* first, T* last, PredType less)
    {
        int count = (int)(last - first);
        while (count > 16)
        {
            T* const mid = UnguardedPartition(
                first, last, Median(*first, first[count / 2], *(last - 1), less), less);
            if ((last - mid) <= (mid - first))
            {
                SortRange(mid, last, less);
                last = mid;
            }
            else
            {
                SortRange(first, mid, less);
                first = mid;
            }
            count = (int)(last - first);
        }
    }

    template <class T, class PredType>
    void Sort(T* first, T* last, PredType less)
    {
        if (last - first <= 16)
        {
            InsertionSort(first, last, less);
            return;
        }
        SortRange(first, last, less);
        InsertionSort(first, first + 16, less);
        for (T* current = first + 16; current != last; ++current)
            UnguardedInsert(current, *current, less);
    }
}
