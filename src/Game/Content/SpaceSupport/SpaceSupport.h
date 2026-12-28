// The list of guided ships of the SpaceSupport controller.
//
// Retail: Content.dll.

#pragma once

class CContentNpcShip;

// The guide of a registered ship gets every SpaceSupport message.
void __cdecl RegisterGuidedShip(CContentNpcShip* ship);
void __cdecl UnregisterGuidedShip(CContentNpcShip const* ship);
