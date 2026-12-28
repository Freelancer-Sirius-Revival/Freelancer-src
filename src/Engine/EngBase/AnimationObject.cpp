// The Animation component (CAnimationObject): its IAnimation2, IChannel, IAggregateComponent
// and IRootData functions, script management, playback start and stop, and queries on playbacks.
//
// Retail: EngBase.dll, Src\EngBase\Anim\AnimComponent.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

// Helpers local to this file.
namespace
{
    CAnimScript* AllocAnimScript()
    {
        return new (std::nothrow) CAnimScript();
    }
} // namespace

// Loads all animations below Animation. The caller releases the script with CloseScript.
void* DACOM_API CAnimationObject::OpenScript(IFileSystem* fileSystem)
{
    CAnimScript* script = AllocAnimScript();
    if (fileSystem->OpenNode(NAME_ANIMATION) == 0)
    {
        script->Release();
        return INVALID_ANIM_SCRIPT;
    }
    LoadAnimScriptNames(script, fileSystem);
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return script;
}

void* DACOM_API CAnimationObject::CreateEmptyScript()
{

    return AllocAnimScript();
}

// Helpers local to this file.
namespace
{
    bool IsValidAnimScript(CAnimScript const* script)
    {
        return script != INVALID_ANIM_SCRIPT && script != nullptr;
    }
} // namespace

unsigned long DACOM_API CAnimationObject::AddScriptNames(void* scriptHandle,
                                                         IFileSystem* fileSystem,
                                                       const char** names, int count)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    if (!IsValidAnimScript(script))
        return ANIM_FAILED;
    if (fileSystem->OpenNode(NAME_ANIMATION) == 0)
        return ANIM_FAILED;
    const unsigned long result = LoadAnimScriptsByNameList(script, fileSystem, names, count);
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return result;
}

// Helpers local to this file.
namespace
{
    bool RemoveAnimNameByCRC(CAnimScript* script, unsigned long crc)
    {
        return script->Names.erase(crc) != 0;
    }
} // namespace

unsigned long DACOM_API CAnimationObject::RemoveScriptNames(void* scriptHandle, const char** names,
                                                            int count)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    if (!IsValidAnimScript(script))
        return ANIM_FAILED;
    for (int index = 0; index < count; ++index)
    {
        const char* name = names[index];
        if (name == nullptr)
            continue;
        if (!RemoveAnimNameByCRC(script, DACOM_CRC::GetCRC32(name)))
        {
            char message[0x2000];
            FormatFdumpText(message, "Failed to remove animation \"%s\".\n", name);
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
        }
    }
    return 0;
}

unsigned long DACOM_API CAnimationObject::GetScriptNameCount(void* scriptHandle, unsigned long* out)
{
    CAnimScript const* script = static_cast<CAnimScript*>(scriptHandle);

    if (!IsValidAnimScript(script))
        return ANIM_FAILED;
    *out = (unsigned long)(script->Names.size());
    return 0;
}

// Returns the remaining reference count, or the handle itself when it is invalid.
Genresult DACOM_API CAnimationObject::CloseScript(void* scriptHandle)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);

    if (!IsValidAnimScript(script))
        return (Genresult)((size_t)script);
    return (Genresult)(script->Release());
}

float DACOM_API CAnimationObject::GetNamedDuration(void* scriptHandle, const char* name)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    if (!IsValidAnimScript(script))
        return NO_ANIMATION_TIME;
    AnimNameEntry const* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return NO_ANIMATION_TIME;
    // An animation without a channel has the duration -1.
    float duration = NO_ANIMATION_TIME;
    if (entry->LongestChannel != nullptr)
        entry->LongestChannel->GetDuration(&duration);
    return duration;
}

// Retail: 0x06614580
AnimPlayback* CAnimationObject::FindPlayback(unsigned long playbackID)
{
    AnimPlaybackMap::iterator it = m_Playbacks.find((long)playbackID);
    return it != m_Playbacks.end() ? &it->second : nullptr;
}

// Moves every bound channel to the given time. The channels do not stop.
// Retail: 0x06614860
unsigned long DACOM_API CAnimationObject::SetPlaybackTime(unsigned long playbackID, float time)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback != nullptr)
        playback->SetTime(time);
    return 0;
}

