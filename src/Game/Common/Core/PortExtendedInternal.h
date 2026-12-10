// The loader of port_extended.ini inside Common.dll (the registration side is in
// Common/PortExtended.h).
//
// Port-only: no retail counterpart.

#pragma once

namespace PortExtended
{
    // Reads the file at relPath (relative to the data folder), keeps its entries for tables
    // registered later and writes their values into the registered tables' variables. False
    // when the file cannot be opened.
    bool Load(char const* relPath);
} // namespace PortExtended
