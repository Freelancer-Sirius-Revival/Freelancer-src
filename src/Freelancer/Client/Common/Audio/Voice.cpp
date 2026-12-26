// Voice profiles from the voices= files of freelancer.ini [Data].
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#include "Voice.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "ClientSoundArch.h"
#include "GameFlow/LocationController.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <windows.h>

namespace
{
    // By nickname id.
    std::map<unsigned int, CVoiceProfile> s_VoiceProfiles;

    // The result of CVoiceProfile::GetSoundFile for a profile with a .utf, valid until the next
    // call.
    char s_VoiceFileScratch[32];

    void ReleaseFileSystem(IFileSystem* component)
    {
        if (component == nullptr)
            return;
        component->Release();
    }
} // namespace

// Retail: 0x004311d0
CVoiceMsg::CVoiceMsg()
    : m_SmArchID(NO_SM_ARCH_ID), m_Owner(nullptr), m_Priority(0), m_Attenuation(0), m_RefCount(0)
{
    m_ID.Clear();
}

// Retail: 0x00431200
const char* CVoiceMsg::GetFileName() const
{
    return m_Owner->GetSoundFile(m_ID.ID);
}

// A use counts even if the wav cannot be loaded.
// Retail: 0x00431220
bool CVoiceMsg::Acquire()
{
    if (m_SmArchID == NO_SM_ARCH_ID)
    {
        IFileSystem* scriptFs = m_Owner->OpenScriptFileSystem();
        m_SmArchID = CreateSoundArchWav(this, scriptFs);
        if (scriptFs != nullptr)
            ReleaseFileSystem(scriptFs);
    }
    ++m_RefCount;
    return m_SmArchID != NO_SM_ARCH_ID;
}

// Retail: 0x00431260
int CVoiceMsg::Release()
{
    if (m_RefCount != 0)
        --m_RefCount;
    if (m_RefCount < 1 && m_SmArchID != NO_SM_ARCH_ID)
    {
        DestroyClientSoundWav(m_SmArchID);
        m_SmArchID = NO_SM_ARCH_ID;
    }
    return m_RefCount;
}

CVoiceProfile::CVoiceProfile() : m_Name(nullptr)
{
    m_ID.Clear();
}

// Retail: 0x00431410
void CVoiceProfile::SetSoundFile(unsigned int msgID, const char* file)
{
    if (!m_UTFPath.empty())
        return;
    m_SoundFiles[msgID] = file;
}

// Retail: 0x004314e0
const char* CVoiceProfile::GetSoundFile(unsigned int msgID)
{
    if (!m_UTFPath.empty())
    {
        const CVoiceMsg* msg = FindMessage(msgID);
        if (msg == nullptr)
            return "";
        sprintf(s_VoiceFileScratch, "0x%X", msg->m_ID.ID);
        return s_VoiceFileScratch;
    }

    std::map<unsigned int, std::string>::const_iterator it = m_SoundFiles.find(msgID);
    if (it == m_SoundFiles.end())
        return "";
    return it->second.c_str();
}

// Retail: 0x00431590
IFileSystem* CVoiceProfile::OpenScriptFileSystem()
{
    if (m_UTFPath.empty())
        return nullptr;

    FileSystemDesc desc;
    desc.Init(m_UTFPath.c_str(), "FileSystem");
    desc.Implementation = "UTF";

    IFileSystem* out = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&out)) != 0)
        return nullptr;
    return out;
}

