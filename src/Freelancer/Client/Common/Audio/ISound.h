// Archetype::ISound, the interface of everything that a sound source can play: CClientSoundArch (a
// [Sound] of the INI files) and CVoiceMsg (a line of a voice profile).
//
// Retail: freelancer.exe, Archetype::ISound.

#pragma once

#include <list>
#include <string>

#include "Common/IDTypes.h"

struct IFileSystem;

// The volume category; the comments name the option.
enum SoundSourceType
{
    SOUND_SOURCE_SFX = 0,         // audio_sfx
    SOUND_SOURCE_INTERFACE = 1,   // audio_interface
    SOUND_SOURCE_VOICE = 2,       // audio_voice
    SOUND_SOURCE_MUSIC = 3,       // audio_music
    SOUND_SOURCE_AMBIENT = 4,     // audio_ambient
    SOUND_SOURCE_VOICE_DUCKED = 5  // audio_voice, lowered by the ducking
};

// No wav is loaded.
const int NO_SM_ARCH_ID = -1;
// Both ends of the range of a sound without one.
const float SOUND_NO_RANGE = -1.0f;

namespace Archetype
{
    struct ISound
    {
        // The loaded wav in ISoundManager, or NO_SM_ARCH_ID.
        virtual int GetSmArchID() = 0;
        virtual char const* GetFileName() const = 0;
        virtual SoundSourceType GetSourceType() const = 0;
        // Count a use and load the wav for the first one. False when the wav cannot be loaded; the
        // use counts nevertheless.
        virtual bool Acquire() = 0;
        // Returns the uses that remain; the last one frees the wav.
        virtual int Release() = 0;
        virtual int GetUseCount() = 0;
        // In dB.
        virtual int GetAttenuation() const = 0;
        // The distances between which the sound becomes quieter, or SOUND_NO_RANGE.
        virtual float GetRangeMin() const = 0;
        virtual float GetRangeMax() const = 0;
        // Whether the sound is played through IStreamer2.
        virtual bool IsStreamer() const = 0;
        // Whether it has no position.
        virtual bool Is2d() const = 0;
        // In percent, a new value for each call.
        virtual float GetRandomPitch() = 0;
        // The archetype that plays in place of this one, null for silence.
        virtual ISound* GetLinked() = 0;
        virtual bool IsPitchBendable() const = 0;
        virtual int GetPriority() const = 0;
        // Two archetypes with the same id are the same sound.
        virtual unsigned GetID() = 0;
    };

    struct IVoiceMsg : ISound
    {
    };

    // A voice profile (CVoiceProfile in Voice.h). Do not delete one through this interface: it has
    // no virtual destructor.
    struct IVoice
    {
        // Ignored when the profile has a .utf.
        virtual void SetSoundFile(VoiceLineID msgID, char const* file) = 0;
        // Valid until the next call. "" when the message is unknown.
        virtual char const* GetSoundFile(VoiceLineID msgID) = 0;
        // The profile's .utf, null without one. The caller releases it.
        virtual IFileSystem* OpenScriptFileSystem() = 0;
        virtual VoiceProfileID GetID() const = 0;
        virtual char const* GetName() const = 0;
        // Null when absent.
        virtual IVoiceMsg* FindMessage(VoiceLineID msgID) = 0;
        // `script =`
        virtual std::list<std::string>& GetScripts() = 0;
        // Always "".
        virtual char const* GetUnusedString() const = 0;
    };
}
