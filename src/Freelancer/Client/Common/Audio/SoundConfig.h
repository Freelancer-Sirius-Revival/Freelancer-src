// Client audio settings: audio\SoundCFG.ini [CFG], the audio mode and the fade of the script
// sounds.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp and the Gf script-sound helpers.

#pragma once

// Keys that the file omits keep their defaults.
void LoadClientSoundCfgINI(const char* fullPath);

enum ClientAudioMode : int
{
    CLIENT_AUDIO_MODE_SPACE = 1,
    CLIENT_AUDIO_MODE_HUD = 2,
    CLIENT_AUDIO_MODE_RTC = 3,   // everywhere but in space
};

void SetClientAudioMode(int mode);
int GetClientAudioMode();

// The ducking level, its time and music_fade_time for the audio mode. Null pointers are skipped.
void GetClientDuckingConfig(float* outDownBy, float* outDownTime, float* outMusicFadeTime);

// The default time of a music change, and the level the old music fades to.
float GetClientMusicFadeTime();
float GetClientCrossFadeSilence();
// `COCKPIT_ATTENUATION`: the level of outside sounds in HUD mode.
float GetClientCockpitAttenuation();
// `ducking_spaceflight_*`, whatever the audio mode.
float GetClientSpaceflightDuckDownBy();
float GetClientSpaceflightDuckDownTime();
float GetClientSpaceflightDuckUpTime();
// `ducking_comm_*`
float GetClientCommDuckDownBy();
float GetClientCommDuckDownTime();
float GetClientCommDuckUpTime();
// `spaceflight_dialogue_pan_*`
float GetClientDialoguePanRange();
float GetClientDialoguePanFactor();

// Levels in dB.
const float SILENCE_DB = -96.f;
const float FULL_VOLUME_DB = 0.f;

// dB per second, for a change at once.
const float INSTANT_FADE_RATE = 1000000.f;

// Set the level of the script sounds at once, in dB.
void SnapClientAudioFade(float value);
// Negative seconds mean the ducking time of the audio mode.
void SetClientAudioFade(float target, float seconds);
// True when the caller must set the volume of the script sounds again.
bool TickClientAudioFade(float deltaSeconds);
// rate is in dB per second.
void SetClientAudioFadeTargetRate(float target, float rate);
float GetClientAudioFade();
