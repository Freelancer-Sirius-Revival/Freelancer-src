// Random choices: an index, and an element by its weight.
//
// Retail: Content.dll.

#pragma once

#include <cstdlib>
#include <functional>

// 0 .. count - 1, with one call of rand.
inline int RandomIndex(int count)
{
    return (rand() * count) / 32768;
}

// Draws an element of values by its weight. weight is a member or a function of the element. The
// end, without a call of rand, when values is empty or all weights are 0.
template <typename ContainerType, typename WeightType>
auto PickByWeight(ContainerType& values, WeightType weight) -> decltype(values.begin())
{
    double sum = 0.0;
    for (auto const& value : values)
        sum += std::invoke(weight, value);
    if (sum == 0.0)
        return values.end();
    float const storedSum = (float)sum;
    float const target = (float)((double)rand() * (1.0 / 32768.0) * (double)storedSum);
    double running = 0.0;
    for (auto it = values.begin(); it != values.end(); ++it)
    {
        running += std::invoke(weight, *it);
        if ((double)target <= running)
            return it;
    }
    return values.end();
}
