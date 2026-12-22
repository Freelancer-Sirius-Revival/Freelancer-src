// Private to NebulaEffect.cpp, NebulaClouds.cpp and TexturePanels.cpp: the helpers more than
// one of them uses.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp, SpaceTerrainRenderComp.cpp and
// PlanetRing.cpp.

#pragma once

class INIReader;
struct TexShape; // ShapeDB.h

// rand() * RAND_SCALE is a random fraction in [0, 1) (1 / 32768, one more than RAND_MAX).
constexpr float RAND_SCALE = 3.0517578125e-05f;
// rand() spans [0, RAND_RANGE).
constexpr int RAND_RANGE = 32768;

// The low byte of a colour channel ORed with this and shifted left by 8 twice leaves 0xff in
// the top byte: the alpha of an opaque ARGB colour word.
constexpr unsigned OPAQUE_ALPHA_SEED = 0xffffff00;

// Defined in NebulaEffect.cpp.
// The "color" keys of the nebula and terrain readers: three values, each * 1/255 and stored
// as float, into out[0..2].
void ReadColor255(INIReader& reader, float* out);

// Defined in NebulaClouds.cpp.
// Whether the shape's texture has alpha; the answer is kept in the shape.
bool ShapeHasAlpha(TexShape& shape);
// Scale the weights to a sum of 1 (no zero test).
void NormalizeWeights(float* weights, int count);

// Defined in TexturePanels.cpp.
// color += other per channel, summed as other + color; returns color.
float* Vec3AddInPlace(float* color, float const* other);
