// The mixer of the client's sounds: volume options, ducking, fades, the background music and
// ambience, the listener, and the choice of the loudest sources.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "ClientSoundArch.h"
#include "ClientSoundSource.h"
#include "SoundConfig.h"

#include "Common/FLIDMaker.h"
#include "Core/GameOptions.h"
#include "Core/PerfOptions.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Decomp/Vc6Sort.h"
#include "EngBase/EngBase.h"
#include "Render/ICamera.h"

#include <algorithm>
#include <math.h>
#include <vector>
#include <windows.h>

namespace
{
    CStreamedSource* s_BackgroundMusic = nullptr;
    CStreamedSource* s_BackgroundAmbient = nullptr;

    // Its velocity is the listener's velocity.
    ICamera* s_SoundListenerObject = nullptr;

    // The volume options per category, in dB.
    float s_AudioVoiceDB = 0.f;
    float s_AudioInterfaceDB = 0.f;
    float s_AudioSfxDB = 0.f;
    float s_AudioAmbientDB = 0.f;
    float s_AudioMusicDB = 0.f;

    float s_DuckTargetDB = 0.f;
    float s_DuckCurrentDB = 0.f;
    int s_DuckRefCount = 0;
    float s_DuckTimer = NO_FADE_TIME;
    Vector s_MixerListener = {0.f, 0.f, 0.f};

    const unsigned MIXER_MAX_ENTRIES = 0x80;
    const float AUDIO_MODE_MUTE_DB = -1e10f;
    // exp(dB * DB_TO_LN_POWER) is the power ratio: ln(10) / 10.
    const float DB_TO_LN_POWER = 0.23025851f;
    // 10^-9.6.
    const float SILENCE_POWER_RATIO = 2.5118898627773945e-10f;
    // Above this, a target or rate means the configured ducking value.
    const float DUCKING_CONFIG_THRESHOLD = 100000000.0f;
    const unsigned MIN_MIXER_VOICES = 8;

    // About 2^-9.6; LinearToOptionDB gives SILENCE_DB there.
    const float SILENCE_LINEAR_RATIO = 0.0012886f;

    // The volume change for the audio mode: in space the cockpit's sounds are silent, in HUD mode
    // the others are quieter.
    // Retail: 0x00429950
    float SourceModeDB(CSoundSource const* source, int mode)
    {
        if (mode == CLIENT_AUDIO_MODE_HUD && !source->Cockpit)
            return GetClientCockpitAttenuation();
        if (mode == CLIENT_AUDIO_MODE_SPACE && source->Cockpit)
            return AUDIO_MODE_MUTE_DB;
        return 0.f;
    }
} // namespace

// The options, the ducking and the audio mode. Interface sounds and SOUND_SOURCE_VOICE are not
// ducked; interface sounds are silent in space.
float SourceCategoryDB(CSoundSource const* source)
{
    int const mode = GetClientAudioMode();
    float base = 0.0f;
    float modeDB = 0.0f;
    bool duck = false;
    switch (source->Type)
    {
    case SOUND_SOURCE_SFX:
        base = s_AudioSfxDB;
        modeDB = SourceModeDB(source, mode);
        duck = true;
        break;
    case SOUND_SOURCE_INTERFACE:
        if (mode == CLIENT_AUDIO_MODE_SPACE)
            modeDB = AUDIO_MODE_MUTE_DB;
        else
            base = s_AudioInterfaceDB;
        break;
    case SOUND_SOURCE_VOICE:
        base = s_AudioVoiceDB;
        break;
    case SOUND_SOURCE_MUSIC:
        base = s_AudioMusicDB;
        duck = true;
        break;
    case SOUND_SOURCE_AMBIENT:
        base = s_AudioAmbientDB;
        modeDB = SourceModeDB(source, mode);
        duck = true;
        break;
    case SOUND_SOURCE_VOICE_DUCKED:
        base = s_AudioVoiceDB;
        duck = true;
        break;
    default:
        break;
    }
    if (duck)
        base += s_DuckCurrentDB;
    return base + modeDB;
}

bool IsBackgroundMusicSource(CStreamedSource const* source)
{
    return source == s_BackgroundMusic;
}

namespace
{
    // The caller owns the reference.
    bool BindSource(CStreamedSource* source, ISoundSource** outSource)
    {
        if (source == nullptr)
            return false;
        *outSource = source;
        source->AddRef();
        return true;
    }

