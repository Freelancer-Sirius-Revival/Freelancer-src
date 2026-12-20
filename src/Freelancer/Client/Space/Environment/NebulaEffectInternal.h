// Private to NebulaEffect.cpp, NebulaClouds.cpp and TexturePanels.cpp: the helpers more than
// one of them uses.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp, SpaceTerrainRenderComp.cpp and
// PlanetRing.cpp.

#pragma once

class INIReader;

// Defined in NebulaEffect.cpp.
// The "color" keys of the nebula and terrain readers: three values, each * 1/255 and stored
// as float, into out[0..2].
void ReadColor255(INIReader& reader, float* out);

// Defined in NebulaClouds.cpp.
// Ids 10..14 (the DXT formats) have alpha.
unsigned char TextureFormatHasAlpha(int formatID);

// Defined in TexturePanels.cpp.
// color += other per channel, summed as other + color; returns color.
float* Vec3AddInPlace(float* color, float const* other);
