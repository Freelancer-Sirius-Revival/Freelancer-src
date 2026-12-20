// Compression codec for network messages: independent reusable zlib deflate and inflate
// streams, one single-shot call per message. Messages under 0x20 bytes are not compressed.
//
// Retail: DALib.dll, class DPNetCodec.

#pragma once

#include "zlib.h"

// Independent reusable deflate/inflate streams; each operation resets its stream.
class DPNetCodec
{
public:
    // Compress refuses a message shorter than this; it is sent raw.
    static const unsigned int MIN_COMPRESS_SIZE = 0x20;
    // The client inflates every received block into a buffer of this many bytes
    // (CDPClient::DispatchMsgs), so a larger message is sent raw.
    static const unsigned int MAX_DECOMPRESSED_SIZE = 0x7fff;

    DPNetCodec();
    ~DPNetCodec();

    // Single-shot deflate. Returns false for inputSize < 0x20 (too small to
    // bother compressing).
    bool Compress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);
    // Single-shot inflate.
    bool Decompress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);

    unsigned long GetLastCompressedSize() const { return m_LastCompressedSize; }
    unsigned long GetLastDecompressedSize() const { return m_LastDecompressedSize; }

private:
    z_stream m_DeflateStream{};
    z_stream m_InflateStream{};
    unsigned long m_LastCompressedSize = 0;
    unsigned long m_LastDecompressedSize = 0;
};
