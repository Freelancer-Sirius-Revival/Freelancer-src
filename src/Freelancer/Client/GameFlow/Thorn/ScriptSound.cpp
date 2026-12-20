// CThornSound, CThornPlayerEngineSound and CThornSoundReference: the objects SOUND entities are
// bound to (voice lines, room music and ambience, the player ship's engine sound). The classes
// are declared in ScriptSound.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptSound.cpp.

#include "ScriptSound.h"
#include "Decomp/BitCast.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "GameFlow/CharacterObject.h"
#include "GameFlow/ObjectShip.h"
#include "Script.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/Audio/ISound.h"
#include "Common/Audio/SoundConfig.h"
#include "SoundManager/SoundManager.h"
#include "Common/Audio/Voice.h"


#include <cstdint>
#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    // A script pan unit in the pan units of the sound source, which clamps its pan to
    // [-10000, 10000].
    constexpr double SOURCE_PAN_PER_SCRIPT_PAN = 100.0;

    // The bits of a rand() value: RAND_MAX is 2^RAND_VALUE_BITS - 1.
    constexpr int RAND_VALUE_BITS = 15;
    static_assert(RAND_MAX == (1 << RAND_VALUE_BITS) - 1, "rand() range");
} // namespace

// ---------------------------------------------------------------------------------------
// CThornSound
// ---------------------------------------------------------------------------------------

// Retail: 0x00456d80
CThornSound::CThornSound(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_Template(nullptr),
      m_Speaker(nullptr),
      m_Voice(0),
      m_Spatial(0),
      m_Ambient(0),
      m_Music(0),
      m_HoldScript(0),
      m_Arch(nullptr),
      m_Handle(nullptr),
      m_UseScriptFade(0),
      m_Attenuation(0.0f),
      m_Pan(0.0f),
      m_MinDistance(1e9f),
      m_MaxDistance(1e9f),
      m_ConeInsideAngle(360),
      m_ConeOutsideAngle(360),
      m_ConeOutsideAttenuation(0.0f),
      m_ReverbMix(0.0f)
{
    m_Local.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.Orient);
}

// A background sound only releases the source it borrowed.
// Retail: 0x00456ee0
CThornSound::~CThornSound()
{
    MallocStrfree(&m_Template);
    MallocStrfree(&m_Speaker);
    if (m_Music == 0 && m_Ambient == 0)
    {
        GetOwner()->RemoveSoundEvent(m_Handle);
        if (m_Handle != nullptr)
        {
            m_Handle->Stop();
            m_Handle->Release();
            m_Handle = nullptr;
        }
    }
    if ((m_Music != 0 || m_Ambient != 0) && m_Handle != nullptr)
    {
        m_Handle->Release();
        m_Handle = nullptr;
    }
}

// The archetype is not acquired here.
// Retail: 0x00456ff0
void CThornSound::BindTemplate(char const* templateName, unsigned char voice)
{
    MallocStrcpy(&m_Template, templateName);
    m_Voice = voice;
    if (_stricmp(templateName, "BackgroundAmbient") == 0)
    {
        m_Ambient = 1;
        BindClientBackgroundAmbient(&m_Handle);
        return;
    }
    if (_stricmp(templateName, "BackgroundMusic") == 0)
    {
        m_Music = 1;
        BindClientBackgroundMusic(&m_Handle);
        return;
    }
    if (m_Voice == 0 && m_Template != nullptr && m_Template[0] != '\0')
    {
        IDString templateID;
        templateID.ID = CreateID(m_Template);
        m_Arch = LookupClientSoundArch(&templateID);
    }
}

// Retail: 0x004572b0
void CThornSound::SetSpeaker(char const* speaker)
{
    if (speaker != nullptr)
        MallocStrcpy(&m_Speaker, speaker);
}

// Retail: 0x004572d0
void CThornSound::SetSpatial(unsigned char spatial)
{
    m_Spatial = spatial;
}

