// The listener of the sound-effects component and the EAX reverb around it.
//
// Retail: SoundManager.dll, Src\SoundManager\SoundMan.cpp.

#include "SoundManagerInternal.h"
#include "Decomp/BitCast.h"

#include <cstring>

// Constants local to this file.
namespace
{
    // The EAX reverb: the number of standard environments, the ranges SetEaxPreview clamps the
    // volume, decay time (seconds) and damping to, and the property that takes all four values in
    // one call.
    constexpr unsigned int EAX_ENVIRONMENT_COUNT = 26;
    constexpr double EAX_REVERB_VOLUME_MIN = 0.0;
    constexpr double EAX_REVERB_VOLUME_MAX = 1.0;
    constexpr double EAX_REVERB_DECAY_MIN = 0.1;
    constexpr double EAX_REVERB_DECAY_MAX = 100.0;
    constexpr double EAX_REVERB_DAMPING_MIN = 0.0;
    constexpr double EAX_REVERB_DAMPING_MAX = 2.0;
    constexpr unsigned long EAX_REVERB_ALL_PROPERTIES = 0;
} // namespace

// Types local to this file.
namespace
{
    // A buffer and the DSBUFFERDESC that creates it. A stack object: the users call
    // ReleaseBuffer at each exit themselves; there is no destructor.
    struct DsBufferDescWrapper
    {
        // Retail: 0x06ee1000
        explicit DsBufferDescWrapper(WAVEFORMATEX* format)
        {
            Buffer = nullptr;
            memset(&Desc, 0, sizeof(Desc));
            Desc.dwSize = sizeof(Desc);
            Desc.lpwfxFormat = format;
            Desc.dwFlags = DSBCAPS_CTRL3D;
            Desc.dwBufferBytes = DSBSIZE_MIN;
        }

        // Retail: 0x06ee7600
        void ReleaseBuffer()
        {
            if (Buffer != nullptr)
            {
                Buffer->Release();
                Buffer = nullptr;
            }
        }

        IDirectSoundBuffer* Buffer;
        DSBUFFERDESC Desc;
    };
} // namespace

// Retail: 0x06ee6d50
void CSoundManager::ApplyListener()
{
    // Pushes the stored listener state as-is. Every listener call here and in the setters below
    // is DS3D_DEFERRED; the mixer commits them.
    if (m_Listener == nullptr)
        return;
    m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    m_Listener->SetDistanceFactor(m_DistanceFactor, DS3D_DEFERRED);
    m_Listener->SetDopplerFactor(m_DopplerFactor, DS3D_DEFERRED);
    m_Listener->SetRolloffFactor(m_RolloffFactor, DS3D_DEFERRED);
}

// Retail: 0x06ee23d0
Genresult DACOM_API CSoundManager::SetOrientation(Vector const* front, Vector const* up)
{
    // Front is stored negated; both Z components are scaled by m_CoordScale.
    const float scale = (float)m_CoordScale;
    m_Front.x = -front->x;
    m_Front.y = -front->y;
    m_Front.z = -front->z * scale;
    m_Up.x = up->x;
    m_Up.y = up->y;
    m_Up.z = up->z * scale;
    if (m_Listener != nullptr)
    {
        m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    }
    return GR_OK;
}

// Retail: 0x06ee2380
Genresult DACOM_API CSoundManager::SetOrientationFromMatrix(const Matrix* orient)
{
    // Front = column 2, Up = column 1, passed on to SetOrientation.
    Vector inUp;
    Vector inFront;
    inUp = {orient->e[0][1], orient->e[1][1], orient->e[2][1]};
    inFront = {orient->e[0][2], orient->e[1][2], orient->e[2][2]};
    return SetOrientation(&inFront, &inUp);
}

// Retail: 0x06ee24a0
Genresult DACOM_API CSoundManager::SetListenerPosition(Vector const* pos)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Position.x = pos->x;
    m_Position.y = pos->y;
    m_Position.z = pos->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2500
