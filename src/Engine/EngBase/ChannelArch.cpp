// The ChannelArchetype component: a channel read from the "Channel" node of a file, its frame
// decompression and duration.
//
// Retail: EngBase.dll, Src\EngBase\Channel\channel_arch.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/BitCast.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

// Constants local to this file.
namespace
{
    constexpr Genresult CHANNEL_READ_FAILED = (Genresult)0xFFFFFFFA;
    constexpr int EVENT_KEY_FLOATS = 2;  // time and relocated key
} // namespace

// Variables local to this file.
namespace
{
    // The live channel archetype count (the constructor counts up, the destructor down).
    unsigned long s_ChannelArchetypeLive = 0;
} // namespace

// Counts the archetype.
// Retail: 0x0661d730
CChannelArchetypeObject::CChannelArchetypeObject()
{
    s_ChannelArchetypeLive += 1;
}

// Variables local to this file.
namespace
{
    // Shared compressed-frame scratch; freed with the last channel archetype.
    unsigned char* s_ChannelFramePool = nullptr;
    unsigned long s_ChannelFramePoolSize = 0;
} // namespace

// The last live archetype also frees the shared frame pool.
// Retail: 0x0661d750
CChannelArchetypeObject::~CChannelArchetypeObject()
{
    if (m_Frames != nullptr)
        std::free(m_Frames);
    s_ChannelArchetypeLive -= 1;
    if (s_ChannelArchetypeLive == 0 && s_ChannelFramePool != nullptr)
    {
        std::free(s_ChannelFramePool);
        s_ChannelFramePool = nullptr;
        s_ChannelFramePoolSize = 0;
    }
}

// Time-stamped frames skip their leading time.
// Retail: 0x0661d7a0
const unsigned char* CChannelArchetypeObject::FramePayload(unsigned long index) const
{
    const unsigned long skip = (double)m_SampleRate < 0.0 ? sizeof(float) : 0;
    return m_Frames + m_Stride * index + skip;
}

// No checks.
// Retail: 0x0661d7e0
Genresult DACOM_API CChannelArchetypeObject::GetFlags(unsigned long* out)
{
    *out = m_Flags;
    return GR_OK;
}

// No checks.
// Retail: 0x0661d800
Genresult DACOM_API CChannelArchetypeObject::GetDuration(float* out)
{
    *out = m_Duration;
    return GR_OK;
}

// A negative m_SampleRate means each frame carries its own timestamp.
double CChannelArchetypeObject::FrameTime(unsigned long index) const
{
    if (!((double)m_SampleRate >= 0.0))
    {
        float time = 0.0f;
        std::memcpy(&time, m_Frames + m_Stride * index, sizeof(time));
        return (double)time;
    }
    return (double)((unsigned long long)index) * (double)m_SampleRate;
}

// Find the upper frame for interpolation, stopping at the last frame.
// Retail: 0x0661d820
unsigned long CChannelArchetypeObject::FrameIndexAt(float time) const
{
    if ((double)m_SampleRate > 0.0)
    {
        const unsigned long last = m_FrameCount - 1;
        const long long truncated = (long long)((double)time / (double)m_SampleRate);
        const unsigned long index = (unsigned long)truncated + 1;
        return last < index ? last : index;
    }
    unsigned long lo = 0;
    unsigned long hi = m_FrameCount - 1;
    unsigned long mid = hi >> 1;
    if (hi == 0)
        return mid;
    do
    {
        if (!(FrameTime(mid) <= (double)time))
            hi = mid;
        else
            lo = mid + 1;
        mid = (hi + lo) >> 1;
    } while (lo < hi);
    return mid;
}

// Helpers local to this file.
namespace
{
    // The Header file of a channel.
    struct ChannelHeaderRecord
    {
        unsigned long FrameCount;
        float SampleRate;  // negative: each frame stores its key time
        unsigned long Flags;
    };
    static_assert(sizeof(ChannelHeaderRecord) == 0xC, "Channel header record");

    unsigned long ChannelStrideFromHeader(unsigned long flags, float sampleRate)
    {
        // A negative sample rate stores a key time with each frame.
        unsigned long stride = ChannelFrameBytes(flags);
        if (sampleRate < 0.0f)
            stride += sizeof(float);
        return stride;
    }
} // namespace