// The current time of the longest bound channel, not a duration.
float DACOM_API CAnimationObject::GetPlaybackTime(unsigned long playbackID)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return NO_ANIMATION_TIME;
    return playback->CurrentTime();
}

// True for a valid playback without a sampled channel in a mixer.
bool DACOM_API CAnimationObject::IsPlaybackFinished(unsigned long playbackID)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return false;
    return playback->IsFinished(this);
}

// Sink and sinkContext go to every bound channel. An event track, which is bound to the root,
// needs a sink.
// Retail: 0x06614920
unsigned long DACOM_API CAnimationObject::CreatePlayback(void* scriptHandle, InstanceIndex rootIndex,
                                                         const char* name,
                                                      void* sink, void* sinkContext)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    // BindTracks tests for INVALID_INSTANCE.
    EngineInstance* root = reinterpret_cast<EngineInstance*>(rootIndex);
    if (!IsValidAnimScript(script))
        return ANIM_FAILED;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return ANIM_FAILED;
    AnimPlayback record;
    record.CloneTypedChannels(entry);
    record.Script = script;
    record.BindTracks(root, sink, sinkContext);
    // The playback owns the channels; m_Channels and the mixers borrow them.
    m_Channels.insert(record.Typed.begin(), record.Typed.end());
    script->AddRef();
    const unsigned long id = m_NextPlaybackID;
    m_NextPlaybackID = id + 1;
    m_Playbacks.insert(AnimPlaybackMap::value_type((long)id, record));
    return id;
}

Genresult DACOM_API CAnimationObject::DestroyPlayback(unsigned long playbackID)
{
    AnimPlaybackMap::iterator it = m_Playbacks.find((long)playbackID);
    if (it == m_Playbacks.end())
        return GR_OK;
    // The mixers and m_Channels borrow the channels, so both lose them before they are freed.
    AnimPlayback* playback = &it->second;
    CAnimScript* script = playback->Script;
    std::vector<CTypedChannel*>::const_iterator cursor = playback->Typed.begin();
    while (cursor != playback->Typed.end())
    {
        MixerUnbindTyped(*cursor);
        m_Channels.erase(*cursor);
        ++cursor;
    }
    playback->FreeChannels();
    m_Playbacks.erase(it);
    script->Release();
    return GR_OK;
}

// Reads the local position and stops all channels. Without a successful evaluation nothing stops.
// Retail: 0x06614b30
bool DACOM_API CAnimationObject::ApplyPose(unsigned long playbackID, Vector* outSampledPos,
                                           unsigned long flags, float time, float speed,
                                           float blendDuration, float scale,
                                           float translationScale)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return false;
    const unsigned long eval = playback->Start(flags, time, speed, blendDuration, scale,
                                               translationScale, nullptr);
    if (eval == ANIM_FAILED)
        return false;
    Vector worldPos;
    std::memset(&worldPos, 0, sizeof(worldPos));
    const bool touch = playback->GetSampledPosition(&worldPos, outSampledPos);
    playback->Stop();
    return touch;
}

// Rebinds the channels and gives each one to its mixer with the blend duration.
// Retail: 0x06614bb0
unsigned long DACOM_API CAnimationObject::StartPlayback(unsigned long playbackID, unsigned long flags,
                                                     float time, float speed, float blendDuration,
                                                     float scale, float translationScale,
                                                     const Transform* xform)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return ANIM_FAILED;
    const unsigned long result = playback->Start(flags, time, speed, blendDuration, scale,
                                                 translationScale, xform);
    if (result == ANIM_FAILED)
        return result;
    unsigned long index = 0;
    while (index < playback->Typed.size())
    {
        MixerBlendAttach(playback->Typed[index], blendDuration, flags);
        index += 1;
    }
    return result;
}

// Retail: 0x06614c40
unsigned long DACOM_API CAnimationObject::ResumePlayback(unsigned long playbackID)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return ANIM_FAILED;
    return playback->Resume();
}