    // The sound that is already in the slot keeps playing; another one fades out while the new one
    // fades in. A negative fade means music_fade_time.
    bool WriteBackgroundSource(CStreamedSource** slot, unsigned nicknameID,
                               unsigned flags, float fade, SoundSourceType sourceType)
    {
        IDString id;
        id.ID = nicknameID;

        float const silenceFloat = GetClientCrossFadeSilence();
        float fadeTime = GetClientMusicFadeTime();
        if (fade >= 0.f)
            fadeTime = fade;

        if (*slot != nullptr)
        {
            if (!id.IsEmpty())
            {
                Archetype::ISound const* const current = LookupClientSoundArch(&id);
                if ((*slot)->GetArch() == current)
                    return true;
            }
            (*slot)->BeginFadeOut(silenceFloat, fadeTime);
            (*slot)->Release();
            *slot = nullptr;
        }
        if (id.IsEmpty())
            return false;

        SoundPlayKey playKey = {};
        playKey.Flags = SOUND_KEY_STREAMER | (flags & SOUND_KEY_LOOP);
        playKey.AttenuationDB = silenceFloat;

        ISoundSource* handle = nullptr;
        Archetype::ISound* const arch = LookupClientSoundArch(&id);
        if (!PlayClientSoundArch(arch, &playKey, &handle, false))
            return false;
        CStreamedSource* const source =
            static_cast<CStreamedSource*>(handle);
        *slot = source;
        source->Type = sourceType;
        source->SetFade(0.f, fadeTime);
        return true;
    }

    void StopBackgroundSource(CStreamedSource*& source)
    {
        if (source == nullptr)
            return;
        source->Stop();
        source->Release();
        source = nullptr;
    }

    // Values above DUCKING_CONFIG_THRESHOLD mean the ducking level and time of the audio mode.
    void FadeBackgroundSource(CStreamedSource* source, float targetDB, float rate)
    {
        if (source == nullptr)
            return;
        float downBy = 0.f;
        float downTime = 0.f;
        GetClientDuckingConfig(&downBy, &downTime, nullptr);
        float target = targetDB;
        if (targetDB > DUCKING_CONFIG_THRESHOLD)
            target = downBy;
        if (rate > DUCKING_CONFIG_THRESHOLD)
        {
            source->SetFadeTime(downTime);
            source->SetFadeTargetDB(target);
            return;
        }
        float current = 0.f;
        source->GetAttenuation(&current);
        source->SetFade(target, fabsf((target - current) / rate));
    }

    void UpdateDuckingFade(float deltaSeconds)
    {
        ClientSoundFadeDB(s_DuckCurrentDB, s_DuckTargetDB, deltaSeconds, &s_DuckTimer, &s_DuckCurrentDB);
    }

    // Without a camera the listener stays where it is. The velocity comes from
    // s_SoundListenerObject.
    void UpdateMixerListener(ICamera const* camera)
    {
        ISoundManager* const sound = DALib::g_Sound;
        if (camera != nullptr)
            s_MixerListener = *camera->GetPosition();
        if (sound == nullptr)
            return;
        if (camera == nullptr)
        {
            sound->GetListenerPosition(&s_MixerListener);
            return;
        }
        sound->SetOrientationFromMatrix(camera->GetOrientation());
        sound->SetListenerPosition(&s_MixerListener);
        if (s_SoundListenerObject != nullptr)
        {
            Vector velocity = {};
            s_SoundListenerObject->GetVelocity(&velocity);
            sound->SetListenerVelocity(&velocity);
        }
    }

    // max_submitted_sounds, between MIN_MIXER_VOICES and MIXER_MAX_ENTRIES.
    unsigned MixerVoiceBudget()
    {
        if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 0)
            return MIXER_MAX_ENTRIES;
        return std::clamp((unsigned)GetMaxSubmittedSounds(), MIN_MIXER_VOICES, MIXER_MAX_ENTRIES);
    }

    // The highest score first.
    struct MixerRanksBefore
    {
        // Retail: 0x0042a970
        bool operator()(CSoundSource const* a, CSoundSource const* b) const
        {
            return a != nullptr && b != nullptr && b->GetMixerScale() < a->GetMixerScale();
        }
    };

    // The newest sources first. A source that is not heard or comes after MIXER_MAX_ENTRIES others
    // starts silently.
    std::vector<CSoundSource*> UpdateAudibleSources(float deltaSeconds)
    {
        std::vector<CSoundSource*> audible;
        for (std::list<CSoundSource*>::reverse_iterator it = PlayingSoundSources().rbegin();
             it != PlayingSoundSources().rend(); ++it)
        {
            CSoundSource* const source = *it;
            if (source->IsPaused())
                continue;
            if (!source->Update(&s_MixerListener, deltaSeconds))
                continue;
            if (!source->UsesSoundManager)
                continue;
            if (source->GetMixerScale() != MIXER_NO_SCORE && audible.size() < MIXER_MAX_ENTRIES)
                audible.push_back(source);
            else
                source->MarkStarted();
        }
        return audible;
    }

    // Give the sources with the highest scores to ISoundManager.
    void SubmitSources(std::vector<CSoundSource*>& sources, unsigned maxVoices)
    {
        if (DALib::g_Sound == nullptr)
            return;
        Vc6Sort::Sort(sources.data(), sources.data() + sources.size(), MixerRanksBefore());
        if (sources.size() > maxVoices)
            sources.resize(maxVoices);
        for (CSoundSource* const source : sources)
            source->MarkStarted();
        DALib::g_Sound->ReplaceAttachedList(reinterpret_cast<void**>(sources.data()),
                                            (unsigned long)sources.size());
        DALib::g_Sound->MixerTick(nullptr);
    }

    float LinearToOptionDB(float linear)
    {
        if (linear <= SILENCE_LINEAR_RATIO)
            return SILENCE_DB;
        return 10.0f * log2f(linear);
    }
} // namespace

