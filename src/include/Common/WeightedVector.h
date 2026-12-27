// WeightedVector, a list of values with weights for a random choice.
//
// Retail: Common.dll, template weighted_vector.

#pragma once

#include "Exports.h"
#include "IDTypes.h"

#include <cstdlib>
#include <utility>
#include <vector>

// The end stands for "nothing chosen".
template <typename T>
class WeightedVector  // retail: weighted_vector
{
public:
    WeightedVector() {}

    // Each value gets the weight 1.
    explicit WeightedVector(std::vector<T> const& ids)
    {
        Items.reserve(ids.size());
        for (T const& id : ids)
            Items.push_back(std::pair<T, float>(id, 1.0f));
    }

    // Each value gets the weight 1.
    WeightedVector const& operator=(std::vector<T> const& ids)
    {
        Items.clear();
        Items.reserve(ids.size());
        for (T const& id : ids)
            Items.push_back(std::pair<T, float>(id, 1.0f));
        return *this;
    }

    double GetSumOfWeights() const
    {
        double sum = 0.0;
        for (std::pair<T, float> const& item : Items)
            sum += item.second;
        return sum;
    }

    // Calls rand once unless the weights add up to 0.
    // The end when the weights add up to 0. The sums must stay double: rounded to float they can
    // lead to another choice.
    std::pair<T, float> const* Pick() const
    {
        std::pair<T, float> const* end = Items.data() + Items.size();
        if (Items.empty())
            return end;
        double sum = 0.0;
        for (std::pair<T, float> const& item : Items)
            sum += item.second;
        float const total = (float)sum;
        if (sum == 0.0)
            return end;
        float const target = (float)((double)rand() * (1.0f / 32768.0f) * total);
        double acc = 0.0;
        for (std::pair<T, float> const& item : Items)
        {
            acc += item.second;
            if (target <= acc)
                return &item;
        }
        return end;
    }

    std::pair<T, float>* Pick()
    {
        WeightedVector const& constThis = *this;
        return const_cast<std::pair<T, float>*>(constThis.Pick());
    }

    std::vector<std::pair<T, float>> Items;
};

// Instantiated in EquipDesc.cpp.
#ifndef COMMON_EXPORTS
extern template class COMMON_API WeightedVector<ReputationGroupID>;
#endif
