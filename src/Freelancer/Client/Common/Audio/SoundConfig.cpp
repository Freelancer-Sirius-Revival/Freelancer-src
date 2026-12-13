// Loader for audio\SoundCFG.ini and the state it sets: music fade time, the ducking values and
// the dialogue pan range, plus the audio mode and the master audio fade.
//
// The defaults are the original's start values; keys the ini omits keep them. The
// declarations are in SoundConfig.h.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "SoundConfig.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "SoundManager/SoundManager.h"

#include <math.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // The original's start values; keys missing from audio\SoundCFG.ini keep them.
    float s_MusicFadeTime = 3.f;
    float s_CrossFadeSilence = -96.f;
    float s_DuckingRTCDownBy = -10.f;
    float s_DuckingRTCDownTime = 0.25f;
    float s_DuckingRTCUpTime = 1.f;
    float s_DuckingSpaceDownBy = -6.f;
    float s_DuckingSpaceDownTime = 0.2f;
    float s_DuckingSpaceUpTime = 0.75f;
    float s_DuckingCommDownBy = -6.f;
    float s_DuckingCommDownTime = 0.25f;
    float s_DuckingCommUpTime = 0.25f;
    float s_DialoguePanRange = 90.f;
    float s_DialoguePanFactor = 20.f;
    float s_CockpitAttenuation = 0.f;
    int s_AudioMode = 0;

    // The Gf audio fade: current value, last reported value, target, rate per second, dirty.
    struct AudioFade
    {
        float Current;
        float Last;
        float Target;
        float Rate;
        unsigned char Dirty;
    };

    AudioFade s_AudioFade = {0.f, 0.f, 0.f, 0.f, 0};

} // namespace

// Retail: 0x00427a70
void LoadClientSoundCfgINI(char const* fullPath)
{
    // The path itself is not tested. Only the "CFG" header is read;
    // `[reverb]` blocks in the same file are not.
    INIReader reader;
    if (!reader.Open(fullPath, false) || !reader.ReadHeader())
    {
        return;
    }

    do
    {
        if (!reader.IsHeader("CFG"))
            continue;
        while (reader.ReadValue())
        {
            if (reader.IsValue("COCKPIT_ATTENUATION"))
                s_CockpitAttenuation = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_down_by"))
                s_DuckingRTCDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_down_time"))
                s_DuckingRTCDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_up_time"))
                s_DuckingRTCUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_down_by"))
                s_DuckingSpaceDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_down_time"))
                s_DuckingSpaceDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_up_time"))
                s_DuckingSpaceUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_down_by"))
                s_DuckingCommDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_down_time"))
                s_DuckingCommDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_up_time"))
                s_DuckingCommUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("music_fade_time"))
                s_MusicFadeTime = reader.GetValueFloat(0);
            else if (reader.IsValue("cross_fade_silence"))
                s_CrossFadeSilence = reader.GetValueFloat(0);
            else if (reader.IsValue("spaceflight_dialogue_pan_range"))
                s_DialoguePanRange = reader.GetValueFloat(0);
            else if (reader.IsValue("spaceflight_dialogue_pan_factor"))
                s_DialoguePanFactor = reader.GetValueFloat(0);
            else if (reader.IsValue("ear_doppler_factor"))
            {
                // The null test comes before the value is read, as in the original.
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetDopplerFactor(reader.GetValueFloat(0));
            }
            else if (reader.IsValue("ear_rolloff_factor"))
            {
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetRolloffFactor(reader.GetValueFloat(0));
            }
        }
    } while (reader.ReadHeader());
}

// Retail: 0x00428030
void SetClientAudioMode(int mode)
{
    s_AudioMode = mode;
}

int GetClientAudioMode()
{
    return s_AudioMode;
}

