// The queue of the NeuroNet voice lines.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp.

#include "NNMessaging.h"

#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Space/Environment/StarSys.h"
#include "Common/Audio/Voice.h"

#include "Common/FLIDMaker.h"
#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"

#include <list>

namespace
{
    struct NNVoiceMessage
    {
        VoiceLineID MsgID;
        bool KeyBit2;
        ISoundSource* Source;

        NNVoiceMessage(VoiceLineID msgID, bool keyBit2)
            : MsgID(msgID), KeyBit2(keyBit2), Source(nullptr)
        {
        }

        ~NNVoiceMessage()
        {
            if (Source != nullptr)
            {
                Source->Stop();
                Source->Release();
                Source = nullptr;
            }
        }

        NNVoiceMessage(NNVoiceMessage const&) = delete;
        NNVoiceMessage& operator=(NNVoiceMessage const&) = delete;

        void Play();
    };

    std::list<NNVoiceMessage> s_NNVoiceQueue;

    VoiceProfileID s_NNVoiceID = NO_VOICE_ID;
    CVoiceProfile* s_NNVoiceProfile = nullptr;

    // Further lines are dropped with a warning.
    int const NN_VOICE_QUEUE_CAPACITY = 4;

    // Retail: 0x00489a80
    void NNVoiceMessage::Play()
    {
        if (IsLetterboxVisible())
        {
            return;
        }
        if (s_NNVoiceProfile == nullptr)
        {
            return;
        }
        // In space, the line must be in the preload list of the system.
        if (GetPlayerObjRW() != nullptr)
        {
            if (!StarSysHasVoiceMessage(s_NNVoiceID, MsgID))
            {
                StarSysPreloadVoiceMessage(s_NNVoiceID, MsgID);
            }
        }
        CVoiceMsg* const msg = s_NNVoiceProfile->FindMessage(MsgID);
        if (msg == nullptr)
        {
            return;
        }
        SoundPlayKey playKey = {};
        playKey.Flags = MakeSoundKeyFlags(KeyBit2, 0, 0);
        ISoundSource* handle = nullptr;
        PlayClientSoundArchIfIdle(msg, &playKey, &handle);
        // Written only when a source starts.
        if (handle != nullptr)
        {
            Source = handle;
        }
        if (Source != nullptr)
        {
            SetClientSoundSourceType(Source, SOUND_SOURCE_VOICE_DUCKED);
        }
    }

    // Retail: 0x00489b50
    void NNVoiceQueuePush(VoiceLineID msgID, bool keyBit2)
    {
        int const countBefore = (int)s_NNVoiceQueue.size();
        if (countBefore >= NN_VOICE_QUEUE_CAPACITY)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  __FILE__, __LINE__,
                  "NN Message inbox overflow!");
            return;
        }
        for (NNVoiceMessage const& message : s_NNVoiceQueue)
        {
            if (message.MsgID == msgID)
            {
                return;
            }
        }
        s_NNVoiceQueue.emplace_back(msgID, keyBit2);
        if (countBefore == 0)
        {
            s_NNVoiceQueue.front().Play();
        }
    }
} // namespace

// Retail: 0x00489de0
void NNVoiceInit()
{
    s_NNVoiceID = (VoiceProfileID)CreateID("NNVoice");
    s_NNVoiceProfile = LookupClientVoice(s_NNVoiceID);
}

// A line that could not play is dropped too.
// Retail: 0x00489e00
void NNVoiceTick(float)
{
    if (s_NNVoiceQueue.empty())
    {
        return;
    }
    ISoundSource* const headSource = s_NNVoiceQueue.front().Source;
    if (headSource != nullptr && headSource->IsFinished() == 0)
    {
        return;
    }
    s_NNVoiceQueue.pop_front();
    if (!s_NNVoiceQueue.empty())
    {
        s_NNVoiceQueue.front().Play();
    }
}

// Retail: 0x00489e80
void NNVoiceEnqueue(VoiceLineID msgID, bool keyBit2)
{
    NNVoiceQueuePush(msgID, keyBit2);
}

// Retail: 0x00489ea0
void NNVoiceEnqueueByName(char const* name)
{
    NNVoiceQueuePush((VoiceLineID)CreateID(name), false);
}