// Stops the channels and takes them out of their mixers.
// Retail: 0x06614c70
unsigned long DACOM_API CAnimationObject::StopPlayback(unsigned long playbackID)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return 0;
    playback->Stop();
    unsigned long index = 0;
    while (index < playback->Typed.size())
    {
        MixerUnbindTyped(playback->Typed[index]);
        index += 1;
    }
    return 0;
}

// Retail: 0x06614cc0
unsigned long DACOM_API CAnimationObject::ApplyChannels(unsigned long playbackID)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback != nullptr)
        playback->Apply();
    return 0;
}

// Visits the names in ascending CRC order.
Genresult DACOM_API CAnimationObject::EnumScriptNames(AnimNameProc callback, void* scriptHandle,
                                                      void* context)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);

    if (callback == nullptr || !IsValidAnimScript(script))
        return GR_OK;
    AnimNameProc enumObject = callback;
    AnimNameMap::iterator it = script->Names.begin();
    while (it != script->Names.end())
    {
        enumObject(it->second.Name, context);
        ++it;
    }
    return GR_OK;
}

// The callback receives each channel of the animation with a new reference.
Genresult DACOM_API CAnimationObject::EnumChannels(AnimChannelProc callback, void* scriptHandle,
                                                   const char* name,
                                                   void* context)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    const Genresult miss = GR_INVALID_PARMS;
    if (callback == nullptr || !IsValidAnimScript(script))
        return miss;
    AnimNameEntry* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return miss;
    AnimChannelProc enumObject = callback;
    std::vector<AnimTrack>::iterator track = entry->Tracks.begin();
    while (track != entry->Tracks.end())
    {
        if (track->Channel != nullptr)
        {
            track->Channel->AddRef();
            enumObject(track->Channel, context);
        }
        ++track;
    }
    return 0;
}

// Without an entry for the root in the mixer map the position is not stored anywhere.
// Retail: 0x06614de0
unsigned long DACOM_API CAnimationObject::SetPlaybackPosition(unsigned long playbackID, const Vector* pos)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return 0;
    MixerDescMap* inner = MixerFindKey((long)((ptrdiff_t)playback->Root));
    if (inner != nullptr)
        playback->SetPosition(pos, inner);
    return 0;
}

// The orientation; otherwise as SetPlaybackPosition.
// Retail: 0x06614fd0
unsigned long DACOM_API CAnimationObject::SetPlaybackOrientation(unsigned long playbackID, const Matrix* extra)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return 0;
    MixerDescMap* inner = MixerFindKey((long)((ptrdiff_t)playback->Root));
    if (inner != nullptr)
        playback->SetOrientation(extra, inner);
    return 0;
}

// The output is unchanged when the animation has no root height.
bool DACOM_API CAnimationObject::GetNamedRootHeight(void* scriptHandle, const char* name,
                                                    float* out)
{
    CAnimScript* script = static_cast<CAnimScript*>(scriptHandle);
    if (!IsValidAnimScript(script))
        return false;
    AnimNameEntry const* entry = FindAnimName(script, DACOM_CRC::GetCRC32(name));
    if (entry == nullptr)
        return false;
    if (!entry->RootHeightValid)
        return false;
    *out = entry->RootHeight;
    return true;
}

bool DACOM_API CAnimationObject::HasObject(unsigned long playbackID, void const* object)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return false;
    return playback->HasChannel(object);
}

// Retail: 0x066150e0
bool DACOM_API CAnimationObject::GetSampledPosition(unsigned long playbackID, Vector* outPos,
                                                    Vector* outSampledPos)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return false;
    return playback->GetSampledPosition(outPos, outSampledPos);
}

// Adds to the position; otherwise as SetPlaybackPosition.
// Retail: 0x06615120
unsigned long DACOM_API CAnimationObject::AddPlaybackPosition(unsigned long playbackID, const Vector* delta)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return 0;
    MixerDescMap* inner = MixerFindKey((long)((ptrdiff_t)playback->Root));
    if (inner != nullptr)
        playback->AddPosition(delta, inner);
    return 0;
}

// The duration of the longest channel, bound or not. Without a playback 0, without a channel -1.
float DACOM_API CAnimationObject::GetPlaybackDuration(unsigned long playbackID)
{
    AnimPlayback const* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return 0.0f;
    float duration = NO_ANIMATION_TIME;
    if (playback->Name->LongestChannel != nullptr)
        playback->Name->LongestChannel->GetDuration(&duration);
    return duration;
}

