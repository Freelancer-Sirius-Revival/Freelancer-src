// Voice profiles (named sets of spoken lines) from the voices= files of freelancer.ini [Data].
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#pragma once

#include <list>
#include <map>
#include <string>

#include "Common/FLIDMaker.h"
#include "ISound.h"

struct CVoiceProfile;
class INIReader;

// One spoken line. It is a sound archetype, so PlayClientSoundArch takes it directly.
struct CVoiceMsg : Archetype::IVoiceMsg
{
private:
    IDString m_ID;            // "msg"
    int m_SmArchID;
    CVoiceProfile* m_Owner;
    signed char m_Priority;    // "priority"
    signed char m_Attenuation; // "attenuation"
    short m_RefCount;

    friend struct CVoiceProfile;

public:
    CVoiceMsg();

    int GetSmArchID() override { return m_SmArchID; }
    char const* GetFileName() const override;
    SoundSourceType GetSourceType() const override { return SOUND_SOURCE_VOICE; }
    bool Acquire() override;
    int Release() override;
    int GetUseCount() override { return m_RefCount; }
    int GetAttenuation() const override { return m_Attenuation; }
    float GetRangeMin() const override { return SOUND_NO_RANGE; }
    float GetRangeMax() const override { return SOUND_NO_RANGE; }
    bool IsStreamer() const override { return false; }
    bool Is2d() const override { return true; }
    float GetRandomPitch() override { return 0.f; }
    Archetype::ISound* GetLinked() override { return this; }
    bool IsPitchBendable() const override { return false; }
    int GetPriority() const override { return m_Priority; }
    unsigned GetID() override { return m_ID.ID; }
};

struct CVoiceProfile : Archetype::IVoice
{
private:
    IDString m_ID;                                  // "nickname"
    char* m_Name;
    std::map<VoiceLineID, CVoiceMsg> m_Messages;
    std::list<std::string> m_Scripts;                // "script"
    std::string m_UTFPath;                           // DATA\AUDIO\<nickname>.utf, empty when it does not exist
    std::map<VoiceLineID, std::string> m_SoundFiles;  // "file" per message

    // Each reads one section, up to the next header.
    static CVoiceProfile* ReadVoiceSection(INIReader& reader);
    void ReadSoundSection(INIReader& reader);

public:
    CVoiceProfile();

    // Ignored when the profile has a .utf.
    void SetSoundFile(VoiceLineID msgID, char const* file) override;
    // The name inside the .utf is "0x%X" of the message id.
    char const* GetSoundFile(VoiceLineID msgID) override;
    // The caller releases it.
    IFileSystem* OpenScriptFileSystem() override;
    VoiceProfileID GetID() const override { return (VoiceProfileID)m_ID.ID; }
    // The id as text, not m_Name.
    char const* GetName() const override { return m_ID.GetString(); }
    CVoiceMsg* FindMessage(VoiceLineID msgID) override;
    std::list<std::string>& GetScripts() override { return m_Scripts; }
    char const* GetUnusedString() const override { return ""; }

    void ResolveScriptFile();

    // Returns the number of new profiles.
    static int LoadClientVoicesINI(char const* fullPath);
};

// Null when unknown.
CVoiceProfile* LookupClientVoice(VoiceProfileID voiceID);

void ClearClientVoices();
