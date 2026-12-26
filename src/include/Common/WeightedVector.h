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
    explicit WeightedVector(const std::vector<T>& ids)
    {
        Items.reserve(ids.size());
        for (const T& id : ids)
            Items.push_back(std::pair<T, float>(id, 1.0f));
    }

    // Each value gets the weight 1.
    const WeightedVector& operator=(const std::vector<T>& ids)
    {
        Items.clear();
        Items.reserve(ids.size());
        for (const T& id : ids)
            Items.push_back(std::pair<T, float>(id, 1.0f));
        return *this;
    }

    double GetSumOfWeights() const
    {
        double sum = 0.0;
        for (const std::pair<T, float>& item : Items)
            sum += item.second;
        return sum;
    }

    // Calls rand once unless the weights add up to 0.
    // The end when the weights add up to 0. The sums must stay double: rounded to float they can
    // lead to another choice.
    const std::pair<T, float>* Pick() const
    {
        const std::pair<T, float>* end = Items.data() + Items.size();
        if (Items.empty())
            return end;
        double sum = 0.0;
        for (const std::pair<T, float>& item : Items)
            sum += item.second;
        const float total = (float)sum;
        if (sum == 0.0)
            return end;
        const float target = (float)((double)rand() * (1.0f / 32768.0f) * total);
        double acc = 0.0;
        for (const std::pair<T, float>& item : Items)
        {
            acc += item.second;
            if (target <= acc)
                return &item;
        }
        return end;
    }

    std::pair<T, float>* Pick()
    {
        const WeightedVector& constThis = *this;
        return const_cast<std::pair<T, float>*>(constThis.Pick());
    }

    std::vector<std::pair<T, float>> Items;
};

// Instantiated in EquipDesc.cpp.
#ifndef COMMON_EXPORTS
extern template class COMMON_API WeightedVector<ReputationGroupID>;
#endif
