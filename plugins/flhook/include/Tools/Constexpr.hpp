#pragma once

#include <array>

#include "Tools/Typedefs.hpp"

constexpr int TimeUpdate = 50;
constexpr GameClientID MaxClientId = (GameClientID)249;

// Decomp port: an array with one element for each client id from 0 to MaxClientId.
template<typename T>
struct ClientArray : std::array<T, static_cast<size_t>(MaxClientId) + 1>
{
	T& operator[](ClientId client) { return this->data()[static_cast<size_t>(client)]; }
	const T& operator[](ClientId client) const { return this->data()[static_cast<size_t>(client)]; }
};
