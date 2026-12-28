// CChannelArchetypeObject, the ChannelArchetype component.
//
// Not standalone: it relies on the types and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class ChannelArchetypeObject.

#pragma once

#include "EngBase/EngBase.h"

#include <memory>

// One animation channel: Load reads a 0xC-byte Header plus a Frames blob.
struct CChannelArchetypeObject : CCountedComponent<CChannelArchetypeObject, IChannelArchetype>
{
private:
    unsigned long m_FrameCount = 0;
    float m_SampleRate = 0.0f;      // time between frames; negative: each frame stores its time
    unsigned long m_Flags = 0;
    std::unique_ptr<unsigned char[]> m_Frames;
    unsigned long m_Stride = 0;  // bytes per frame, with the time
    float m_Duration = 0.0f;

public:
    // IChannelArchetype only.
    IDAComponent* FindInterface(const char* iid);

    Genresult DACOM_API Load(IFileSystem* fileSystem) override;
    Genresult DACOM_API GetDuration(float* out) override;
    Genresult DACOM_API GetFlags(unsigned long* out) override;
    Genresult DACOM_API Sample(float time, const unsigned char** outA, const unsigned char** outB,
                                float* alpha) override;
    Genresult DACOM_API SamplePair(float time, const unsigned char** outLo,
                                    const unsigned char** outHi, float* timeLo, float* timeHi,
                                    float* alpha) override;
    Genresult DACOM_API GetFrame(bool last, const unsigned char** out) const override;
    Genresult DACOM_API CollectRange(float time0, float time1, ChannelEventKey* outKeys,
                                        unsigned long capacity, unsigned long* count) override;
    Genresult DACOM_API CollectAt(float time, ChannelEventKey* outKeys, unsigned long capacity,
                                     unsigned long* count) override;

    const unsigned char* FramePayload(unsigned long index) const;

    double FrameTime(unsigned long index) const;

    unsigned long FrameIndexAt(float time) const;

    // Null when there is not enough memory.
    std::unique_ptr<unsigned char[]> DecompressFrames(std::unique_ptr<unsigned char[]> packed);

    const unsigned char* RelocatedKey(unsigned long index) const;
};