// True only once the handle reports the sound finished, not while it plays.
// Retail: 0x00457380
bool CThornSound::IsHoldingScript() const
{
    if (m_Handle == nullptr || m_HoldScript == 0)
        return false;
    return m_Handle->IsFinished() != 0;
}

// The six "$BGCS_*" context tokens go through the speaking character
// (ResolveBgcsContextToken), and a "$BGCS_Trent_<name>_<n>" template gets a random index
// 0..n-1 written over its last underscore and loses the leading "$B". A missing profile or
// message is an FDUMP and m_Arch keeps its value.
//
// The receiver of ResolveBgcsContextToken is actor as it came back from the spawn table's
// FindActor (only CThornDeformable answers with one: its CCharacterObject). With no actor (no
// spawned character carries the sound's speaker name) a context token leaves the voice
// unresolved, m_Arch keeping its value.
// Retail: 0x004570a0
void CThornSound::ResolveVoice(void* voiceID, CCharacterObject* actor)
{
    if (m_Voice != 1 || m_Template == nullptr || m_Template[0] == '\0')
        return;

    CCharacterObject const* const talker = actor;
    char const* messageName = m_Template;
    if (_stricmp(m_Template, "$BGCS_Base_Name") == 0 || _stricmp(m_Template, "$BGCS_Base_Run_By") == 0 ||
        _stricmp(m_Template, "$BGCS_My_Faction_ML") == 0 ||
        _stricmp(m_Template, "$BGCS_My_Faction_FM") == 0)
    {
        if (talker == nullptr)
            return;
        messageName = talker->ResolveBgcsContextToken(m_Template);
        m_HoldScript = 0;
    }
    if (_stricmp(m_Template, "$BGCS_Faction_Rebuff_ML") == 0 ||
        _stricmp(m_Template, "$BGCS_Faction_Rebuff_FM") == 0)
    {
        if (talker == nullptr)
            return;
        messageName = talker->ResolveBgcsContextToken(m_Template);
        m_HoldScript = 1;
    }

    // The buffer is 0x100 bytes. A longer template (a modded script) leaves the voice
    // unresolved.
    char scratch[0x100];
    if (_strnicmp(m_Template, "$BGCS_Trent_", strlen("$BGCS_Trent_")) == 0)
    {
        if (strlen(m_Template) >= sizeof(scratch))
            return;
        strcpy(scratch, m_Template);
        char* const underscore = strrchr(scratch, '_');
        int const count = MsvcrtAtoi(underscore + 1);
        int const product = rand() * count;
        // product / (RAND_MAX + 1), rounded toward zero: an index from 0 to count - 1.
        int const pick = (product + ((product >> 31) & RAND_MAX)) >> RAND_VALUE_BITS;
        _ltoa(pick, underscore, 10);
        messageName = scratch + (sizeof("$B") - 1);
        m_HoldScript = 0;
    }

    unsigned int const messageID = CreateID(messageName);
    unsigned int const voice = (unsigned int)reinterpret_cast<uintptr_t>(voiceID);
    CVoiceProfile* const profile = LookupClientVoice(voice);
    if (profile == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Voice profile %u does not exist\n", __FILE__, __LINE__, voice);
        return;
    }
    CVoiceMsg* const message = profile->FindMessage(messageID);
    if (message != nullptr)
    {
        m_Arch = message;
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Voice profile %s (%x) does not support message %s",
          __FILE__, __LINE__, profile->GetName(), voice, messageName);
}

