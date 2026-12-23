// CDirectX9::CopyVertexData and its vertex converters. The fast converters are for the vertex
// formats that the game uses most; the generic ones take any format.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstddef>
#include <cstring>

// Constants local to this file.
namespace
{
    constexpr unsigned int POSITION_BYTES = 3 * sizeof(float);  // D3DFVF_XYZ
    constexpr unsigned int NORMAL_BYTES = 3 * sizeof(float);    // D3DFVF_NORMAL
    constexpr unsigned int DIFFUSE_BYTES = sizeof(D3DCOLOR);    // D3DFVF_DIFFUSE
    constexpr unsigned int TEXCOORD_BYTES = 2 * sizeof(float);  // one two-float texture set

    // A copy between two equal formats checks the colours only below this number of texture sets.
    constexpr unsigned int CHECKED_TEX_SET_LIMIT = 3;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The vertex formats of the fast converters. A part without a source keeps its bytes.
    struct VertexPosNorm  // FVF_POS_NORM
    {
        float Position[3];
        float Normal[3];
    };

    struct VertexPosNormTex1  // FVF_POS_NORM_TEX1
    {
        float Position[3];
        float Normal[3];
        float Tex0[2];
    };

    struct VertexPosNormDiffTex1  // FVF_POS_NORM_DIFF_TEX1
    {
        float Position[3];
        float Normal[3];
        D3DCOLOR Diffuse;
        float Tex0[2];
    };

    struct VertexPosNormTex2  // FVF_POS_NORM_TEX2
    {
        float Position[3];
        float Normal[3];
        float Tex0[2];
        float Tex1[2];
    };

    struct VertexPosNormDiffTex2  // FVF_POS_NORM_DIFF_TEX2
    {
        float Position[3];
        float Normal[3];
        D3DCOLOR Diffuse;
        float Tex0[2];
        float Tex1[2];
    };

    typedef void (*RpVertexConvFn)(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                   unsigned int startVertex, unsigned int count);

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