// Null when the script no longer holds the animation.
const char* DACOM_API CAnimationObject::GetPlaybackName(unsigned long playbackID)
{
    AnimPlayback const* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return nullptr;
    for (const AnimNameMap::value_type& entry : playback->Script->Names)
    {
        if (&entry.second == playback->Name)
            return entry.second.Name;
    }
    return nullptr;
}

bool DACOM_API CAnimationObject::GetPlaybackRootHeight(unsigned long playbackID, float* out)
{
    AnimPlayback const* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return false;
    if (playback->Name == nullptr)
        return false;
    if (!playback->Name->RootHeightValid)
        return false;
    *out = playback->Name->RootHeight;
    return true;
}

// Decomp-only.
InstanceIndex DACOM_API CAnimationObject::GetPlaybackRoot(unsigned long playbackID)
{
    AnimPlayback const* const playback = FindPlayback(playbackID);
    return playback != nullptr ? ToIndex(playback->Root) : INVALID_INSTANCE_INDEX;
}

unsigned long DACOM_API CAnimationObject::FindObject(unsigned long playbackID, const ChannelBinding* binding)
{
    AnimPlayback* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return INVALID_CHANNEL_KEY;
    return (unsigned long)playback->FindTypedByBinding(binding);
}

// Takes over typed. A channel that cannot be bound is deleted.
unsigned long CAnimationObject::BindAndInsertChannel(CTypedChannel* typed, const ChannelBinding* binding, long mixerKey)
{
    if (!typed->BindMap(binding, mixerKey))
    {
        delete typed;
        return INVALID_CHANNEL_KEY;
    }
    m_Channels.insert(typed);
    return (unsigned long)((size_t)typed);
}

// Retail: 0x06615950
unsigned long DACOM_API CAnimationObject::CreateTyped(void* owner, unsigned long type,
                                                      const ChannelBinding* binding, long mixerKey)
{
    if (owner == nullptr)
        return INVALID_CHANNEL_KEY;
    if (!IsTypedChannelType(type))
    {
        FdumpAt(FDUMP_FATAL, __FILE__, __LINE__, "Unknown data type!\n");
        return INVALID_CHANNEL_KEY;
    }
    CTypedChannel* typed = NewTypedChannelWithOwner(type, static_cast<IChannelOwner*>(owner));
    return BindAndInsertChannel(typed, binding, mixerKey);
}

// The archetype's flags are the channel type.
// Retail: 0x06615b00
unsigned long DACOM_API CAnimationObject::CreateFromObject(void* object, const ChannelBinding* binding, long mixerKey)
{
    if (object == nullptr)
        return INVALID_CHANNEL_KEY;
    CChannelArchetypeObject* archetype =
        static_cast<CChannelArchetypeObject*>(object);
    unsigned long type = 0;
    archetype->GetFlags(&type);
    if (!IsTypedChannelType(type))
    {
        FdumpAt(FDUMP_FATAL, __FILE__, __LINE__, "Unknown data type!\n");
        return INVALID_CHANNEL_KEY;
    }
    CTypedChannel* typed = NewTypedChannelWithArchetype(type, archetype);
    return BindAndInsertChannel(typed, binding, mixerKey);
}

CTypedChannel* CAnimationObject::FindTypedChannel(unsigned long key)
{
    if (key == INVALID_CHANNEL_KEY)
        return nullptr;
    CTypedChannel* wanted = reinterpret_cast<CTypedChannel*>((size_t)key);
    TypedChannelSet::iterator it = m_Channels.find(wanted);
    if (it == m_Channels.end())
        return nullptr;
    return *it;
}

// The archetype is returned with a reference. For an unknown key the output is unchanged.
// Retail: 0x06615d80
unsigned long DACOM_API CAnimationObject::GetObject(unsigned long key, void** out)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return ANIM_FAILED;
    *out = static_cast<IChannelArchetype*>(typed->Archetype);
    if (typed->Archetype != nullptr)
        typed->Archetype->AddRef();
    return 0;
}

