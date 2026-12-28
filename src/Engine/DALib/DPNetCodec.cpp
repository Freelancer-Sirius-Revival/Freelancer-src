// DPNetCodec (DPNetCodec.h): zlib deflate and inflate of single network messages.
//
// Retail: DALib.dll, class DPNetCodec.

#include "DPNetCodec.h"

// Retail: 0x065c1000
DPNetCodec::DPNetCodec()
{
    zng_deflateInit(&m_DeflateStream, Z_DEFAULT_COMPRESSION);
    zng_inflateInit(&m_InflateStream);
}

// Retail: 0x065c1090
DPNetCodec::~DPNetCodec()
{
    zng_deflateEnd(&m_DeflateStream);
    zng_inflateEnd(&m_InflateStream);
}

// Retail: 0x065c10b0
bool DPNetCodec::Compress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity)
{
    if (inputSize < MIN_COMPRESS_SIZE)
        return false;

    m_DeflateStream.next_in = static_cast<Bytef*>((void*)input);
    m_DeflateStream.avail_in = inputSize;
    m_DeflateStream.next_out = static_cast<Bytef*>(output);
    m_DeflateStream.avail_out = outputCapacity;
    const int result = zng_deflate(&m_DeflateStream, Z_FINISH);
    m_LastCompressedSize = m_DeflateStream.total_out;
    zng_deflateReset(&m_DeflateStream);
    return result == Z_STREAM_END;
}

// False for data that is not one complete deflate stream; the client then uses the data as it is.
// Retail: 0x065c1110
bool DPNetCodec::Decompress(const void* input, unsigned int inputSize, void* output, unsigned int outputCapacity)
{
    m_InflateStream.next_in = static_cast<Bytef*>((void*)input);
    m_InflateStream.avail_in = inputSize;
    m_InflateStream.next_out = static_cast<Bytef*>(output);
    m_InflateStream.avail_out = outputCapacity;
    const int result = zng_inflate(&m_InflateStream, Z_FINISH);
    m_LastDecompressedSize = m_InflateStream.total_out;
    zng_inflateReset(&m_InflateStream);
    return result == Z_STREAM_END;
}