// Read the packed frame block and expand it before computing the last frame's time.
// Retail: 0x0661d8d0
Genresult DACOM_API CChannelArchetypeObject::Load(IFileSystem* fileSystem)
{
    if (fileSystem == nullptr)
        return GR_INVALID_PARMS;

    FileSystemDesc desc;
    desc.Init(NAME_HEADER, NAME_FILE_SYSTEM);
    desc.Implementation = NAME_DOS;
    const int headerHandle = fileSystem->OpenByDesc(&desc);
    if (headerHandle == (int)NO_FILE_HANDLE)
        return CHANNEL_READ_FAILED;
    ChannelHeaderRecord header;
    unsigned long bytesRead = 0;
    const int headerOk = fileSystem->Read((unsigned long)headerHandle, &header, sizeof(header),
                                  &bytesRead, 0);
    fileSystem->CloseFile((unsigned long)headerHandle);
    if (headerOk == 0 || bytesRead != sizeof(header))
        return CHANNEL_READ_FAILED;

    m_FrameCount = header.FrameCount;
    BitCopy(m_SampleRate, header.SampleRate);
    m_Flags = header.Flags;
    m_Stride = ChannelStrideFromHeader(m_Flags, m_SampleRate);

    desc.Path = NAME_FRAMES;
    const int framesHandle = fileSystem->OpenByDesc(&desc);
    if (framesHandle == (int)NO_FILE_HANDLE)
        return CHANNEL_READ_FAILED;
    const unsigned long fileSize = fileSystem->GetSize((unsigned long)framesHandle, 0);
    // Scalar keys can have extra data after the frames. A truncated block has no last frame.
    const unsigned long long frameBytes = (unsigned long long)m_FrameCount * m_Stride;
    if (m_FrameCount == 0 || frameBytes > fileSize ||
        (m_Flags != CHANNEL_FLAG_SCALAR_ONLY && frameBytes != fileSize))
    {
        fileSystem->CloseFile((unsigned long)framesHandle);
        return GR_GENERIC;
    }

    // Only the unpacked block belongs to the channel, including after a short read.
    const bool packed = (m_Flags & CHANNEL_COMPRESS_MASK) != 0;
    unsigned char* frames;
    if (packed)
    {
        // Constant channels can store all values in the flags.
        const unsigned long capacity = fileSize == 0 ? 1 : fileSize;
        if (capacity > s_ChannelFramePoolSize)
        {
            auto* pool = static_cast<unsigned char*>(std::realloc(s_ChannelFramePool, capacity));
            if (pool == nullptr)
            {
                fileSystem->CloseFile((unsigned long)framesHandle);
                return GR_OUT_OF_MEMORY;
            }
            s_ChannelFramePool = pool;
            s_ChannelFramePoolSize = capacity;
        }
        frames = s_ChannelFramePool;
    }
    else
    {
        frames = static_cast<unsigned char*>(std::malloc(fileSize));
        if (frames == nullptr)
        {
            fileSystem->CloseFile((unsigned long)framesHandle);
            return GR_OUT_OF_MEMORY;
        }
    }

    const int framesOk = fileSystem->Read((unsigned long)framesHandle, frames, fileSize,
                                          &bytesRead, 0);
    fileSystem->CloseFile((unsigned long)framesHandle);
    if (framesOk == 0 || bytesRead != fileSize)
    {
        if (!packed)
            std::free(frames);
        return CHANNEL_READ_FAILED;
    }

    std::free(m_Frames);
    m_Frames = packed ? DecompressFrames(frames) : frames;
    if (m_Frames == nullptr)
        return GR_OUT_OF_MEMORY;
    const unsigned long last = m_FrameCount - 1;
    if ((double)m_SampleRate < 0.0)
    {
        float time = 0.0f;
        std::memcpy(&time, m_Frames + m_Stride * last, sizeof(time));
        m_Duration = time;
    }
    else
    {
        m_Duration = (float)((double)((unsigned long long)last) * (double)m_SampleRate);
    }
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // One output dword of DecompressFrames.
    void ChannelPutDword(unsigned char*& dst, const void* value)
    {
        std::memcpy(dst, value, sizeof(float));
        dst += sizeof(float);
    }

    void ChannelPutFloat(unsigned char*& dst, float value)
    {
        ChannelPutDword(dst, &value);
    }

    // A packed quaternion component times SHORT_TO_UNIT (1/32767). A 16-bit integer times a float
    // is exact in a double, so nothing is rounded here.
    double ChannelUnpackShort(const unsigned char* src)
    {
        short packed = 0;
        std::memcpy(&packed, src, sizeof(packed));
        return (double)packed * (double)SHORT_TO_UNIT;
    }
} // namespace

