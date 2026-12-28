// Compression of network messages with zlib, one complete stream per message.
//
// Retail: DALib.dll, class DPNetCodec.

#pragma once

#include "zlib-ng.h"

class DPNetCodec
{
public:
    // A shorter message is sent uncompressed.
    static const unsigned int MIN_COMPRESS_SIZE = 0x20;
    // The size of the client's buffer for one decompressed block (CDPClient::DispatchMsgs). A
    // larger message is sent uncompressed.
    static const unsigned int MAX_DECOMPRESSED_SIZE = 0x7fff;

    DPNetCodec();
    ~DPNetCodec();

    // False when the message is too short or does not fit into output.
    bool Compress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);
    // False when the input is not one complete stream or does not fit into output.
    bool Decompress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity);

    unsigned long GetLastCompressedSize() const { return m_LastCompressedSize; }
    unsigned long GetLastDecompressedSize() const { return m_LastDecompressedSize; }

private:
    zng_stream m_DeflateStream{};
    zng_stream m_InflateStream{};
    unsigned long m_LastCompressedSize = 0;
    unsigned long m_LastDecompressedSize = 0;
};