// Retail: 0x00431630
CVoiceMsg* CVoiceProfile::FindMessage(unsigned int msgID)
{
    std::map<unsigned int, CVoiceMsg>::iterator it = m_Messages.find(msgID);
    if (it == m_Messages.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x004312e0
void CVoiceProfile::ResolveScriptFile()
{
    char audioDir[MAX_PATH];
    audioDir[0] = '\0';
    GetFileSysPath(audioDir, "audio", static_cast<IFileSystem*>(DALib::g_DataFileSystem));

    char fullPath[MAX_PATH];
    _makepath(fullPath, nullptr, audioDir, m_Name, "utf");
    if (_access(fullPath, ACCESS_EXISTS) == -1)
        return;

    m_UTFPath = fullPath;
}

// Returns the new profile or the one that "extend" names; null when the nickname is taken or the
// extended profile is unknown.
CVoiceProfile* CVoiceProfile::ReadVoiceSection(INIReader& reader)
{
    CVoiceProfile local;
    unsigned int extendLength = 0;
    char extendName[0x80];
    extendName[0] = '\0';

    while (reader.ReadValue())
    {
        if (reader.IsValue("nickname"))
        {
            const char* nickname = reader.GetValueString();
            local.m_ID.ID = CreateNicknameID(nickname);
            local.m_Name = StringAlloc(nickname, false);
        }
        else if (reader.IsValue("extend"))
        {
            const char* extend = reader.GetValueString();
            if (extend == nullptr)
            {
                extendLength = 0;
                extendName[0] = '\0';
            }
            else
            {
                extendLength = CopyBoundedString(extendName, sizeof(extendName), extend);
            }
        }
        else if (reader.IsValue("script"))
        {
            const char* script = reader.GetValueString();
            local.m_Scripts.push_back(std::string(script));
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Voice (%s) has invalid parameter %s",
                  __FILE__, __LINE__, local.m_ID.GetLogString(),
                  reader.GetNamePtr());
        }
    }

    if (extendLength != 0)
    {
        std::map<unsigned int, CVoiceProfile>::iterator found =
            s_VoiceProfiles.find(CreateID(extendName));
        return found != s_VoiceProfiles.end() ? &found->second : nullptr;
    }

    std::pair<std::map<unsigned int, CVoiceProfile>::iterator, bool> inserted =
        s_VoiceProfiles.insert(
            std::map<unsigned int, CVoiceProfile>::value_type(local.m_ID.ID, local));
    if (!inserted.second)
        return nullptr;

    CVoiceProfile* const added = &inserted.first->second;
    added->ResolveScriptFile();
    return added;
}

void CVoiceProfile::ReadSoundSection(INIReader& reader)
{
    CVoiceMsg msg;
    msg.m_Owner = this;

    while (reader.ReadValue())
    {
        if (reader.IsValue("file"))
        {
            // The file belongs to the msg read before it, so "msg" must come first.
            SetSoundFile(msg.m_ID.ID, reader.GetValueString());
        }
        else if (reader.IsValue("priority"))
        {
            msg.m_Priority = (signed char)reader.GetValueInt(0);
        }
        else if (reader.IsValue("attenuation"))
        {
            msg.m_Attenuation = (signed char)reader.GetValueInt(0);
        }
        else if (reader.IsValue("duration"))
        {
            // The game does not use it.
        }
        else if (reader.IsValue("msg"))
        {
            msg.m_ID.ID = CreateNicknameID(reader.GetValueString(0));
        }
        else
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Voice (%s) has invalid [Sound] "
                  "parameter %s",
                  __FILE__, __LINE__, GetName(),
                  reader.GetNamePtr());
        }
    }

    if (msg.m_ID.IsEmpty())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Voice (%s) missing [Sound] msg parameter",
              __FILE__, __LINE__, GetName());
    }
    else if (m_Messages.find(msg.m_ID.ID) == m_Messages.end())
    {
        // The first message with an id wins.
        m_Messages.insert(std::map<unsigned int, CVoiceMsg>::value_type(msg.m_ID.ID, msg));
    }
}

// A [Sound] section belongs to the last [Voice] before it.
// Retail: 0x00430b00
int CVoiceProfile::LoadClientVoicesINI(const char* fullPath)
{
    const unsigned int startCount = (unsigned int)s_VoiceProfiles.size();

    INIReader reader;
    CVoiceProfile* current = nullptr;

    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Voice"))
            {
                current = ReadVoiceSection(reader);
            }
            else if (reader.IsHeader("Sound") || reader.IsHeader("VoiceSound"))
            {
                if (current != nullptr)
                {
                    current->ReadSoundSection(reader);
                }
                else
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                          "Voice [Sound] listed outside [Voice] block\n");
                }
            }
        }
    }

    reader.Close();

    const int added = (int)s_VoiceProfiles.size() - (int)startCount;
    return added;
}

// Retail: 0x00430ab0
CVoiceProfile* LookupClientVoice(unsigned int voiceID)
{
    std::map<unsigned int, CVoiceProfile>::iterator found = s_VoiceProfiles.find(voiceID);
    if (found == s_VoiceProfiles.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x00431850
void ClearClientVoices()
{
    s_VoiceProfiles.clear();
}