// The parts of DecompressFrames.
namespace
{
    // The frame layout a channel's flags describe.
    struct PackedLayout
    {
        bool Position;   // three floats
        bool ZeroPos;    // no position stored, unpacked as zero
        bool Quat;       // four floats
        bool Ident;      // no orientation stored, unpacked as the identity
        bool Comp3;      // three shorts: X, Y, Z of a unit quaternion
        bool Axis;       // three shorts: a rotation axis scaled by the angle
        bool Comp4;      // four shorts of a nearly unit quaternion

        explicit PackedLayout(unsigned long flags)
            : Position((flags & CHANNEL_FLAG_POSITION) != 0)
            , ZeroPos((flags & CHANNEL_FLAG_ZERO_POS) != 0)
            , Quat((flags & CHANNEL_FLAG_QUAT) != 0)
            , Ident((flags & CHANNEL_FLAG_IDENT_QUAT) != 0)
            , Comp3((flags & CHANNEL_FLAG_COMP_QUAT3) != 0)
            , Axis((flags & CHANNEL_FLAG_COMP_AXIS) != 0)
            , Comp4((flags & CHANNEL_FLAG_COMP_QUAT4) != 0)
        {
        }

        bool HasPos() const { return Position || ZeroPos; }
        bool HasQuat() const { return Quat || Ident || Comp3 || Axis || Comp4; }
    };

    // FATAL and false for flags the unpacker cannot expand: scalar data, or more than one form
    // of the position or of the orientation.
    bool CheckPackedFlags(unsigned long flags, const PackedLayout& layout)
    {
        if ((flags & (CHANNEL_FLAG_SCALAR | CHANNEL_FLAG_SCALAR_ONLY)) != 0)
        {
            FdumpAt(FDUMP_FATAL, __FILE__, __LINE__,
                    "Cannot uncompress data other than vectors and quaternions");
            return false;
        }
        if (layout.Position && layout.ZeroPos)
        {
            FdumpAt(FDUMP_FATAL, __FILE__, __LINE__,
                    "Inconsistent specification for vector data");
            return false;
        }
        const bool quat = layout.Quat;
        const bool ident = layout.Ident;
        const bool comp3 = layout.Comp3;
        const bool axis = layout.Axis;
        const bool comp4 = layout.Comp4;
        const bool anyPacked = comp3 || axis || comp4;
        if ((quat && ident) || ((quat || ident) && anyPacked) || (comp3 && axis) ||
            (comp3 && comp4) || (axis && comp4))
        {
            FdumpAt(FDUMP_FATAL, __FILE__, __LINE__,
                    "Inconsistent specification for quaternion data");
            return false;
        }
        return true;
    }

    // Three shorts: W follows from the unit length.
    void UnpackQuat3(const unsigned char*& src, unsigned char*& dst)
    {
        // X and Y stay on the FPU, Z is rounded to float.
        const double x = ChannelUnpackShort(src);
        const double y = ChannelUnpackShort(src + sizeof(short));
        const float z = (float)(ChannelUnpackShort(src + 2 * sizeof(short)));
        src += PACKED_TRIPLE_BYTES;
        const double sum = (double)z * (double)z + y * y + x * x;
        const float sumStored = (float)sum;
        double w = 0.0;
        if (sum < 1.0)
            w = std::sqrt(1.0 - (double)sumStored);
        ChannelPutFloat(dst, (float)w);
        ChannelPutFloat(dst, (float)x);
        ChannelPutFloat(dst, (float)y);
        ChannelPutFloat(dst, z);
    }

