// CChannelArchetypeObject, the ChannelArchetype component.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class ChannelArchetypeObject.

#pragma once

#include "EngBase/EngBase.h"

// One animation channel: Load reads a 0xC-byte Header plus a Frames blob.
struct CChannelArchetypeObject : IChannelArchetype
{
private:
    unsigned long m_FrameCount = 0;
    float m_SampleRate = 0.0f;      // Time between frames, negative for explicit timestamps.
    unsigned long m_Flags = 0;
    unsigned char* m_Frames = nullptr;
    unsigned long m_Stride = 0;  // Bytes per frame, including any timestamp.
    float m_Duration = 0.0f;
    unsigned long m_RefCount = 1;

public:
    CChannelArchetypeObject();
    ~CChannelArchetypeObject();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Load(IFileSystem* fileSystem) override;
    Genresult DACOM_API GetDuration(float* out) override;
    Genresult DACOM_API GetFlags(unsigned long* out) override;
    Genresult DACOM_API Sample(float time, const unsigned char** outA, const unsigned char** outB,
                                float* alpha) override;
    Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                    const unsigned char** outHi, float* timeLo, float* timeHi,
                                    float* alpha) override;
    Genresult DACOM_API GetFrame(bool last, const unsigned char** out) override;
    Genresult DACOM_API CollectRange(float time0, float time1, ChannelEventKey* outKeys,
                                        unsigned long capacity, unsigned long* count) override;
    Genresult DACOM_API CollectAt(float time, ChannelEventKey* outKeys, unsigned long capacity,
                                     unsigned long* count) override;

    // Defined in ChannelArch.cpp.
    const unsigned char* FramePayload(unsigned long index) const;

    // Defined in ChannelArch.cpp.
    double FrameTime(unsigned long index) const;

    // Defined in ChannelArch.cpp.
    unsigned long FrameIndexAt(float time) const;

    // Defined in ChannelArch.cpp.
    unsigned char* DecompressFrames(const unsigned char* src);

    // Defined in ChannelArch.cpp.
    const unsigned char* RelocatedKey(unsigned long index) const;
};
