// InitializeAlchemyModule, which DllMain calls when alchemy.dll loads.
//
// Retail: alchemy.dll.

#pragma once

namespace AlchemyImpl
{
    // Registers the factories of all components and makes the particle pools.
    void InitializeAlchemyModule();

} // namespace AlchemyImpl