    // Three shorts: the rotation axis times the angle in half turns.
    void UnpackAxis(const unsigned char*& src, unsigned char*& dst)
    {
        // Z is stored as float and the FPU value multiplied by it.
        const double x = ChannelUnpackShort(src);
        const double y = ChannelUnpackShort(src + sizeof(short));
        const double zFull = ChannelUnpackShort(src + 2 * sizeof(short));
        const float z = (float)zFull;
        src += PACKED_TRIPLE_BYTES;
        const double sum = zFull * (double)z + y * y + x * x;
        if (sum > 0.0)
        {
            const double length = std::sqrt(sum);
            const double sine = std::sin((double)PI_FLOAT * length * 0.5);
            const float sineStored = (float)sine;
            const float scale = (float)(sine / length);
            const double w = std::sqrt(1.0 - (double)sineStored *
                                                 (double)sineStored);
            ChannelPutFloat(dst, (float)w);
            ChannelPutFloat(dst, (float)(x * (double)scale));
            ChannelPutFloat(dst, (float)(y * (double)scale));
            ChannelPutFloat(dst, (float)((double)scale *
                                                    (double)z));
        }
        else
        {
            ChannelPutFloat(dst, 1.0f);
            ChannelPutFloat(dst, (float)x);
            ChannelPutFloat(dst, (float)y);
            ChannelPutFloat(dst, z);
        }
    }

    // Four shorts, brought to unit length by one Newton step.
    void UnpackQuat4(const unsigned char*& src, unsigned char*& dst)
    {
        // X and Y stay on the FPU, Z is rounded to float, W is stored as float and the FPU
        // value multiplied by it. Only the first output uses the unrounded mid.
        const double x = ChannelUnpackShort(src);
        const double y = ChannelUnpackShort(src + sizeof(short));
        const float z = (float)(ChannelUnpackShort(src + 2 * sizeof(short)));
        const double wFull = ChannelUnpackShort(src + 3 * sizeof(short));
        const float w = (float)wFull;
        src += PACKED_QUAT_BYTES;
        const double sum = wFull * (double)w +
                           (double)z * (double)z + y * y + x * x;
        const double mid = (3.0 - sum) * 0.5;
        const float midStored = (float)mid;
        ChannelPutFloat(dst, (float)(mid * x));
        ChannelPutFloat(dst, (float)((double)midStored * y));
        ChannelPutFloat(dst, (float)((double)midStored *
                                                (double)z));
        ChannelPutFloat(dst, (float)((double)midStored *
                                                (double)w));
    }
} // namespace

// Expand the shared scratch data into a private block and update the flags and stride.
// Retail: 0x0661db70
unsigned char* CChannelArchetypeObject::DecompressFrames(const unsigned char* src)
{
    const PackedLayout layout(m_Flags);
    if (!CheckPackedFlags(m_Flags, layout))
    {
        // Keep invalid packed frames in a private block (docs/deviations.md, guards).
        const unsigned long size = m_FrameCount * m_Stride;
        auto* frames = static_cast<unsigned char*>(std::malloc(size));
        if (frames != nullptr)
            std::memcpy(frames, src, size);
        return frames;
    }

    const bool stamp = (double)m_SampleRate < 0.0;
    m_Flags &= ~CHANNEL_COMPRESS_MASK;
    if (layout.HasPos())
        m_Flags |= CHANNEL_FLAG_POSITION;
    if (layout.HasQuat())
        m_Flags |= CHANNEL_FLAG_QUAT;
    m_Stride = ChannelStrideFromHeader(m_Flags, m_SampleRate);

    // Expanding constant or packed values can exceed the addressable size.
    const unsigned long long size = (unsigned long long)m_FrameCount * m_Stride;
    if (size > SIZE_MAX)
        return nullptr;
    auto* out = static_cast<unsigned char*>(std::malloc((size_t)size));
    if (out == nullptr)
        return nullptr;
    unsigned char* dst = out;
    for (unsigned long frame = 0; frame < m_FrameCount; ++frame)
    {
        if (stamp)
        {
            ChannelPutDword(dst, src);
            src += sizeof(float);
        }
        if (layout.Position)
        {
            ChannelPutDword(dst, src);
            ChannelPutDword(dst, src + sizeof(float));
            ChannelPutDword(dst, src + 2 * sizeof(float));
            src += sizeof(Vector);
        }
        else if (layout.ZeroPos)
        {
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
        }

        if (layout.Quat)
        {
            ChannelPutDword(dst, src);
            ChannelPutDword(dst, src + sizeof(float));
            ChannelPutDword(dst, src + 2 * sizeof(float));
            ChannelPutDword(dst, src + 3 * sizeof(float));
            src += sizeof(Quaternion);
        }
        else if (layout.Ident)
        {
            ChannelPutFloat(dst, 1.0f);
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
        }
        else if (layout.Comp3)
            UnpackQuat3(src, dst);
        else if (layout.Axis)
            UnpackAxis(src, dst);
        else if (layout.Comp4)
            UnpackQuat4(src, dst);
    }
    return out;
}

