// The vertex of beams, particles, tunnels, clouds and rock pictures: a coloured point of a texture.

#pragma once

#include "SDK/D3D8Min.h"
#include "X86Math/X86Math.h"

constexpr unsigned EFFECT_VERTEX_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

struct EffectVertex
{
    Vector Position;
    unsigned Color; // D3DCOLOR
    float U;
    float V;
};

static_assert(sizeof(EffectVertex) == 0x18, "Effect vertex stride 0x18");