    void ConvSeqPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->Position.Base + startVertex * POSITION_BYTES;
        const unsigned char* normPtr = src->Normal.Base + startVertex * NORMAL_BYTES;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * TEXCOORD_BYTES;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex1);
        for (unsigned int index = 0; index < count; ++index)
        {
            std::memcpy(out + offsetof(VertexPosNormTex1, Position), posPtr, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex1, Normal), normPtr, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex1, Tex0), texPtr, TEXCOORD_BYTES);
            out += sizeof(VertexPosNormTex1);
            posPtr += POSITION_BYTES;
            normPtr += NORMAL_BYTES;
            texPtr += TEXCOORD_BYTES;
        }
    }

    // The indexed converters have an index array for each vertex part.

    // Retail: 0x06d1f602
    void ConvIndexedPosNorm_S18(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNorm);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNorm), ++posIdx, ++normIdx)
        {
            std::memcpy(out + offsetof(VertexPosNorm, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNorm, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
        }
    }

    // Retail: 0x06d1f818
    void ConvIndexedPosNorm_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex2);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormTex2), ++posIdx, ++normIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
        }
    }

    // Retail: 0x06d1fa33
    void ConvIndexedPosNorm_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormDiffTex2), ++posIdx, ++normIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
        }
    }

    // Retail: 0x06d1fc57
    void ConvIndexedPosNorm_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex1);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormTex1), ++posIdx, ++normIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormTex1, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex1, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
        }
    }

    // Retail: 0x06d1fe6f
    void ConvIndexedPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex2);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormTex2), ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Tex0),
                        src->Tex[0].Base + (*texIdx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d20138
    void ConvIndexedPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormDiffTex2), ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex0),
                        src->Tex[0].Base + (*texIdx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d20409
    void ConvIndexedPosNormDiffTex1S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormDiffTex2), ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Diffuse),
                        src->Diffuse.Base + (*diffIdx) * DIFFUSE_BYTES, DIFFUSE_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex0),
                        src->Tex[0].Base + (*texIdx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d20754
    void ConvIndexedPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* tex0Idx = src->Tex[0].IndexArray + startVertex;
        const unsigned long* tex1Idx = src->Tex[1].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormDiffTex2), ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex0),
                        src->Tex[0].Base + (*tex0Idx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex1),
                        src->Tex[1].Base + (*tex1Idx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d20ad2
    void ConvIndexedPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex1);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormTex1), ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormTex1, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex1, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex1, Tex0),
                        src->Tex[0].Base + (*texIdx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d20d92
    void ConvIndexedPosNormDiffTex1S24(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;
        const unsigned long* texIdx = src->Tex[0].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex1);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormDiffTex1), ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex1, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex1, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex1, Diffuse),
                        src->Diffuse.Base + (*diffIdx) * DIFFUSE_BYTES, DIFFUSE_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex1, Tex0),
                        src->Tex[0].Base + (*texIdx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d210dd
    void ConvIndexedPosNormTex2S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;
        const unsigned long* tex0Idx = src->Tex[0].IndexArray + startVertex;
        const unsigned long* tex1Idx = src->Tex[1].IndexArray + startVertex;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex2);
        for (unsigned int i = 0; i < count;
             ++i, out += sizeof(VertexPosNormTex2), ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out + offsetof(VertexPosNormTex2, Position),
                        src->Position.Base + (*posIdx) * POSITION_BYTES, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Normal),
                        src->Normal.Base + (*normIdx) * NORMAL_BYTES, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Tex0),
                        src->Tex[0].Base + (*tex0Idx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Tex1),
                        src->Tex[1].Base + (*tex1Idx) * TEXCOORD_BYTES, TEXCOORD_BYTES);
        }
    }

    // The sequential converters read all parts in vertex order.

    // Retail: 0x06d21be9
    void ConvSeqPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->Position.Base + startVertex * POSITION_BYTES;
        const unsigned char* normPtr = src->Normal.Base + startVertex * NORMAL_BYTES;
        const unsigned char* tex0Ptr = src->Tex[0].Base + startVertex * TEXCOORD_BYTES;
        const unsigned char* tex1Ptr = src->Tex[1].Base + startVertex * TEXCOORD_BYTES;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormDiffTex2),
                                 posPtr += POSITION_BYTES, normPtr += NORMAL_BYTES,
                                 tex0Ptr += TEXCOORD_BYTES, tex1Ptr += TEXCOORD_BYTES)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position), posPtr, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal), normPtr, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex0), tex0Ptr, TEXCOORD_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex1), tex1Ptr, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d21ea6
    void ConvSeqPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->Position.Base + startVertex * POSITION_BYTES;
        const unsigned char* normPtr = src->Normal.Base + startVertex * NORMAL_BYTES;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * TEXCOORD_BYTES;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormDiffTex2);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormDiffTex2),
                                 posPtr += POSITION_BYTES, normPtr += NORMAL_BYTES,
                                 texPtr += TEXCOORD_BYTES)
        {
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Position), posPtr, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Normal), normPtr, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormDiffTex2, Tex0), texPtr, TEXCOORD_BYTES);
        }
    }

    // Retail: 0x06d220df
    void ConvSeqPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->Position.Base + startVertex * POSITION_BYTES;
        const unsigned char* normPtr = src->Normal.Base + startVertex * NORMAL_BYTES;
        const unsigned char* texPtr = src->Tex[0].Base + startVertex * TEXCOORD_BYTES;
        unsigned char* out = dst + startVertex * sizeof(VertexPosNormTex2);
        for (unsigned int i = 0; i < count; ++i, out += sizeof(VertexPosNormTex2),
                                 posPtr += POSITION_BYTES, normPtr += NORMAL_BYTES,
                                 texPtr += TEXCOORD_BYTES)
        {
            std::memcpy(out + offsetof(VertexPosNormTex2, Position), posPtr, POSITION_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Normal), normPtr, NORMAL_BYTES);
            std::memcpy(out + offsetof(VertexPosNormTex2, Tex0), texPtr, TEXCOORD_BYTES);
        }
    }

    // A part that is missing in the source keeps its bytes.
    // Retail: 0x06d21450
    void ConvIndexedGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                            unsigned int startVertex, unsigned int count)
    {
        const unsigned int srcFvf = src->SrcFvf;

        const unsigned int posStride = src->Position.Stride;
        const unsigned long* posIdx = src->Position.IndexArray + startVertex;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->Normal.Stride;
        const unsigned long* normIdx = src->Normal.IndexArray + startVertex;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->Diffuse.Stride;
        const unsigned long* diffIdx = src->Diffuse.IndexArray + startVertex;

        const unsigned int srcTexCount = SourceTexSetCount(srcFvf);
        const unsigned char* texBase[D3DDP_MAXTEXCOORD] = {};
        unsigned int texStride[D3DDP_MAXTEXCOORD] = {};
        unsigned int texByteSize[D3DDP_MAXTEXCOORD] = {};
        const unsigned long* texIdx[D3DDP_MAXTEXCOORD] = {};
        for (unsigned int index = 0; index < srcTexCount; ++index)
        {
            const RpVertexStream* set = &src->Tex[index];
            texBase[index] = set->Base;
            texByteSize[index] = set->ByteSize;
            texStride[index] = set->Stride;
            texIdx[index] = set->IndexArray + startVertex;
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[D3DDP_MAXTEXCOORD] = {};
        for (unsigned int index = 0; index < dstTexCount && index < D3DDP_MAXTEXCOORD; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(
                dstFvf >> (index * TEXCOORD_SIZE_BITS + TEXCOORD_SIZE_FIRST_BIT));

        const unsigned int dstStride = FvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, src->Position.Base + (*posIdx) * posStride, POSITION_BYTES);
            ++posIdx;
            unsigned char* cursor = out + POSITION_BYTES;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, src->Normal.Base + (*normIdx) * normStride, NORMAL_BYTES);
                    ++normIdx;
                }
                cursor += NORMAL_BYTES;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, src->Diffuse.Base + (*diffIdx) * diffStride, DIFFUSE_BYTES);
                    ++diffIdx;
                }
                cursor += DIFFUSE_BYTES;
            }
            for (unsigned int index = 0; index < dstTexCount && index < D3DDP_MAXTEXCOORD; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texBase[index] + (*texIdx[index]) * texStride[index], texByteSize[index]);
                    ++texIdx[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    // A part that is missing in the source keeps its bytes.
    // Retail: 0x06d2230f
    void ConvSeqGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                        unsigned int startVertex, unsigned int count)
    {
        const unsigned int srcFvf = src->SrcFvf;

        const unsigned int posStride = src->Position.Stride;
        const unsigned char* posPtr = src->Position.Base + startVertex * posStride;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->Normal.Stride;
        const unsigned char* normPtr = src->Normal.Base + startVertex * normStride;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->Diffuse.Stride;
        const unsigned char* diffPtr = src->Diffuse.Base + startVertex * diffStride;

        const unsigned int srcTexCount = SourceTexSetCount(srcFvf);
        const unsigned char* texPtr[D3DDP_MAXTEXCOORD] = {};
        unsigned int texStride[D3DDP_MAXTEXCOORD] = {};
        unsigned int texByteSize[D3DDP_MAXTEXCOORD] = {};
        for (unsigned int index = 0; index < srcTexCount; ++index)
        {
            const RpVertexStream* set = &src->Tex[index];
            texByteSize[index] = set->ByteSize;
            texStride[index] = set->Stride;
            const unsigned char* setBase = set->Base;
            texPtr[index] = setBase + startVertex * texStride[index];
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[D3DDP_MAXTEXCOORD] = {};
        for (unsigned int index = 0; index < dstTexCount && index < D3DDP_MAXTEXCOORD; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(
                dstFvf >> (index * TEXCOORD_SIZE_BITS + TEXCOORD_SIZE_FIRST_BIT));

        const unsigned int dstStride = FvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, posPtr, POSITION_BYTES);
            posPtr += posStride;
            unsigned char* cursor = out + POSITION_BYTES;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, normPtr, NORMAL_BYTES);
                    normPtr += normStride;
                }
                cursor += NORMAL_BYTES;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, diffPtr, DIFFUSE_BYTES);
                    diffPtr += diffStride;
                }
                cursor += DIFFUSE_BYTES;
            }
            for (unsigned int index = 0; index < dstTexCount && index < D3DDP_MAXTEXCOORD; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texPtr[index], texByteSize[index]);
                    texPtr[index] += texStride[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    const unsigned int FVF_POS_NORM = D3DFVF_XYZ | D3DFVF_NORMAL;
    const unsigned int FVF_POS_NORM_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_DIFF_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2;
    const unsigned int FVF_POS_NORM_DIFF_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;

    struct FastConverter
    {
        unsigned int SrcFvf;
        unsigned int DstFvf;
        RpVertexConvFn Convert;
    };

    const FastConverter SEQUENTIAL_CONVERTERS[] = {
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_TEX1, ConvSeqPosNormTex1_S20},
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_TEX2, ConvSeqPosNormTex1_S28},
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_DIFF_TEX2, ConvSeqPosNormTex1_S2C},
        {FVF_POS_NORM_TEX2, FVF_POS_NORM_DIFF_TEX2, ConvSeqPosNormTex2S2C},
    };

    const FastConverter INDEXED_CONVERTERS[] = {
        {FVF_POS_NORM, FVF_POS_NORM, ConvIndexedPosNorm_S18},
        {FVF_POS_NORM, FVF_POS_NORM_TEX1, ConvIndexedPosNorm_S20},
        {FVF_POS_NORM, FVF_POS_NORM_TEX2, ConvIndexedPosNorm_S28},
        {FVF_POS_NORM, FVF_POS_NORM_DIFF_TEX2, ConvIndexedPosNorm_S2C},
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_TEX1, ConvIndexedPosNormTex1_S20},
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_TEX2, ConvIndexedPosNormTex1_S28},
        {FVF_POS_NORM_TEX1, FVF_POS_NORM_DIFF_TEX2, ConvIndexedPosNormTex1_S2C},
        {FVF_POS_NORM_DIFF_TEX1, FVF_POS_NORM_DIFF_TEX1, ConvIndexedPosNormDiffTex1S24},
        {FVF_POS_NORM_DIFF_TEX1, FVF_POS_NORM_DIFF_TEX2, ConvIndexedPosNormDiffTex1S2C},
        {FVF_POS_NORM_TEX2, FVF_POS_NORM_TEX2, ConvIndexedPosNormTex2S28},
        {FVF_POS_NORM_TEX2, FVF_POS_NORM_DIFF_TEX2, ConvIndexedPosNormTex2S2C},
    };

    RpVertexConvFn FindSequentialConverter(unsigned int srcFvf, unsigned int dstFvf)
    {
        for (const FastConverter& converter : SEQUENTIAL_CONVERTERS)
        {
            if (converter.SrcFvf == srcFvf && converter.DstFvf == dstFvf)
                return converter.Convert;
        }
        return ConvSeqGeneric;
    }

    RpVertexConvFn FindIndexedConverter(unsigned int srcFvf, unsigned int dstFvf)
    {
        for (const FastConverter& converter : INDEXED_CONVERTERS)
        {
            if (converter.SrcFvf == srcFvf && converter.DstFvf == dstFvf)
                return converter.Convert;
        }
        return ConvIndexedGeneric;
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

    const unsigned int srcFvf = src->SrcFvf;
    const unsigned int SELECT_SAME_FVF = 1;
    const unsigned int selector = (unsigned int)(srcFvf == dstFvf) | (src->Flags & (RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED));

    switch (selector)
    {
    case 0:
        FindSequentialConverter(srcFvf, dstFvf)(dst, dstFvf, src, startVertex, count);
        break;
    case SELECT_SAME_FVF:
        if (IsSameFormatSupported(dstFvf))
            FindSequentialConverter(srcFvf, dstFvf)(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED:
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
    {
        const unsigned int stride = FvfStride(dstFvf);
        const unsigned char* srcBuf = src->Position.Base + startVertex * src->Position.Stride;
        std::memcpy(dst + startVertex * stride, srcBuf, (size_t)stride * count);
        break;
    }
    case RP_VERTEX_SRC_INDEXED:
        FindIndexedConverter(srcFvf, dstFvf)(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INDEXED | SELECT_SAME_FVF:
        if (IsSameFormatSupported(dstFvf))
            FindIndexedConverter(srcFvf, dstFvf)(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INDEXED | RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
        break;
    default:
        break;
    }
    return GR_OK;
}