// Only RTC mode selects its own ducking values. HUD uses the spaceflight pair.
// Retail: 0x00428be0
void GetClientDuckingConfig(float* outDownBy, float* outDownTime, float* outMusicFadeTime)
{
    float const downBy = s_AudioMode == CLIENT_AUDIO_MODE_RTC ? s_DuckingRTCDownBy : s_DuckingSpaceDownBy;
    float const downTime = s_AudioMode == CLIENT_AUDIO_MODE_RTC ? s_DuckingRTCDownTime : s_DuckingSpaceDownTime;
    if (outDownBy != nullptr)
        *outDownBy = downBy;
    if (outDownTime != nullptr)
        *outDownTime = downTime;
    if (outMusicFadeTime != nullptr)
        *outMusicFadeTime = s_MusicFadeTime;
}

float GetClientMusicFadeTime()
{
    return s_MusicFadeTime;
}

float GetClientCrossFadeSilence()
{
    return s_CrossFadeSilence;
}

float GetClientCockpitAttenuation()
{
    return s_CockpitAttenuation;
}

float GetClientSpaceflightDuckDownBy()
{
    return s_DuckingSpaceDownBy;
}

float GetClientSpaceflightDuckDownTime()
{
    return s_DuckingSpaceDownTime;
}

float GetClientSpaceflightDuckUpTime()
{
    return s_DuckingSpaceUpTime;
}

float GetClientCommDuckDownBy()
{
    return s_DuckingCommDownBy;
}

float GetClientCommDuckDownTime()
{
    return s_DuckingCommDownTime;
}

float GetClientCommDuckUpTime()
{
    return s_DuckingCommUpTime;
}

float GetClientDialoguePanRange()
{
    return s_DialoguePanRange;
}

float GetClientDialoguePanFactor()
{
    return s_DialoguePanFactor;
}

// Retail: 0x004569b0
void SnapClientAudioFade(float value)
{
    // Last is deliberately left alone, as in the original.
    s_AudioFade.Current = value;
    s_AudioFade.Target = value;
    s_AudioFade.Rate = 0.f;
    s_AudioFade.Dirty = 1;
}

// Retail: 0x004569d0
void SetClientAudioFade(float target, float seconds)
{
    // A negative seconds takes the ducking down_time; NaN keeps seconds.
    if (seconds < 0.f)
        GetClientDuckingConfig(nullptr, &seconds, nullptr);

    s_AudioFade.Target = target;
    // At or below 0, or unordered, the rate is 1e6; otherwise computed on the x87 and stored
    // as a float once.
    if (!(seconds > 0.f))
        s_AudioFade.Rate = 1000000.f;
    else
        s_AudioFade.Rate = (float)(
            fabs((double)target - (double)s_AudioFade.Current) /
            (double)seconds);
}

void SetClientAudioFadeTargetRate(float target, float rate)
{
    s_AudioFade.Target = target;
    s_AudioFade.Rate = rate;
}

// Report a snap once even if the value in dB stayed the same.
// Retail: 0x00456a40
bool TickClientAudioFade(float deltaSeconds)
{
    // Unordered compares go on. The original compares the extended step with Target -- the
    // same outcome as comparing the stored float, since Target is a float itself.
    if (s_AudioFade.Current != s_AudioFade.Target && s_AudioFade.Rate != 0.f)
    {
        if (s_AudioFade.Target < s_AudioFade.Current)
        {
            s_AudioFade.Current = (float)(
                (double)s_AudioFade.Current -
                (double)deltaSeconds * (double)s_AudioFade.Rate);
            if (s_AudioFade.Current < s_AudioFade.Target)
                s_AudioFade.Current = s_AudioFade.Target;
        }
        else if (s_AudioFade.Target > s_AudioFade.Current)
        {
            s_AudioFade.Current = (float)(
                (double)deltaSeconds * (double)s_AudioFade.Rate +
                (double)s_AudioFade.Current);
            if (s_AudioFade.Target < s_AudioFade.Current)
                s_AudioFade.Current = s_AudioFade.Target;
        }
    }

    bool const changed = s_AudioFade.Current != s_AudioFade.Last;
    unsigned char const wasDirty = s_AudioFade.Dirty;
    s_AudioFade.Last = s_AudioFade.Current;
    s_AudioFade.Dirty = 0;
    return changed || wasDirty != 0;
}

float GetClientAudioFade()
{
    return s_AudioFade.Current;
}