// Retail: 0x00457400
Genresult DACOM_API CThornSound::SetTransform(const Transform* transform12)
{
    m_Local.Pos = transform12->translation;
    m_Local.Orient = transform12->rotation;
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457490
Genresult DACOM_API CThornSound::GetTransform(Transform* outTransform12)
{
    outTransform12->translation = m_Local.Pos;
    outTransform12->rotation = m_Local.Orient;
    return GR_OK;
}

// A skip stops the previous sound but keeps events in the skipped interval silent.
// Retail: 0x004574d0
Genresult DACOM_API CThornSound::StartSound(void* desc, int timeMs)
{
    static_cast<ISoundControl*>(this)->StopSound(desc);
    if (GetOwner()->IsSkippingToEnd())
        return GR_OK;

    ThornSoundEventDesc const* const event = static_cast<ThornSoundEventDesc const*>(desc);
    int const offset = event->SoundStartTime - event->StartMs + timeMs;
    unsigned char const loop = (event->Flags & THORN_FLAG_SOUND_LOOP) != 0 ? 1 : 0;

    if (m_Arch != nullptr)
    {
        Archetype::ISound* const soundArch = m_Arch;
        if (soundArch->IsStreamer() != 0)
        {
            m_Handle = GetOwner()->PlayStreamedSoundEvent(event->UniqueID, offset);
        }
        else
        {
            // PlayClientSoundArch reads bit 3 of the flag byte too (into the source's flag bit
            // 1). The key is zeroed, so bit 3 is 0. Position and attenuation stay 0.
            SoundPlayKey key = {};
            unsigned char const streamer = soundArch->IsStreamer();
            key.Flags = MakeSoundKeyFlags(streamer, m_Spatial, loop);
            key.Offset = (unsigned)offset;
            PlayClientSoundArch(m_Arch, &key, &m_Handle, 0);
        }
    }
    RefreshSound();
    return GR_OK;
}

// A background sound is left alone.
// Retail: 0x004575e0
Genresult DACOM_API CThornSound::StopSound(void*)
{
    if (m_Music != 0 || m_Ambient != 0)
        return GR_OK;

    GetOwner()->RemoveSoundEvent(m_Handle);
    if (m_Handle != nullptr)
    {
        m_Handle->Stop();
        m_Handle->Release();
        m_Handle = nullptr;
    }
    return GR_OK;
}

// The ambience also snaps the Gf fade to it (SnapClientAudioFade).
// Retail: 0x004576c0
Genresult DACOM_API CThornSound::SetAttenuation(float value)
{
    m_Attenuation = value;
    if (m_Ambient != 0)
        SnapClientAudioFade(value);
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457720
Genresult DACOM_API CThornSound::SetPan(float value)
{
    m_Pan = value;
    RefreshSound();
    return GR_OK;
}

// Retail: 0x00457700
Genresult DACOM_API CThornSound::GetAttenuation(float* outAttenuation)
{
    *outAttenuation = m_Attenuation;
    return GR_OK;
}

// Retail: 0x00457740
Genresult DACOM_API CThornSound::GetPan(float* outPan)
{
    *outPan = m_Pan;
    return GR_OK;
}

// Mask bit i copies props8[i] into the i-th audio prop (m_Attenuation .. m_ReverbMix).
// Retail: 0x00457760
Genresult DACOM_API CThornSound::SetAudioProps(float const* props8, int mask)
{
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
    {
        float const value = props8[THORN_AUDIO_SLOT_ATTENUATION];
        m_Attenuation = value;
        if (m_Ambient != 0)
            SnapClientAudioFade(value);
    }
    if ((mask & THORN_AUDIO_BIT_PAN) != 0)
        BitCopy(m_Pan, props8[THORN_AUDIO_SLOT_PAN]);
    if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
        BitCopy(m_MinDistance, props8[THORN_AUDIO_SLOT_DMIN]);
    if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
        BitCopy(m_MaxDistance, props8[THORN_AUDIO_SLOT_DMAX]);
    if ((mask & THORN_AUDIO_BIT_AIN) != 0)
        BitCopy(m_ConeInsideAngle, props8[THORN_AUDIO_SLOT_AIN]);
    if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
        BitCopy(m_ConeOutsideAngle, props8[THORN_AUDIO_SLOT_AOUT]);
    if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
        BitCopy(m_ConeOutsideAttenuation, props8[THORN_AUDIO_SLOT_ATOUT]);
    if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
        BitCopy(m_ReverbMix, props8[THORN_AUDIO_SLOT_RMIX]);
    RefreshSound();
    return GR_OK;
}

// Copy only the requested fields. The cone angles occupy integer slots in the float buffer.
// Retail: 0x00457810
Genresult DACOM_API CThornSound::GetAudioProps(float* props8, int mask)
{
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_ATTENUATION], m_Attenuation);
    if ((mask & THORN_AUDIO_BIT_PAN) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_PAN], m_Pan);
    if ((mask & THORN_AUDIO_BIT_DMIN) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_DMIN], m_MinDistance);
    if ((mask & THORN_AUDIO_BIT_DMAX) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_DMAX], m_MaxDistance);
    if ((mask & THORN_AUDIO_BIT_AIN) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_AIN], m_ConeInsideAngle);
    if ((mask & THORN_AUDIO_BIT_AOUT) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_AOUT], m_ConeOutsideAngle);
    if ((mask & THORN_AUDIO_BIT_ATOUT) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_ATOUT], m_ConeOutsideAttenuation);
    if ((mask & THORN_AUDIO_BIT_RMIX) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_RMIX], m_ReverbMix);
    return GR_OK;
}

