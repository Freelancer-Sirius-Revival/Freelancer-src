// The loader of decomp_extended.ini inside Common.dll (the registration side is in
// Common/DecompExtended.h).
//
// Decomp-only: no retail counterpart.

#pragma once

namespace DecompExtended
{
    // Reads the file at relPath (relative to dataPath, or with a null dataPath to the data file
    // system's folder), keeps its entries for tables registered later and writes their values
    // into the registered tables' variables. False when the file cannot be opened.
    bool Load(char const* relPath, char const* dataPath = nullptr);
} // namespace DecompExtended