// Retail: 0x00428ba0
bool BindClientBackgroundMusic(ISoundSource** outSource)
{
    return BindSource(s_BackgroundMusic, outSource);
}

bool IsClientBackgroundMusicPlaying()
{
    return s_BackgroundMusic != nullptr && s_BackgroundMusic->HasStream() &&
           !s_BackgroundMusic->IsPaused();
}

// Retail: 0x00428bc0
bool BindClientBackgroundAmbient(ISoundSource** outSource)
{
    return BindSource(s_BackgroundAmbient, outSource);
}

// Retail: 0x004288e0
bool SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundMusic, nicknameID, flags, fade, SOUND_SOURCE_MUSIC);
}

// Retail: 0x00428a40
bool SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&s_BackgroundAmbient, nicknameID, flags, fade, SOUND_SOURCE_AMBIENT);
}

// Retail: 0x00428c50
void FadeClientBackgroundMusic(float targetDB, float rate)
{
    FadeBackgroundSource(s_BackgroundMusic, targetDB, rate);
}

// Retail: 0x00428d00
void FadeClientBackgroundAmbient(float targetDB, float rate)
{
    FadeBackgroundSource(s_BackgroundAmbient, targetDB, rate);
}

// Retail: 0x00428db0
void PushClientSoundDucking()
{
    // Always the values for space, whatever the audio mode.
    if (s_DuckRefCount == 0)
    {
        s_DuckTimer = GetClientSpaceflightDuckDownTime();
        s_DuckTargetDB = GetClientSpaceflightDuckDownBy();
    }
    ++s_DuckRefCount;
}

// Retail: 0x00428de0
void PopClientSoundDucking()
{
    --s_DuckRefCount;
    if (s_DuckRefCount == 0)
    {
        s_DuckTargetDB = 0.f;
        s_DuckTimer = GetClientSpaceflightDuckUpTime();
    }
}

// Retail: 0x00428430
void StopAllClientSoundsExceptArch(Archetype::ISound const* keepArch)
{
    StopBackgroundSource(s_BackgroundMusic);
    StopBackgroundSource(s_BackgroundAmbient);
    StopSourcesIf([keepArch](CSoundSource const* source) { return source->GetArch() != keepArch; });
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->MixerTick(nullptr);
    s_DuckTargetDB = 0.f;
    s_DuckCurrentDB = 0.f;
    s_DuckRefCount = 0;
    s_DuckTimer = NO_FADE_TIME;
}

// Retail: 0x004284f0
void StopAllClientSounds()
{
    StopAllClientSoundsExceptArch(nullptr);
    CheckAllSoundSourcesFreed();
}

// Retail: 0x0040f130
ICamera* GetClientSoundListenerObject()
{
    return s_SoundListenerObject;
}

// Retail: 0x0040f140
void SetClientSoundListenerObject(ICamera* cameraOrNull)
{
    s_SoundListenerObject = cameraOrNull;
}

// Retail: 0x00428040
void TickClientSoundMixer(ICamera const* camera, float deltaSeconds)
{
    UpdateDuckingFade(deltaSeconds);
    UpdateMixerListener(camera);
    std::vector<CSoundSource*> audible = UpdateAudibleSources(deltaSeconds);
    SubmitSources(audible, MixerVoiceBudget());
    StopSourcesIf([](CSoundSource* source) { return !source->IsPaused() && source->IsFinished(); });
}

// Retail: 0x00428e00
void SetClientAudioMusicVolume(float linear)
{
    s_AudioMusicDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e30
void SetClientAudioAmbientVolume(float linear)
{
    s_AudioAmbientDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e60
void SetClientAudioSfxVolume(float linear)
{
    s_AudioSfxDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e90
void SetClientAudioInterfaceVolume(float linear)
{
    s_AudioInterfaceDB = LinearToOptionDB(linear);
}

// Retail: 0x00428ec0
void SetClientAudioVoiceVolume(float linear)
{
    s_AudioVoiceDB = LinearToOptionDB(linear);
}

// The power changes linearly. A negative *remaining means no fade.
// Retail: 0x00427940
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB)
{
    if (*remaining < 0.0f)
        return false;

    *remaining -= dt;
    // Also when the time is NaN, from a fade of 0 dB at the rate 0 (FadeBackgroundSource).
    if (!(*remaining > 0.0f))
    {
        *remaining = NO_FADE_TIME;
        *outDB = toDB;
        return true;
    }

    // Double, because the powers of the two ends can be nine orders of magnitude apart.
    double const from = exp(fromDB * DB_TO_LN_POWER);
    double const to = exp(toDB * DB_TO_LN_POWER);
    double const power = from + (to - from) * (dt / (*remaining + dt));
    *outDB = power > SILENCE_POWER_RATIO ? (float)(10.0 * log10(power)) : SILENCE_DB;
    return true;
}
