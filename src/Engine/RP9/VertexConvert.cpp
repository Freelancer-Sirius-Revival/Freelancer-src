// The vertex converters of CDirectX9::CopyVertexData: the FVF jump tables, the generic
// sequential and indexed converters and the hard-coded paths, and CopyVertexData itself.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\dx8_vertex_buffer.h.

#include "RP9Internal.h"

#include <cstddef>
#include <cstdio>
#include <cstring>

// Constants local to this file.
namespace
{
    // The bytes of the vertex parts the fixed-layout converters copy; they are also the source
    // strides of those converters.
    constexpr unsigned int POSITION_BYTES = 3 * sizeof(float);  // D3DFVF_XYZ
    constexpr unsigned int NORMAL_BYTES = 3 * sizeof(float);    // D3DFVF_NORMAL
    constexpr unsigned int DIFFUSE_BYTES = sizeof(D3DCOLOR);    // D3DFVF_DIFFUSE
    constexpr unsigned int TEXCOORD_BYTES = 2 * sizeof(float);  // one two-float texture set

    // The texture set counts below this one have their own entries in the jump tables; the
    // others use JUMP_TABLE_FALLBACK.
    constexpr unsigned int JUMP_TABLE_TEX_SET_LIMIT = 3;
    constexpr unsigned int JUMP_TABLE_FALLBACK = 0x40;
    constexpr unsigned int JUMP_TABLE_SIZE = JUMP_TABLE_FALLBACK + 1;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The destination vertex layouts of the fixed-layout converters, in FVF order. A converter
    // writes only the parts it has a source for; the other bytes keep their content.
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

    // Conversion callbacks read the canonical source-stream descriptor.

    typedef void (*RpVertexConvFn)(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                   unsigned int startVertex, unsigned int count);

    unsigned int Rp9TexelByteSize(unsigned int code)
    {
        switch (code & FVF_TEXCOORD_SIZE_MASK)
        {
        case D3DFVF_TEXTUREFORMAT2: return 2 * sizeof(float);
        case D3DFVF_TEXTUREFORMAT3: return 3 * sizeof(float);
        case D3DFVF_TEXTUREFORMAT4: return 4 * sizeof(float);
        default: return sizeof(float);  // D3DFVF_TEXTUREFORMAT1
        }
    }

    // The source's texture coordinate sets the generic converters copy: the FVF's count, at
    // most the descriptor's streams. A destination set without a source set keeps its bytes.
    unsigned int SourceTexSetCount(unsigned int srcFvf)
    {
        unsigned int const streams = sizeof(RpVertexSrcDesc::Tex) / sizeof(RpVertexStream);
        unsigned int const count = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        return count < streams ? count : streams;
    }

    // The empty no-op jump-table target.
    // Retail: 0x06d1f5fd
    void ConvNoOp(unsigned char*, unsigned int, const RpVertexSrcDesc*, unsigned int, unsigned int)
    {
    }

    // Copy sequential position/normal/UV channels using their fixed source strides.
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

    // Indexed converters retain fixed per-channel source strides.

