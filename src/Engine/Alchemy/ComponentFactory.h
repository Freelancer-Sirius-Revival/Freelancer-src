// Retail: alchemy.dll.

#pragma once

namespace AlchemyImpl
{
    // Registers the factories of all components and makes the particle pools. Called when the DLL
    // is loaded.
    void InitializeAlchemyModule();

} // namespace AlchemyImpl