// Return borrowed frame payloads and the fraction between them. At the end both
// pointers refer to the last frame.
// Retail: 0x0661e1a0
Genresult DACOM_API CChannelArchetypeObject::Sample(float time, const unsigned char** outA,
                                                     const unsigned char** outB, float* alpha)
{
    float duration = 0.0f;
    GetDuration(&duration);
    if (!((double)time >= 0.0))
        return GR_INVALID_PARMS;
    if (!(time <= duration))
        return GR_INVALID_PARMS;
    const unsigned long hi = FrameIndexAt(time);
    const double timeHi = FrameTime(hi);
    if (!(timeHi > (double)time))
    {
        const unsigned char* payload = FramePayload(hi);
        *outB = payload;
        *outA = payload;
        *alpha = 0.0f;
        return GR_OK;
    }
    const unsigned long lo = hi - 1;
    const double timeLo = FrameTime(lo);
    *alpha = (float)(((double)time - timeLo) / (timeHi - timeLo));
    *outA = FramePayload(lo);
    *outB = FramePayload(hi);
    return GR_OK;
}

// The first or the last frame.
// Retail: 0x0661e2e0
Genresult DACOM_API CChannelArchetypeObject::GetFrame(unsigned char last, const unsigned char** out)
{
    long index = 0;
    if (last != 0)
    {
        index = (long)(m_FrameCount - 1);
        if (index < 0)
            return GR_GENERIC;
    }
    *out = FramePayload((unsigned long)index);
    return GR_OK;
}

// Count all exact matches. Report overflow if the time and key pairs exceed capacity.
// Retail: 0x0661e310
Genresult DACOM_API CChannelArchetypeObject::CollectAt(float time, float* outKeys,
                                                        unsigned long capacity, unsigned long* count)
{
    *count = 0;
    if (m_Flags != CHANNEL_FLAG_SCALAR_ONLY)
        return GR_GENERIC;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < m_FrameCount; ++index)
    {
        if (FrameTime(index) != (double)time)
            continue;

        if (*count < capacity)
        {
            outKeys[*count * EVENT_KEY_FLOATS] = time;
            const unsigned long key = RelocatedKey(index);
            std::memcpy(outKeys + *count * EVENT_KEY_FLOATS + 1, &key, sizeof(key));
        }
        else
            result = GR_GENERIC;
        *count += 1;
    }
    return result;
}

// The payload dword is an offset past the end of the frame block. No checks.
// Retail: 0x0661e3d0
unsigned long CChannelArchetypeObject::RelocatedKey(unsigned long index) const
{
    const unsigned char* payload = FramePayload(index);
    unsigned long reloc = 0;
    std::memcpy(&reloc, payload, sizeof(reloc));
    return m_Stride * m_FrameCount + (unsigned long)m_Frames + reloc;
}

// Constants local to this file.
namespace
{
    // -1e-7f and +1e-7f.
    const float CHANNEL_TIME_EPS_NEG = -1.0000000116860974e-07f;
    const float CHANNEL_TIME_EPS_POS = 1.0000000116860974e-07f;
} // namespace