    // Retail: 0x06d1f602
    void ConvIndexedPosNorm_S18(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // VertexPosNorm, written whole.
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
        // VertexPosNormTex2: position and normal written, the texture sets left untouched.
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
        // VertexPosNormDiffTex2: position and normal written, the rest left untouched.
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
        // VertexPosNormTex1: position and normal written, the texture set left untouched.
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
        // VertexPosNormTex2: position, normal and the first texture set written.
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
        // VertexPosNormDiffTex2: position, normal and the first texture set written; the
        // diffuse colour and the second texture set left untouched.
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
        // VertexPosNormDiffTex2: everything but the second texture set written.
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
        // VertexPosNormDiffTex2: everything but the diffuse colour written.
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
        // VertexPosNormTex1, written whole.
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
        // VertexPosNormDiffTex1, written whole.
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
        // VertexPosNormTex2, written whole.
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

    // ---- Fixed-shape sequential (family-A) converters: source streams are already in
    // vertex order (no per-channel index arrays); the source strides are the part sizes,
    // advanced directly by startVertex / vertex.

    // Retail: 0x06d21be9
    void ConvSeqPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // VertexPosNormDiffTex2: everything but the diffuse colour written.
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
        // VertexPosNormDiffTex2: position, normal and the first texture set written; the
        // diffuse colour and the second texture set left untouched.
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
        // VertexPosNormTex2: position, normal and the first texture set written; the second
        // texture set left untouched.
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

    // The static buffers the generic converters sprintf their "SLOOOW" message into; nothing
    // reads them back.
    char s_ConvSeqMessage[0x100];
    char s_ConvIndexedMessage[0x100];

    // Both generic paths read at most the descriptor's two texture streams, whatever the FVF
    // count (SourceTexSetCount).

    // Each channel has its own indices. Copy the source byte count and advance by the destination size.
    // Retail: 0x06d21450
    void ConvIndexedGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                            unsigned int startVertex, unsigned int count)
    {
        // Family-B (indexed) generic FVF conversion fallback. The message only goes into the
        // static buffer s_ConvIndexedMessage; nothing prints it.
        sprintf(s_ConvIndexedMessage,
                "VertexBufferManager: Using SLOOOW indexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->SrcFvf, dstFvf);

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
                dstFvf >> (index * FVF_TEXCOORD_SIZE_BITS + FVF_TEXCOORD_SIZE_SHIFT));

        const unsigned int dstStride = CDirectX9::FvfStride(dstFvf);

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

    // Advance each source by its own stride. Missing channels leave the destination bytes intact.
    // Retail: 0x06d2230f
    void ConvSeqGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                        unsigned int startVertex, unsigned int count)
    {
        // Family-A (sequential) generic FVF conversion fallback. The message only goes into the
        // static buffer s_ConvSeqMessage; nothing prints it.
        sprintf(s_ConvSeqMessage,
                "VertexBufferManager: Using SLOOOW unindexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->SrcFvf, dstFvf);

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
                dstFvf >> (index * FVF_TEXCOORD_SIZE_BITS + FVF_TEXCOORD_SIZE_SHIFT));

        const unsigned int dstStride = CDirectX9::FvfStride(dstFvf);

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

    // The two jump tables. JUMP_TABLE_FALLBACK in each is the "3+ texcoords, non-direct"
    // fallback slot.
    const RpVertexConvFn FAMILY_A_SEQ_JUMP_TABLE[JUMP_TABLE_SIZE] = {
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqPosNormTex1_S20, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric,
    };

    const RpVertexConvFn FAMILY_B_INDEXED_JUMP_TABLE[JUMP_TABLE_SIZE] = {
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNorm_S18, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex1_S20, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormDiffTex1S24, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex2S28, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric,
    };

    // The two-coordinate layout shares the last block of entries with three coordinates.
    unsigned int Rp9FvfJumpIndex(unsigned int fvf)
    {
        // The index formula is the same for both jump tables. Index bits: 0 D3DFVF_XYZRHW,
        // 1 D3DFVF_NORMAL, 2-3 D3DFVF_DIFFUSE and D3DFVF_SPECULAR, 4-5 the low two bits of the
        // texture set count, with 2 moved to 3.
        unsigned int texBucket = (fvf >> D3DFVF_TEXCOUNT_SHIFT) & 3;
        unsigned int high = texBucket << 4;
        if (texBucket == 2)
            high = 3 << 4;
        return high | ((fvf & (D3DFVF_DIFFUSE | D3DFVF_SPECULAR)) >> 4) |
               ((fvf & D3DFVF_NORMAL) >> 3) | ((fvf & D3DFVF_XYZRHW) >> 2);
    }

    unsigned int Rp9JumpTableIndex(unsigned int dstFvf)
    {
        if (((dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) < JUMP_TABLE_TEX_SET_LIMIT ||
            (dstFvf & D3DFVF_XYZRHW) != 0)
            return Rp9FvfJumpIndex(dstFvf);
        return JUMP_TABLE_FALLBACK;
    }

    // The layouts the hard-coded converters below are specialised for (Pos = XYZ, Norm = NORMAL,
    // Diff = DIFFUSE; the TexN suffix is the texture-coordinate count).
    const unsigned int FVF_POS_NORM = D3DFVF_XYZ | D3DFVF_NORMAL;
    const unsigned int FVF_POS_NORM_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_DIFF_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2;
    const unsigned int FVF_POS_NORM_DIFF_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;

    // The RP_VERTEX_SRC_INDEXED case of the dispatch, as a truth table.
    void DispatchFamilyBHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                  unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNorm_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNorm_S28(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX1) { ConvIndexedPosNorm_S20(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_DIFF_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormDiffTex1S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex2S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
    }

    // The case-0 chain of the dispatch, flattened the same way.
    void DispatchFamilyASeqHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                     unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvSeqPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvSeqPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2 && dstFvf == FVF_POS_NORM_DIFF_TEX2)
        {
            ConvSeqPosNormTex2S2C(dst, dstFvf, src, startVertex, count);
            return;
        }
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
    }
} // namespace

// startVertex offsets both source and destination. Unsupported combinations still return GR_OK.
// Retail: 0x06d114c5
Genresult DACOM_API CDirectX9::CopyVertexData(void* destination, unsigned int dstFvf,
                                           const RpVertexSrcDesc* src,
                                           unsigned int startVertex, unsigned int count)
{
    unsigned char* dst = static_cast<unsigned char*>(destination);

    // No test of destination, src or count (a zero count reaches the converters, which copy
    // nothing).
    const unsigned int srcFvf = src->SrcFvf;
    // Bit 0 of the selector: the source has the destination's FVF.
    const unsigned int SELECT_SAME_FVF = 1;
    const unsigned int selector = (unsigned int)(srcFvf == dstFvf) | (src->Flags & (RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED));

    switch (selector)
    {
    case 0:
        DispatchFamilyASeqHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case SELECT_SAME_FVF:
        FAMILY_A_SEQ_JUMP_TABLE[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED:
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
        break;
    case RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
    {
        // Direct/interleaved source, matching layout: byte-for-byte copy.
        const unsigned int stride = FvfStride(dstFvf);
        const unsigned char* srcBuf = src->Position.Base + startVertex * src->Position.Stride;
        std::memcpy(dst + startVertex * stride, srcBuf, (size_t)stride * count);
        break;
    }
    case RP_VERTEX_SRC_INDEXED:
        DispatchFamilyBHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case RP_VERTEX_SRC_INDEXED | SELECT_SAME_FVF:
        FAMILY_B_INDEXED_JUMP_TABLE[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex,
                                                               count);
        break;
    case RP_VERTEX_SRC_INDEXED | RP_VERTEX_SRC_INTERLEAVED | SELECT_SAME_FVF:
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
        break;
    default:
        // Indexed and interleaved with another FVF: nothing is copied.
        break;
    }
    return GR_OK;
}