// Retail: 0x06615e10
unsigned long DACOM_API CAnimationObject::Destroy(unsigned long key)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return ANIM_FAILED;
    MixerUnbindTyped(typed);
    delete typed;
    m_Channels.erase(typed);
    return 0;
}

// A channel that binds with the header plays and joins its mixer.
// Retail: 0x06616430
bool DACOM_API CAnimationObject::Play(unsigned long key, const ChannelPlayHeader* header)
{
    if (key == INVALID_CHANNEL_KEY || header == nullptr)
        return false;
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return false;
    const unsigned long bound = typed->TryBindIfTimeValid(header);
    typed->StorePlayingBit(bound);
    const bool playing = (typed->PlayState & PLAY_STATE_PLAYING) != 0;
    if (playing)
        MixerBlendAttach(typed, header->BlendDuration, header->LoopFlags);
    return playing;
}

// A playing channel applies its current pose and stops.
// Retail: 0x066164d0
bool DACOM_API CAnimationObject::Stop(unsigned long key)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr || (typed->PlayState & PLAY_STATE_PLAYING) == 0)
        return false;
    typed->ApplyFromArchetype();
    typed->StopPlaying();
    return true;
}

// Retail: 0x06616550
float DACOM_API CAnimationObject::GetTime(unsigned long key)
{
    CTypedChannel const* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return NO_ANIMATION_TIME;
    return typed->Time;
}

// The channel keeps its place in the mixer.
// Retail: 0x066165d0
bool DACOM_API CAnimationObject::SetTime(unsigned long key, float time)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return false;
    return typed->SetTime(time);
}

// Retail: 0x06616640
Genresult DACOM_API CAnimationObject::SetScale(unsigned long key, float scale)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->Scale = scale;
    return GR_OK;
}

// Retail: 0x066166a0
float DACOM_API CAnimationObject::GetScale(unsigned long key)
{
    CTypedChannel const* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return 0.0f;
    return typed->Scale;
}

// Only the channel changes. SetPlaybackPosition also changes the mixer overlays.
// Retail: 0x06616720
Genresult DACOM_API CAnimationObject::SetPosition(unsigned long key, const Vector* pos)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->SetPosition(pos);
    return GR_OK;
}

// Only the channel changes.
// Retail: 0x06616790
Genresult DACOM_API CAnimationObject::SetOrientation(unsigned long key, const Matrix* extra)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->SetOrientation(extra);
    return GR_OK;
}

// True when a leaf of the mixer list plays the channel.
// Retail: 0x066168f0
bool DACOM_API CAnimationObject::InMixer(unsigned long key)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return false;
    MixerDescMap* inner = MixerFindKey(typed->MixerKey());
    if (inner == nullptr)
        return false;
    MixerDescMap::iterator entry = inner->find(*typed->BindDesc());
    if (entry == inner->end())
        return false;
    CMixerNode* node = entry->second.Head;
    while (node != nullptr)
    {
        if (node->Type == CMixerNode::LEAF_NODE && static_cast<CMixerLeaf*>(node)->Typed == typed)
            return true;
        node = node->Next;
    }
    return false;
}

// For an unknown key the output is an unbound binding.
// Retail: 0x066169b0
ChannelBinding* DACOM_API CAnimationObject::GetBinding(ChannelBinding* out, unsigned long key)
{
    const ChannelBinding unbound = {BIND_KIND_ROOT, nullptr, nullptr, INVALID_INSTANCE_INDEX};
    CTypedChannel* typed = FindTypedChannel(key);
    *out = typed != nullptr ? *typed->BindDesc() : unbound;
    return out;
}

// Only the channel changes.
// Retail: 0x06616a50
Genresult DACOM_API CAnimationObject::AddPosition(unsigned long key, const Vector* delta)
{
    CTypedChannel* typed = FindTypedChannel(key);
    if (typed == nullptr)
        return GR_OK;
    typed->AddPosition(delta);
    return GR_OK;
}

// Retail: 0x06616ac0
bool DACOM_API CAnimationObject::IsPlayingForward(unsigned long key)
{
    CTypedChannel const* typed = FindTypedChannel(key);
    return typed != nullptr && typed->Rate >= 0.0f;
}

