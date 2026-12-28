// The objects for the SOUND entities of a Thorn script.
//
// Retail: freelancer.exe, Client\Gf\ScriptSound.cpp.

#pragma once

// A CThornSound plays a sound, a voice line of a character (template "VoiceProfile..."), or
// controls the background music or ambient sound of the room ("BackgroundMusic",
// "BackgroundAmbient"). The script starts streamed sounds (GFScript::PlayStreamedSoundEvent). A
// CThornPlayerEngineSound controls the engine sound of the player's ship. A CThornSoundReference
// forwards to a sound of another script.

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"

#include <string>

struct CCharacterObject;
struct ISoundSource;
namespace Archetype
{
    struct ISound;
}

struct CThornSound : CThornComponent
{
    CThornSound(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc);
    ~CThornSound() override;

    // Finds the sound, except for a voice line, which SetSpawnTable finds.
    void BindTemplate(char const* templateName, bool voice);
    // Does nothing for null.
    void SetSpeaker(char const* speaker);
    void SetSpatial(bool spatial);
    // True when a voice line has finished and m_HoldScript is set. The script then skips the rest
    // of its event.
    bool IsHoldingScript() const;

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API StartSound(ThornSoundEventDesc const* desc, int timeMs) override;
    Genresult DACOM_API StopSound(ThornSoundEventDesc const* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(ThornAudio8 const* props, int mask) override;
    Genresult DACOM_API GetAudioProps(ThornAudio8* props, int mask) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    void SetSpawnTable(CThornComponent** table, int count) override;
    InstanceIndex GetEngineInstance() const override;
    void RefreshSound() override;
    bool IsBackgroundSound() const override;

    Archetype::ISound* GetArch() const { return m_Arch; }
    void SetUseScriptFade(bool value) { m_UseScriptFade = value; }

private:
    void StopOwnSound();

    std::string m_Template;          // without "VoiceProfile"
    std::string m_Speaker;           // the entity that speaks a voice line, empty for none
    bool m_Voice;
    bool m_Spatial;
    bool m_Ambient;
    bool m_Music;
    // Set by ResolveVoice for the lines "$BGCS_Faction_Rebuff_ML" and "_FM".
    bool m_HoldScript;
    Archetype::ISound* m_Arch;                    // a voice line is a CVoiceMsg; can be null
    ISoundSource* m_Handle;          // can be null
    bool m_UseScriptFade;           // the audio fade applies
    float m_Attenuation;             // dB
    float m_Pan;
    // The values of the script. They are stored, but not used.
    float m_MinDistance;             // dmin
    float m_MaxDistance;             // dmax
    unsigned int m_ConeInsideAngle;  // ain, degrees
    unsigned int m_ConeOutsideAngle; // aout, degrees
    float m_ConeOutsideAttenuation;  // atout
    float m_ReverbMix;               // rmix
    // Only the position goes to the sound.
    Csys m_Local;

    // Finds the voice line for the character actor with the voice voiceID.
    void ResolveVoice(VoiceProfileID voiceID, CCharacterObject const* actor);
};

struct CThornPlayerEngineSound : CThornComponent
{
    CThornPlayerEngineSound(Csys const& scriptFrame, GFScript* owner,
                            ThornEntitySnap const* desc);

    Genresult DACOM_API StartSound(ThornSoundEventDesc const* desc, int timeMs) override;
    Genresult DACOM_API StopSound(ThornSoundEventDesc const* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API SetAudioProps(ThornAudio8 const* props, int mask) override;
    Genresult DACOM_API GetAudioProps(ThornAudio8* props, int mask) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

private:
    float m_Attenuation;
};

struct CThornSoundReference : CThornReference
{
    CThornSoundReference(Csys const& scriptFrame, GFScript* owner,
                         ThornEntitySnap const* desc);
    ~CThornSoundReference() override;

    Genresult DACOM_API StartSound(ThornSoundEventDesc const* desc, int timeMs) override;
    Genresult DACOM_API StopSound(ThornSoundEventDesc const* desc) override;
    Genresult DACOM_API SetAttenuation(float attenuation) override;
    Genresult DACOM_API SetPan(float pan) override;
    Genresult DACOM_API GetAttenuation(float* outAttenuation) override;
    Genresult DACOM_API GetPan(float* outPan) override;
    Genresult DACOM_API SetAudioProps(ThornAudio8 const* props, int mask) override;
    Genresult DACOM_API GetAudioProps(ThornAudio8* props, int mask) override;

};