// Collect keys strictly between the endpoints in playback order. Count every key
// even when only the first capacity pairs fit.
// Retail: 0x0661e400
Genresult DACOM_API CChannelArchetypeObject::CollectRange(float time0, float time1, float* outKeys,
                                                          unsigned long capacity, unsigned long* count)
{
    *count = 0;
    if (m_Flags != CHANNEL_FLAG_SCALAR_ONLY)
        return GR_GENERIC;
    float duration = 0.0f;
    GetDuration(&duration);
    const float durEps = duration + CHANNEL_TIME_EPS_POS;
    if (!(time0 >= CHANNEL_TIME_EPS_NEG) || !(time0 <= durEps))
        return GR_INVALID_PARMS;
    if (!(time1 >= CHANNEL_TIME_EPS_NEG) || !(time1 <= durEps))
        return GR_INVALID_PARMS;
    if (time0 == time1)
        return GR_INVALID_PARMS;

    // A range can start or end before the first timestamp. Both boundaries then start
    // just outside the frame array, on the side from which playback enters it.
    long start = time0 < time1 ? -1 : (long)m_FrameCount;
    long stop = start;
    long step = 1;
    if (time0 < time1)
    {
        for (long index = 0; index < (long)m_FrameCount; ++index)
        {
            const double frameTime = this->FrameTime((unsigned long)index);
            if (frameTime <= (double)time0)
                start = index;
            if (!(frameTime < (double)time1))
                break;
            stop = index;
        }
        start += 1;
        stop += 1;
    }
    else
    {
        step = -1;
        for (long index = (long)m_FrameCount - 1; index >= 0; --index)
        {
            const double frameTime = this->FrameTime((unsigned long)index);
            if (frameTime >= (double)time0)
                start = index;
            if (!(frameTime > (double)time1))
                break;
            stop = index;
        }
        start -= 1;
        stop -= 1;
    }

    while (start != stop)
    {
        if (*count < capacity)
        {
            outKeys[*count * EVENT_KEY_FLOATS] =
                (float)(this->FrameTime((unsigned long)start));
            const unsigned long key = RelocatedKey((unsigned long)start);
            std::memcpy(outKeys + *count * EVENT_KEY_FLOATS + 1, &key, sizeof(key));
        }
        start += step;
        *count += 1;
    }
    return GR_OK;
}

// Also return the frame times. The fraction uses the rounded lower time and the
// full upper time.
// Retail: 0x0661e670
Genresult DACOM_API CChannelArchetypeObject::SamplePair(float time, const unsigned char** outLo,
                                                         const unsigned char** outHi, float* timeLo,
                                                         float* timeHi, float* alpha)
{
    float duration = 0.0f;
    GetDuration(&duration);
    if (!((double)time >= 0.0))
        return GR_INVALID_PARMS;
    if (!(time <= duration))
        return GR_INVALID_PARMS;
    const unsigned long hi = FrameIndexAt(time);
    const double frameTime = this->FrameTime(hi);
    if (!(frameTime > (double)time))
    {
        const unsigned char* payload = FramePayload(hi);
        *outHi = payload;
        *outLo = payload;
        const double again = this->FrameTime(hi);
        *timeHi = (float)again;
        *timeLo = (float)again;
        *alpha = 0.0f;
        return GR_OK;
    }
    const unsigned long lo = hi - 1;
    *timeLo = (float)(this->FrameTime(lo));
    *timeHi = (float)frameTime;
    *alpha = (float)(((double)time - (double)(*timeLo)) /
                                (frameTime - (double)(*timeLo)));
    *outLo = FramePayload(lo);
    *outHi = FramePayload(hi);
    return GR_OK;
}

// Retail: 0x0661e800
Genresult DACOM_API CChannelArchetypeFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != AGG_DESC_SIZE_CHANNEL_ARCHETYPE ||
        std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CChannelArchetypeObject* object = new (std::nothrow) CChannelArchetypeObject;
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    *out = object;
    return GR_OK;
}

// Answers IChannelArchetype only.
// Retail: 0x0661e8e0
Genresult DACOM_API CChannelArchetypeObject::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(IID_ChannelArchetype, iid) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = this;
    return GR_OK;
}

// Retail: 0x0661e990
unsigned long DACOM_API CChannelArchetypeObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// At zero the count is reset to 1 before the object is deleted.
// Retail: 0x0661e9a0
unsigned long DACOM_API CChannelArchetypeObject::Release()
{
    if (m_RefCount != 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;

    m_RefCount = 1;
    delete this;
    return 0;
}
