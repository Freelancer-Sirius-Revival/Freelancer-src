// A mesh of an asteroid field, uploaded once per frame and drawn at many places.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

#include "Common/Fuse.h" // extern template of std::vector<unsigned short>, which Common.dll exports
#include "Common/ColorRGB.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <vector>

struct IMaterial;
struct IMeshRead;
struct IRenderableMesh;

// D3DFVF_XYZ
// D3DFVF_NORMAL
// D3DFVF_DIFFUSE
// D3DFVF_TEX2, as IRenderableMesh::CopyVertexData writes it.
struct AsteroidMeshVertex
{
    Vector Position;
    Vector Normal;
    unsigned Diffuse;
    float Tex[2][2];
};
static_assert(offsetof(AsteroidMeshVertex, Normal) == 0x0c, "asteroid mesh vertex normal +0x0c");
static_assert(offsetof(AsteroidMeshVertex, Diffuse) == 0x18, "asteroid mesh vertex diffuse +0x18");
static_assert(offsetof(AsteroidMeshVertex, Tex) == 0x1c, "asteroid mesh vertex tex +0x1c");
static_assert(sizeof(AsteroidMeshVertex) == 0x2c, "asteroid mesh vertex stride 0x2c");

class AsteroidMesh
{
public:
    AsteroidMesh() = default;
    ~AsteroidMesh();
    AsteroidMesh(AsteroidMesh const&) = delete;
    AsteroidMesh& operator=(AsteroidMesh const&) = delete;

    void Clear();
    // The material and the primitive type of the first face group. The material of the first mesh
    // is kept.
    void TakeMaterial(IMeshRead* mesh);
    // Adds the vertices and indices of a mesh at a place in this one.
    void Append(IRenderableMesh* mesh, Matrix const& orient, Vector const& offset);

    bool IsEmpty() const { return m_Vertices.empty(); }
    bool HasMaterial() const { return m_Material != nullptr; }

    // Copies the vertices into video memory and binds the material. False when the vertex buffer
    // cannot be locked.
    bool Upload(VertexMemoryLock& outLock) const;
    // At the transform that is set (SetAsteroidTransform). The opaque states are set for every
    // draw, the blend states only when blending is false. blending: the blend states are set.
    void Draw(VertexMemoryLock const& lock, D3DMATERIAL8 const& material, bool& blending) const;

private:
    std::vector<AsteroidMeshVertex> m_Vertices;
    std::vector<unsigned short> m_Indices;
    IMaterial* m_Material = nullptr; // holds a reference
    unsigned m_PrimitiveType = 0;
};

// The renderer lights either in view space or in world space.
void SetAsteroidTransform(Transform const& world, Transform const& view);

// lit: false shows the diffuse colour as the ambient one. The alpha is 0.
D3DMATERIAL8 AsteroidMaterial(ColorRGB const& diffuse, ColorRGB const& ambient, bool lit);

// Pairs of a state and a value up to a state of 0.
extern unsigned const RS_ASTEROID_OPAQUE[7];
extern unsigned const RS_ASTEROID_BLEND[11];

// D3DRS_ALPHAREF
constexpr int ASTEROID_ALPHA_REF_BLEND = 5;
constexpr int ASTEROID_ALPHA_REF_OPAQUE = 0x7f;