// Retail: 0x004573b0
Genresult DACOM_API CThornSound::SetPosition(const Vector* position)
{
    m_Local.Pos = *position;
    RefreshSound();
    return GR_OK;
}

// No RefreshSound here.
// Retail: 0x004573e0
Genresult DACOM_API CThornSound::SetOrientation(const Matrix* orient9)
{
    m_Local.Orient = *orient9;
    return GR_OK;
}

// Retail: 0x00457440
Genresult DACOM_API CThornSound::GetPosition(Vector* outPosition)
{
    *outPosition = m_Local.Pos;
    return GR_OK;
}

// Retail: 0x00457470
Genresult DACOM_API CThornSound::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Local.Orient;
    return GR_OK;
}

// ResolveVoice runs even on a miss, with the two outs still null.
// Retail: 0x004572e0
void CThornSound::SetSpawnTable(CThornComponent** table, int count)
{
    if (m_Voice != 1)
        return;
    void* voiceID = nullptr;
    CCharacterObject* actor = nullptr;
    bool found = false;
    for (int index = 0; index < count; ++index)
    {
        CThornComponent* const entity = table[index];
        if (entity != nullptr && entity->FindActor(m_Speaker, &voiceID, &actor))
        {
            found = true;
            break;
        }
    }
    if (!found)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Speaker name %s for sound %s in script %s does not match any "
              "entity names, sound cannot play",
              __FILE__, __LINE__, m_Speaker, m_Template, GetOwner()->GetScriptFile());
    }
    ResolveVoice(voiceID, actor);
}

// Retail: 0x00450870
InstanceIndex CThornSound::GetEngineInstance()
{
    return INVALID_INSTANCE_INDEX;
}

// The script fade applies only to opted-in foreground sounds. Pan is scaled by
// SOURCE_PAN_PER_SCRIPT_PAN in double.
// Retail: 0x00457630
void CThornSound::RefreshSound()
{
    float fade = GetClientAudioFade();
    if (m_Music != 0 || m_Ambient != 0 || m_UseScriptFade == 0)
        fade = 0.0f;
    if (m_Handle == nullptr)
        return;
    m_Handle->SetAttenuation(fade + m_Attenuation);
    m_Handle->SetPan((float)((double)m_Pan * SOURCE_PAN_PER_SCRIPT_PAN));
    m_Handle->SetPosition(&m_Local.Pos);
}

// Retail: 0x00456ea0
bool CThornSound::IsBackgroundSound()
{
    return m_Music != 0 || m_Ambient != 0;
}

// ---------------------------------------------------------------------------------------
// CThornPlayerEngineSound
// ---------------------------------------------------------------------------------------

// Retail: 0x004578a0
CThornPlayerEngineSound::CThornPlayerEngineSound(Csys const& scriptFrame, GFScript* owner,
                                                 ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_Attenuation(0.0f)
{
}

// Retail: 0x004579a0
Genresult DACOM_API CThornPlayerEngineSound::StartSound(void*, int)
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StartEngineSound();
    return GR_OK;
}

