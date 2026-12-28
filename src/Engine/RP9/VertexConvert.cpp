// CDirectX9::CopyVertexData, which copies vertices from any source format into a vertex buffer.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstring>

// Constants local to this file.
namespace
{
    constexpr unsigned int POSITION_BYTES = 3 * sizeof(float);  // D3DFVF_XYZ
    constexpr unsigned int NORMAL_BYTES = 3 * sizeof(float);    // D3DFVF_NORMAL
    constexpr unsigned int DIFFUSE_BYTES = sizeof(D3DCOLOR);    // D3DFVF_DIFFUSE
    constexpr unsigned int TWO_COORDS_BYTES = 2 * sizeof(float); // D3DFVF_TEXTUREFORMAT2

    // A copy between two equal formats checks the colours only below this number of texture sets.
    constexpr unsigned int CHECKED_TEX_SET_LIMIT = 3;
} // namespace

// Helpers local to this file.
namespace
{
    unsigned int Rp9TexelByteSize(unsigned int code)
    {
        switch (code & TEXCOORD_SIZE_MASK)
        {
        case D3DFVF_TEXTUREFORMAT2: return 2 * sizeof(float);
        case D3DFVF_TEXTUREFORMAT3: return 3 * sizeof(float);
        case D3DFVF_TEXTUREFORMAT4: return 4 * sizeof(float);
        default: return sizeof(float);  // D3DFVF_TEXTUREFORMAT1
        }
    }

    // At most the number of texture streams in RpVertexSrcDesc.
    unsigned int SourceTexSetCount(unsigned int srcFvf)
    {
        unsigned int const streams = sizeof(RpVertexSrcDesc::Tex) / sizeof(RpVertexStream);
        unsigned int const count = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        return count < streams ? count : streams;
    }

    // Copies the parts that both formats have. A part that is missing in the source keeps its bytes. With
    // RP_VERTEX_SRC_INDEXED each part has its own index array.
    // Retail: 0x06d21450
    template <bool INDEXED>
    void ConvertVertices(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* source,
                         unsigned int startVertex, unsigned int count)
    {
        // A copy, because dst could point to the source for all the compiler knows.
        const RpVertexSrcDesc src = *source;
        const unsigned int srcFvf = src.SrcFvf;
        const unsigned int commonParts = srcFvf & dstFvf;
        const unsigned int srcTexCount = SourceTexSetCount(srcFvf);
        const unsigned int dstStride = FvfStride(dstFvf);
        unsigned int const wantedTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int const dstTexCount = wantedTexCount < D3DDP_MAXTEXCOORD ? wantedTexCount : D3DDP_MAXTEXCOORD;
        unsigned int dstTexByteSize[D3DDP_MAXTEXCOORD] = {};
        for (unsigned int set = 0; set < dstTexCount; ++set)
            dstTexByteSize[set] = Rp9TexelByteSize(dstFvf >> (set * TEXCOORD_SIZE_BITS + TEXCOORD_SIZE_FIRST_BIT));

        for (unsigned int vertex = startVertex; vertex < startVertex + count; ++vertex)
        {
            auto const element = [vertex](const RpVertexStream& stream)
            { return stream.Base + (INDEXED ? stream.IndexArray[vertex] : vertex) * stream.Stride; };

            unsigned char* out = dst + vertex * dstStride;
            std::memcpy(out, element(src.Position), POSITION_BYTES);
            out += POSITION_BYTES;
            if ((commonParts & D3DFVF_NORMAL) != 0)
                std::memcpy(out, element(src.Normal), NORMAL_BYTES);
            if ((dstFvf & D3DFVF_NORMAL) != 0)
                out += NORMAL_BYTES;
            if ((commonParts & D3DFVF_DIFFUSE) != 0)
                std::memcpy(out, element(src.Diffuse), DIFFUSE_BYTES);
            if ((dstFvf & D3DFVF_DIFFUSE) != 0)
                out += DIFFUSE_BYTES;
            for (unsigned int set = 0; set < dstTexCount; ++set)
            {
                if (set < srcTexCount)
                    {
                    // Nearly all sets have two values; a copy of a known size is faster.
                    if (src.Tex[set].ByteSize == TWO_COORDS_BYTES)
                        std::memcpy(out, element(src.Tex[set]), TWO_COORDS_BYTES);
                    else
                        std::memcpy(out, element(src.Tex[set]), src.Tex[set].ByteSize);
                }
                out += dstTexByteSize[set];
            }
        }
    }

    // A copy between two equal formats does nothing for transformed vertices and for a specular
    // colour without a diffuse one.
    bool IsSameFormatSupported(unsigned int fvf)
    {
        if ((fvf & D3DFVF_XYZRHW) != 0)
            return false;
        const unsigned int texSetCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        return texSetCount >= CHECKED_TEX_SET_LIMIT ||
               (fvf & (D3DFVF_DIFFUSE | D3DFVF_SPECULAR)) != D3DFVF_SPECULAR;
    }
} // namespace

// startVertex counts in the source and in the destination. An unsupported combination copies
// nothing and still returns GR_OK.
// Retail: 0x06d114c5
Genresult DACOM_API CDirectX9::CopyVertexData(void* destination, unsigned int dstFvf,
                                           const RpVertexSrcDesc* src,
                                           unsigned int startVertex, unsigned int count)
{
    unsigned char* dst = static_cast<unsigned char*>(destination);
    const bool sameFormat = src->SrcFvf == dstFvf;
    const bool indexed = (src->Flags & RP_VERTEX_SRC_INDEXED) != 0;
    const bool interleaved = (src->Flags & RP_VERTEX_SRC_INTERLEAVED) != 0;
    if (interleaved && !indexed && sameFormat)
    {
        const unsigned int stride = FvfStride(dstFvf);
        std::memcpy(dst + startVertex * stride, src->Position.Base + startVertex * src->Position.Stride,
                    (size_t)stride * count);
        return GR_OK;
    }

    const bool supported = interleaved ? sameFormat || !indexed : !sameFormat || IsSameFormatSupported(dstFvf);
    if (supported && indexed)
        ConvertVertices<true>(dst, dstFvf, src, startVertex, count);
    else if (supported)
        ConvertVertices<false>(dst, dstFvf, src, startVertex, count);
    return GR_OK;
}