unsigned long DACOM_API CAnimationObject::EnumFsScripts(AnimNameProc callback, IFileSystem* fileSystem, void* context)
{

    if (fileSystem->OpenNode(NAME_ANIMATION) == 0)
        return ANIM_FAILED;

    if (fileSystem->OpenNode(NAME_SCRIPT) == 0)
    {
        fileSystem->OpenNode(NAME_PARENT_DOT);
        return ANIM_FAILED;
    }

    WIN32_FIND_DATAA findData = {};
    const int findHandle = fileSystem->FindFirst(NAME_STAR, &findData);
    if (findHandle != (int)NO_FILE_HANDLE)
    {
        AnimNameProc enumObject = callback;
        do
        {

            if (findData.cFileName[0] != '.' &&
                (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                enumObject(findData.cFileName, context);
            }
        } while (fileSystem->FindNext((unsigned long)findHandle, &findData) != 0);

        fileSystem->GetFileSystemError();
        fileSystem->FindClose((unsigned long)findHandle);
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return 0;
}

// Returns 0 when the script has the name and -1 otherwise.
unsigned long DACOM_API CAnimationObject::HasScriptName(void* scriptHandle, const char* name)
{
    CAnimScript const* script = static_cast<CAnimScript*>(scriptHandle);
    if (!IsValidAnimScript(script) || name == nullptr)
        return ANIM_FAILED;

    const unsigned long crc = DACOM_CRC::GetCRC32(name);
    if (script->Names.find(crc) != script->Names.end())
        return 0;
    return ANIM_FAILED;
}

// The aggregating engine, without a reference.
IEngine* g_AnimEngine = nullptr;

// The engine is found through the aggregate's QueryInterface.
// Retail: 0x06616d40
Genresult DACOM_API CAnimationObject::Initialize()
{
    const Genresult result = QueryInterface(IID_IEngine, (void**)(&g_AnimEngine));
    if (result != 0)
        return result;
    g_AnimEngine->Release();
    return GR_OK;
}

// Visits the bound channels until the callback returns zero.
unsigned long DACOM_API CAnimationObject::EnumObjects(AnimObjectProc callback, unsigned long playbackID,
                                                       void* context)
{
    AnimPlayback const* playback = FindPlayback(playbackID);
    if (playback == nullptr)
        return ANIM_FAILED;
    AnimObjectProc enumObject = callback;
    std::vector<CTypedChannel*>::const_iterator cursor = playback->Typed.begin();
    while (cursor != playback->Typed.end())
    {
        if (enumObject(*cursor, context) == 0)
            break;
        ++cursor;
    }
    return 0;
}

unsigned long DACOM_API CAnimationObject::RegisterHandle(unsigned long key)
{
    return RegisterAnimHandle(key);
}

unsigned long DACOM_API CAnimationObject::HasHandle(unsigned long key, bool* out)
{
    if (out != nullptr)
        *out = FindAnimHandle(key);
    return 0;
}

// Returns -1 for a handle that is not registered.
unsigned long DACOM_API CAnimationObject::UnregisterHandle(unsigned long key)
{
    if (!FindAnimHandle(key))
        return ANIM_FAILED;
    UnregisterAnimHandle(key);
    return 0;
}

// Retail: 0x06616d90
CAnimationObject::~CAnimationObject()
{
    ClearAnimHandles();
    MixerDestroyAll();
}

// IAnimation is the same interface as IAnimation2.
// Retail: 0x0661a880
IDAComponent* CAnimationObject::FindInterface(const char* iid)
{
    if (std::strcmp(iid, IID_IAnimation2) == 0 || std::strcmp(iid, IID_IAnimation) == 0)
        return static_cast<IAnimation2*>(this);
    if (std::strcmp(iid, IID_IChannel) == 0)
        return static_cast<IChannel*>(this);
    if (std::strcmp(iid, IID_IRootData) == 0)
        return static_cast<IRootData*>(this);
    if (std::strcmp(iid, IID_IAggregateComponent) == 0)
        return static_cast<IAggregateComponent*>(this);
    return nullptr;
}