// Retail: 0x004579c0
Genresult DACOM_API CThornPlayerEngineSound::StopSound(void*)
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineSound();
    return GR_OK;
}

// Retail: 0x004579e0
Genresult DACOM_API CThornPlayerEngineSound::SetAttenuation(float value)
{
    m_Attenuation = value;
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSoundAttenuation(value);
    return GR_OK;
}

// Retail: 0x00457a10
Genresult DACOM_API CThornPlayerEngineSound::GetAttenuation(float* outAttenuation)
{
    *outAttenuation = m_Attenuation;
    return GR_OK;
}

// The ship accepts only attenuation from the audio block.
// Retail: 0x00457a30
Genresult DACOM_API CThornPlayerEngineSound::SetAudioProps(float const* props8, int mask)
{
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) == 0)
        return GR_OK;
    BitCopy(m_Attenuation, props8[THORN_AUDIO_SLOT_ATTENUATION]);
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSoundAttenuation(m_Attenuation);
    return GR_OK;
}

// The ship accepts only attenuation from the audio block.
// Retail: 0x00457a60
Genresult DACOM_API CThornPlayerEngineSound::GetAudioProps(float* props8, int mask)
{
    if ((mask & THORN_AUDIO_BIT_ATTENUATION) != 0)
        BitCopy(props8[THORN_AUDIO_SLOT_ATTENUATION], m_Attenuation);
    return GR_OK;
}

// Retail: 0x00457980
void CThornPlayerEngineSound::Stop()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineSound();
}

// Retail: 0x00450870
InstanceIndex CThornPlayerEngineSound::GetEngineInstance()
{
    return INVALID_INSTANCE_INDEX;
}

// ---------------------------------------------------------------------------------------
// CThornSoundReference
// ---------------------------------------------------------------------------------------

// Retail: 0x00457a80
CThornSoundReference::CThornSoundReference(Csys const& scriptFrame, GFScript* owner,
                                           ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, owner, desc)
{
    SetTarget(g_GFScriptManager.FindCreatedEntity(THORN_ENTITY_SOUND, desc->Name));
    if (GetTarget() == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid sound reference to name %s",
              __FILE__, __LINE__, desc->Name);
    }
}

// Retail: 0x00457b70
CThornSoundReference::~CThornSoundReference()
{
    SetTarget(nullptr);
}

// A reference never starts its target.
// Retail: 0x00457c40
Genresult DACOM_API CThornSoundReference::StartSound(void*, int)
{
    return GR_OK;
}

// References leave playback under the control of the original sound entity.
// Retail: 0x00451370
Genresult DACOM_API CThornSoundReference::StopSound(void*)
{
    return GR_OK;
}

// Audio properties pass through to the original sound when it exists.
// Retail: 0x00457c50
Genresult DACOM_API CThornSoundReference::SetAttenuation(float value)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->SetAttenuation(value);
}

// The target's SetPan, or -1.
// Retail: 0x00457ca0
Genresult DACOM_API CThornSoundReference::SetPan(float value)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->SetPan(value);
}

// The target's GetAttenuation, or -1.
// Retail: 0x00457c80
Genresult DACOM_API CThornSoundReference::GetAttenuation(float* outAttenuation)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->GetAttenuation(outAttenuation);
}

// The target's GetPan, or -1.
// Retail: 0x00457cd0
Genresult DACOM_API CThornSoundReference::GetPan(float* outPan)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->GetPan(outPan);
}

// The target's SetAudioProps, or -1.
// Retail: 0x00457cf0
Genresult DACOM_API CThornSoundReference::SetAudioProps(float const* props8, int mask)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->SetAudioProps(props8, mask);
}

// The target's GetAudioProps, or -1.
// Retail: 0x00457d10
Genresult DACOM_API CThornSoundReference::GetAudioProps(float* props8, int mask)
{
    if (GetTarget() == nullptr)
        return THORN_REFERENCE_MISSING;
    return static_cast<ISoundControl*>(GetTarget())->GetAudioProps(props8, mask);
}