Genresult DACOM_API CSoundManager::SetListenerVelocity(Vector const* vel)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Velocity.x = vel->x;
    m_Velocity.y = vel->y;
    m_Velocity.z = vel->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDistanceFactor(float value)
{
    m_DistanceFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDistanceFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDopplerFactor(float value)
{
    m_DopplerFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDopplerFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetRolloffFactor(float value)
{
    m_RolloffFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetRolloffFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2730
Genresult DACOM_API CSoundManager::GetOrientationSpace(Vector* front, Vector* up)
{
    // Undoes SetOrientation's negation of Front.
    const float scale = (float)m_CoordScale;
    front->x = m_Front.x;
    front->y = m_Front.y;
    front->z = m_Front.z * scale;
    *front = -*front;
    up->x = m_Up.x;
    up->y = m_Up.y;
    up->z = m_Up.z * scale;
    return GR_OK;
}

// Retail: 0x06ee25f0
Genresult DACOM_API CSoundManager::GetOrientationMatrix(Matrix* out9)
{
    // The columns are right, up and front.
    Vector spaceFront;
    Vector spaceUp;
    GetOrientationSpace(&spaceFront, &spaceUp);
    Vector const right = (m_Flags & SOUND_FLAG_RIGHT_HANDED) != 0 ? Cross(m_Front, m_Up)
                                                                  : Cross(m_Up, m_Front);
    out9->e[0][0] = right.x;
    out9->e[0][1] = spaceUp.x;
    out9->e[0][2] = spaceFront.x;
    out9->e[1][0] = right.y;
    out9->e[1][1] = spaceUp.y;
    out9->e[1][2] = spaceFront.y;
    out9->e[2][0] = (float)m_CoordScale * right.z;
    out9->e[2][1] = spaceUp.z;
    out9->e[2][2] = spaceFront.z;
    return GR_OK;
}

// Retail: 0x06ee27c0
Genresult DACOM_API CSoundManager::GetListenerPosition(Vector* out)
{
    out->x = m_Position.x;
    out->y = m_Position.y;
    out->z = m_Position.z * (float)m_CoordScale;
    return GR_OK;
}

// Retail: 0x06ee2810
Genresult DACOM_API CSoundManager::GetListenerVelocity(Vector* out)
{
    out->x = m_Velocity.x;
    out->y = m_Velocity.y;
    out->z = m_Velocity.z * (float)m_CoordScale;
    return GR_OK;
}

float DACOM_API CSoundManager::GetDistanceFactor() const
{
    return m_DistanceFactor;
}

float DACOM_API CSoundManager::GetDopplerFactor() const
{
    return m_DopplerFactor;
}

float DACOM_API CSoundManager::GetRolloffFactor() const
{
    return m_RolloffFactor;
}

// Retail: 0x06ee6e20
void CSoundManager::ApplyListenerFromSource(ISoundListenerPose* pose)
{
    // Position and velocity share one vector. The three factors share one float.
    // Each successful getter can see the value left by the preceding call.
    Vector inFront;
    Vector inUp;
    inFront = {0.0f, 0.0f, 1.0f};
    inUp = {0.0f, 1.0f, 0.0f};
    Vector inVec = {};
    float inScalar = 1.0f;
    if (pose->GetOrientation(&inFront, &inUp) >= 0)
        SetOrientation(&inFront, &inUp);
    if (pose->GetPosition(&inVec) >= 0)
        SetListenerPosition(&inVec);
    if (pose->GetVelocity(&inVec) >= 0)
        SetListenerVelocity(&inVec);
    if (pose->GetDistanceFactor(&inScalar) >= 0)
        SetDistanceFactor(inScalar);
    if (pose->GetDopplerFactor(&inScalar) >= 0)
        SetDopplerFactor(inScalar);
    if (pose->GetRolloffFactor(&inScalar) >= 0)
        SetRolloffFactor(inScalar);
    ApplyListener();
}

void FillProbeFormat(WAVEFORMATEX* format)
{
    format->wFormatTag = WAVE_FORMAT_PCM;
    format->nChannels = 2;
    format->nSamplesPerSec = 22050;
    format->nAvgBytesPerSec = 22050 * 4;
    format->nBlockAlign = 4;
    format->wBitsPerSample = 16;
    format->cbSize = 0;
}

// Save the previous EAX settings on first use so ShutdownDevice can restore them.
// Retail: 0x06ee2100
Genresult DACOM_API CSoundManager::SetEaxPreview(int env, float vol, float decay, float damp)
{
    // An out-of-range env becomes 0 (not clamped to the last one). The values are stored before the
    // SOUND_FLAG_EAX test. The probe buffer comes from DsBufferDescWrapper.
    if (m_DirectSound == nullptr)
        return GR_GENERIC;

    m_EaxEnv = ((unsigned int)env < EAX_ENVIRONMENT_COUNT) ? env : 0;
    // Each clamp compares the float against a double constant; NaN is stored unchanged.
    if ((double)vol < EAX_REVERB_VOLUME_MIN)
        m_EaxVol = (float)EAX_REVERB_VOLUME_MIN;
    else if ((double)vol > EAX_REVERB_VOLUME_MAX)
        m_EaxVol = (float)EAX_REVERB_VOLUME_MAX;
    else
        m_EaxVol = vol;
    if ((double)decay < EAX_REVERB_DECAY_MIN)
        m_EaxDecay = (float)EAX_REVERB_DECAY_MIN;
    else if ((double)decay > EAX_REVERB_DECAY_MAX)
        m_EaxDecay = (float)EAX_REVERB_DECAY_MAX;
    else
        m_EaxDecay = decay;
    if ((double)damp < EAX_REVERB_DAMPING_MIN)
        m_EaxDamp = (float)EAX_REVERB_DAMPING_MIN;
    else if ((double)damp > EAX_REVERB_DAMPING_MAX)
        m_EaxDamp = (float)EAX_REVERB_DAMPING_MAX;
    else
        m_EaxDamp = damp;

    if ((m_Flags & SOUND_FLAG_EAX) == 0)
        return GR_GENERIC;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    if (m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr) != 0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    IKsPropertySet* propertySet = nullptr;
    if (wrapper.Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) !=
        0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    ULONG support = 0;
    if (propertySet->QuerySupport(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, &support) != 0 || (support & (KS_PROPERTY_SUPPORT_GET | KS_PROPERTY_SUPPORT_SET)) == 0)
    {
        propertySet->Release();
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    if ((m_CapsFlags & SOUND_FLAG_EAX) == 0)
    {
        // The buffer is not pre-zeroed and the Get result is ignored; whatever is there lands
        // in the m_SavedEax* fields.
        unsigned long cached[4];
        propertySet->Get(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, nullptr, 0, cached,
                         sizeof(cached), nullptr);
        m_SavedEaxEnv = cached[0];
        BitCopy(m_SavedEaxVol, cached[1]);
        BitCopy(m_SavedEaxDecay, cached[2]);
        BitCopy(m_SavedEaxDamp, cached[3]);
        m_CapsFlags |= SOUND_FLAG_EAX;
    }

    struct EaxBlob
    {
        unsigned long Env;
        float Vol;
        float Decay;
        float Damp;
    };
    EaxBlob blob;
    blob.Env = (unsigned long)m_EaxEnv;
    blob.Vol = m_EaxVol;
    blob.Decay = m_EaxDecay;
    blob.Damp = m_EaxDamp;
    propertySet->Set(DS_PROP_SET_EAX20_BUFFER, EAX_REVERB_ALL_PROPERTIES, nullptr, 0, &blob, sizeof(blob));
    // The property set is released as on the failure paths.
    propertySet->Release();
    wrapper.ReleaseBuffer();
    return GR_OK;
}

// Retail: 0x06ee2350
Genresult DACOM_API CSoundManager::GetEaxPreview(unsigned int* env, float* vol, float* decay,
                                                float* damp)
{
    *env = (unsigned int)m_EaxEnv;
    BitCopy(*vol, m_EaxVol);
    BitCopy(*decay, m_EaxDecay);
    BitCopy(*damp, m_EaxDamp);
    return BitCast<Genresult>(*damp);
}

// Retail: 0x06ee2940
Genresult DACOM_API CSoundManager::EaxGetPrimary(GUID const* set, unsigned long prop, void* buf,
                                                unsigned long cb, unsigned long* pcb)
{
    // A 22050/16/2 probe buffer is created, but the property set is queried on the primary
    // buffer (m_Primary). The Get result is ignored.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_GET) != 0)
            {
                propertySet->Get(*set, prop, nullptr, 0, buf, cb, pcb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}

// Retail: 0x06ee2af0
Genresult DACOM_API CSoundManager::EaxSetPrimary(GUID const* set, unsigned long prop, void* data,
                                                unsigned long cb)
{
    // As EaxGetPrimary.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    FillProbeFormat(&format);

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
            {
                propertySet->Set(*set, prop, nullptr, 0, data, cb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}
