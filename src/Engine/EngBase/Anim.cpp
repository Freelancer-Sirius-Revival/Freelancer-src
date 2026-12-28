// Animation scripts and playbacks: loading a channel node into a track, CAnimScript, and
// AnimPlayback, which filters and evaluates typed channels.
//
// Retail: EngBase.dll, Src\EngBase\Anim\Anim.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/TextBuffer.h"
#include "ReadFile/UtfNode.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <new>
#include <set>
#include <string>


// Helpers local to this file.
namespace
{
    // The instance itself or the first of its descendants with this name.
    // Retail: 0x06611190
    EngineInstance* AnimEngineFindInstanceByName(EngineInstance* from, const char* name)
    {
        NameKey out;
        const char* text = g_AnimEngine->GetInstanceName(&out, ToIndex(from))->Name;
        if (text == nullptr)
            text = "";
        if (std::strcmp(text, name) == 0)
            return from;
        EngineInstance* cursor = InstanceFromIndex(g_AnimEngine->GetRelatedInstance(
            ToIndex(from), RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX));
        while (cursor != nullptr)
        {
            text = g_AnimEngine->GetInstanceName(&out, ToIndex(cursor))->Name;
            if (text == nullptr)
                text = "";
            if (std::strcmp(text, name) == 0)
                return cursor;
            cursor = InstanceFromIndex(g_AnimEngine->GetRelatedInstance(
                ToIndex(from), RELATED_DESCENDANTS, ToIndex(cursor)));
        }
        return INVALID_INSTANCE;
    }

    // Reads the text of a file and returns its CRC, 0 when there is no text.
    // Retail: 0x06611290
    unsigned long ReadUTFNameCRC(IFileSystem* fileSystem, const char* name, std::string* out)
    {
        ReadUtfString(fileSystem, name, out);
        return DACOM_CRC::GetCRC32(out->c_str());
    }
} // namespace

// The track gives up its channel only if the Channel node opens.
// Retail: 0x06611350
void AnimTrack::LoadChannelNode(IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(NAME_CHANNEL) == 0)
        return;
    Channel.Reset();
    ComponentDesc desc;
    desc.Size = sizeof(desc);
    desc.InterfaceName = NAME_CHANNEL_ARCHETYPE;
    ICOManager* dacom = DACOM_Acquire();
    if (dacom->CreateInstance(&desc, (void**)Channel.GetAddressOf()) == GR_OK &&
        Channel->Load(fileSystem) != GR_OK)
    {
        // A track with incomplete frame data cannot be played.
        Channel.Reset();
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
}

// Constants local to this file.
namespace
{
    const size_t JOINT_MAP_LENGTH = sizeof("Joint map") - 1;
    const size_t OBJECT_MAP_LENGTH = sizeof("Object map") - 1;
    const size_t EVENT_MAP_LENGTH = sizeof("Event map") - 1;
} // namespace

void AnimNameEntry::ReadRootHeight(IFileSystem* fileSystem, int findHandle, const char* fileName)
{
    FileSystemDesc desc;
    desc.Init(fileName, NAME_FILE_SYSTEM);
    desc.FindHandle = (unsigned long)findHandle;
    const int handle = fileSystem->OpenByDesc(&desc);
    if (handle == (int)NO_FILE_HANDLE)
        return;
    unsigned long bytesRead = 0;
    fileSystem->Read((unsigned long)handle, &RootHeight, sizeof(RootHeight), &bytesRead, 0);
    fileSystem->CloseFile((unsigned long)handle);
    RootHeightValid = true;
}

// Adds a track. Only a Joint map or Object map directory gives it a channel. The channel becomes
// the longest if it is longer than *bestDuration.
void AnimNameEntry::LoadMapTrack(IFileSystem* mapFs, const char* mapName, float* bestDuration)
{
    AnimTrack* track = &Tracks.emplace_back();
    if (std::strncmp(mapName, NAME_JOINT_MAP, JOINT_MAP_LENGTH) == 0)
    {
        track->ParentCRC = ReadUTFNameCRC(mapFs, NAME_PARENT_NAME, &track->ParentName);
        track->ChildCRC = ReadUTFNameCRC(mapFs, NAME_CHILD_NAME, &track->ChildName);
        track->LoadChannelNode(mapFs);
    }
    else if (std::strncmp(mapName, NAME_OBJECT_MAP, OBJECT_MAP_LENGTH) == 0)
    {
        track->ParentCRC = ReadUTFNameCRC(mapFs, NAME_PARENT_NAME, &track->ParentName);
        track->LoadChannelNode(mapFs);
    }
    if (track->Channel == nullptr)
        return;
    float duration;
    track->Channel->GetDuration(&duration);
    if (*bestDuration < duration)
    {
        LongestChannel = track->Channel;
        *bestDuration = duration;
    }
}

// Among channels of equal length the first is the longest one.
// Retail: 0x06611440
void AnimNameEntry::LoadScriptMaps(const char* scriptName, IFileSystem* fileSystem)
{
    Name = scriptName;
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(NAME_STAR,
                                      &findData);
    if (findHandle == (int)NO_FILE_HANDLE)
        return;
    float bestDuration = NO_ANIMATION_TIME;
    do
    {
        if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            if (std::strcmp(findData.cFileName, NAME_ROOT_HEIGHT) == 0)
                ReadRootHeight(fileSystem, findHandle, findData.cFileName);
            continue;
        }
        if (findData.cFileName[0] == '.')
            continue;
        IFileSystem* mapFs = OpenFoundUtfFolder(fileSystem, (unsigned long)findHandle, findData.cFileName);
        if (mapFs == nullptr)
            continue;
        if (std::strncmp(findData.cFileName, NAME_EVENT_MAP, EVENT_MAP_LENGTH) != 0)
            LoadMapTrack(mapFs, findData.cFileName, &bestDuration);
        mapFs->Release();
    } while (fileSystem->FindNext((unsigned long)findHandle,
                        &findData) != 0);
    fileSystem->GetFileSystemError();
    fileSystem->FindClose((unsigned long)findHandle);
}

unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(NAME_SCRIPT) == 0)
        return 0;
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(NAME_STAR,
                                      &findData);
    if (findHandle != (int)NO_FILE_HANDLE)
    {
        do
        {
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || findData.cFileName[0] == '.')
                continue;
            IFileSystem* nestedFs =
                OpenFoundUtfFolder(fileSystem, (unsigned long)findHandle, findData.cFileName);
            if (nestedFs == nullptr)
                continue;
            script->Names[DACOM_CRC::GetCRC32(findData.cFileName)].LoadScriptMaps(findData.cFileName, nestedFs);
            nestedFs->Release();
        } while (fileSystem->FindNext((unsigned long)findHandle,
                            &findData) != 0);
        fileSystem->GetFileSystemError();
        fileSystem->FindClose((unsigned long)findHandle);
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return 0;
}

// Helpers local to this file.
namespace
{
    // Logs, once per animation, that none of its channels is bound to the object. Such a playback
    // has no longest channel to read the time or the play state from.
    void ReportNoBoundChannel(const AnimPlayback* playback)
    {
        static std::set<std::string> s_Reported;
        const char* const name = playback->Name->Name.c_str();
        if (!s_Reported.insert(name).second)
            return;
        char message[0x200];
        FormatToBuffer(message, "%s binds none of its channels to the object it plays on; "
                       "the animation has no time",
                       name);
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, message);
    }
} // namespace

AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc)
{
    AnimNameMap::iterator it = script->Names.find(crc);
    if (it == script->Names.end())
        return nullptr;
    return &it->second;
}

// Names that are already loaded are skipped. A null name ends the list.
unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count)
{
    if (fileSystem->OpenNode(NAME_SCRIPT) == 0)
        return 0;
    for (int index = 0; index < count; ++index)
    {
        const char* name = names[index];
        if (name == nullptr)
        {
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                    "Null name in animation sub set. Aborting subset load.\n");
            break;
        }
        char message[0x2000];
        if ((fileSystem->GetPathAttributes(name) & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            FormatFdumpText(message,"Unknown or old style animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
            continue;
        }
        if (FindAnimName(script, DACOM_CRC::GetCRC32(name)) != nullptr)
            continue;
        FileSystemDesc desc;
        desc.Init(name, NAME_FILE_SYSTEM);
        IFileSystem* nestedFs = nullptr;
        if (fileSystem->CreateInstance(&desc, (void**)&nestedFs) == 0)
        {
            script->Names[DACOM_CRC::GetCRC32(name)].LoadScriptMaps(name, nestedFs);
        }
        else
        {
            FormatFdumpText(message,"Failed to open animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
        }
        if (nestedFs != nullptr)
            nestedFs->Release();
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return 0;
}

// Creates a stopped channel for each track, sharing the track's archetype. A track without a
// channel, or with a channel of an unknown type, gets a null slot, which BindTracks removes.
// Retail: 0x06611f90
void AnimPlayback::CloneTypedChannels(AnimNameEntry* entry)
{
    Name = entry;
    for (const AnimTrack& track : entry->Tracks)
    {
        CTypedChannel* typed = nullptr;
        if (track.Channel != nullptr)
        {
            unsigned long type = 0;
            track.Channel->GetFlags(&type);
            typed = NewTypedChannel(type, nullptr, track.Channel.Get());
        }
        if (typed != nullptr)
            typed->StopPlaying();
        Typed.push_back(typed);
    }
}

// Retail: 0x06612250
bool AnimPlayback::IsFinished(IChannel* filter)
{
    for (CTypedChannel const* typed : Typed)
    {
        if (typed->GetType() != TYPED_TYPE_BASE && filter->InMixer((unsigned long)((size_t)typed)))
            return false;
    }
    return true;
}

// Retail: 0x066122a0
bool AnimPlayback::HasChannel(void const* object)
{
    return std::find(Typed.begin(), Typed.end(), object) != Typed.end();
}

// Reads the first vector or position-quaternion channel in track order.
// Retail: 0x066122d0
bool AnimPlayback::GetSampledPosition(Vector* outPos, Vector* outSampledPos)
{
    for (CTypedChannel* typed : Typed)
    {
        if ((typed->GetType() & TYPED_TYPE_VECTOR) != 0)
        {
            typed->GetSampledPosition(outPos, outSampledPos);
            return true;
        }
    }
    return false;
}

// Variables local to this file.
namespace
{
    // The instances excluded from track binding (IAnimation2::RegisterHandle), shared by every
    // Animation object.
    std::set<unsigned long> s_AnimHandles;
} // namespace

bool FindAnimHandle(unsigned long key)
{
    return s_AnimHandles.count(key) != 0;
}

// Helpers local to this file.
namespace
{
    // Joints match by child name and the CRC of the parent's name. An object track whose object is
    // not found is bound to the root. *outAlready is true when a registered handle prevents binding.
    // Retail: 0x06612320
    bool BindTrackTarget(ChannelBinding* out, EngineInstance* root, AnimTrack const* track,
                                 void* sink, void* sinkContext, bool* outAlready)
    {
        *outAlready = false;
        if (root == INVALID_INSTANCE && sink == nullptr)
            return false;
        out->SinkContext = sinkContext;
        if (track->ChildCRC != 0)
        {
            EngineInstance const* inst = AnimEngineFindInstanceByName(root, track->ChildName.c_str());
            if (inst == INVALID_INSTANCE)
                return false;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *outAlready = mapped;
            if (mapped)
                return false;
            EngineInstance const* parent = InstanceFromIndex(g_AnimEngine->GetInstanceParent(ToIndex(inst)));
            if (parent == nullptr)
                return false;
            NameKey nameOut;
            if (track->ParentCRC != g_AnimEngine->GetInstanceName(&nameOut, ToIndex(parent))->CRC)
                return false;
            out->Kind = BIND_KIND_JOINT;
            out->Instance = ToIndex(inst);
            out->Sink = static_cast<IChannelSink*>(sink);
            return true;
        }
        if (track->ParentCRC != 0)
        {
            EngineInstance const* inst = AnimEngineFindInstanceByName(root, track->ParentName.c_str());
            if (inst == INVALID_INSTANCE)
                inst = root;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *outAlready = mapped;
            if (mapped)
                return false;
            out->Instance = ToIndex(inst);
            out->Kind = BIND_KIND_OBJECT;
            out->Sink = static_cast<IChannelSink*>(sink);
            return true;
        }
        out->Instance = ToIndex(root);
        out->Kind = BIND_KIND_ROOT;
        out->Sink = static_cast<IChannelSink*>(sink);
        return sink != nullptr;
    }
} // namespace

// Deletes the channels that cannot be bound. The longest remaining one gives the playback time.
// Retail: 0x066124e0
void AnimPlayback::BindTracks(EngineInstance* root, void* sink, void* sinkContext)
{
    this->Root = root;
    LongestTyped = nullptr;
    float bestDuration = NO_ANIMATION_TIME;
    std::vector<CTypedChannel*>::iterator cursor = this->Typed.begin();
    // Advances with every channel, also with the removed ones.
    AnimTrack const* track = Name->Tracks.data();
    while (cursor != this->Typed.end())
    {
        ChannelBinding bind;
        bool already;
        CTypedChannel* typed = *cursor;
        if (BindTrackTarget(&bind, root, track, sink, sinkContext, &already) && typed != nullptr &&
            typed->BindMap(&bind, ToIndex(root)))
        {
            float duration = 0.0f;
            track->Channel->GetDuration(&duration);
            if (bestDuration < duration)
            {
                LongestTyped = typed;
                bestDuration = duration;
            }
            ++cursor;
        }
        else
        {
            if (!already)
            {
                if (track->ChildCRC != 0)
                {
                    char message[0x2000];
                    FormatToBuffer(message, "%s failed to map JOINT (parent: %s, child: %s) channel",
                                   Name->Name.c_str(), track->ParentName.c_str(), track->ChildName.c_str());
                    FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
                }
                else if (track->ParentCRC != 0)
                {
                    char message[0x2000];
                    FormatToBuffer(message, "%s failed to map OBJECT (%s) channel",
                                   Name->Name.c_str(), track->ParentName.c_str());
                    FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, message);
                }
            }
            delete typed;
            cursor = this->Typed.erase(cursor);
        }
        ++track;
    }
}

// Helpers local to this file.
namespace
{
    // Rebinds every channel, also after one of them fails.
    unsigned long PlaybackBindAll(AnimPlayback const* playback, const ChannelPlayHeader* header,
                                  unsigned long result)
    {
        for (CTypedChannel* typed : playback->Typed)
        {
            if (typed->TryBindIfTimeValid(header) == 0)
                result = ANIM_FAILED;
        }
        return result;
    }

    // Returns 1 when the channels differ in duration, 0 otherwise.
    unsigned long PlaybackDurationsDiffer(AnimPlayback const* playback)
    {
        unsigned long result = 0;
        float first = NO_ANIMATION_TIME;
        for (CTypedChannel const* typed : playback->Typed)
        {
            if (first < 0.0f)
                typed->Archetype->GetDuration(&first);
            else
            {
                float duration = 0.0f;
                typed->Archetype->GetDuration(&duration);
                if (first != duration)
                    result = 1;
            }
        }
        return result;
    }
} // namespace

// Retail: 0x066126e0
unsigned long AnimPlayback::Start(unsigned long flags, float start, float speed,
                                       float blendDuration, float scale,
                                       float translationScale, const ::Transform* transform)
{
    const long sign = (flags & PLAY_FLAG_REVERSE) == 0 ? 1 : -1;
    const float rate = (float)(std::fabs((double)speed) * (double)sign);
    ChannelPlayHeader header;
    header.StartTime = start;
    header.LoopFlags = flags & CHANNEL_LOOP_FLAGS_MASK;
    header.Rate = rate;
    header.BlendDuration = blendDuration;
    header.Scale = scale;
    header.TranslationScale = translationScale;
    header.PlayTransform = transform;
    unsigned long result = 0;
    if ((flags & PLAY_FLAG_REVERSE) != 0 && Typed.size() != 0)
        result = PlaybackDurationsDiffer(this);
    return PlaybackBindAll(this, &header, result);
}

// Rebinds every channel with the play state of the longest one, at its current time.
// Retail: 0x066127e0
unsigned long AnimPlayback::Resume()
{
    if (LongestTyped == nullptr)
    {
        ReportNoBoundChannel(this);
        return ANIM_FAILED;
    }
    CTypedChannel const* longest = LongestTyped;
    ChannelPlayHeader header;
    header.StartTime = CHANNEL_TIME_RESUME;
    header.LoopFlags = longest->LoopFlags & CHANNEL_LOOP_FLAGS_MASK;
    header.Rate = longest->Rate;
    header.BlendDuration = 0.0f;
    header.Scale = longest->Scale;
    header.TranslationScale = longest->TranslationScale;
    header.PlayTransform = nullptr;
    return PlaybackBindAll(this, &header, 0);
}

// The play bit is cleared before the pose is applied, unlike in CAnimationObject::Stop.
// Retail: 0x066128f0
void AnimPlayback::Stop()
{
    for (CTypedChannel* typed : Typed)
    {
        typed->StopPlaying();
        typed->ApplyFromArchetype();
    }
}

// Retail: 0x06612920
void AnimPlayback::Apply()
{
    for (CTypedChannel* typed : Typed)
        typed->ApplyFromArchetype();
}

// Joint and object channels match by instance, root channels by sink.
// Retail: 0x06612940
CTypedChannel* AnimPlayback::FindTypedByBinding(const ChannelBinding* binding)
{
    for (CTypedChannel* typed : Typed)
    {
        const ChannelBinding* desc = typed->BindDesc();
        if (desc->Kind != binding->Kind)
            continue;
        if (desc->Kind == BIND_KIND_ROOT ? desc->Sink == binding->Sink : desc->Instance == binding->Instance)
            return typed;
    }
    return INVALID_TYPED_CHANNEL;
}

// Retail: 0x066129c0
void AnimPlayback::SetTime(float time)
{
    for (CTypedChannel* typed : Typed)
        typed->SetTime(time);
}

// The current time of the longest channel, or -1 without one. Not a duration.
// Retail: 0x066129f0
float AnimPlayback::CurrentTime()
{
    if (LongestTyped == nullptr)
    {
        ReportNoBoundChannel(this);
        return NO_ANIMATION_TIME;
    }
    return LongestTyped->Time;
}

// Excludes the instance from later track binding. A repeated registration succeeds.
unsigned long RegisterAnimHandle(unsigned long key)
{
    if ((InstanceIndex)key == INVALID_INSTANCE_INDEX)
        return ANIM_FAILED;
    s_AnimHandles.insert(key);
    return 0;
}

void UnregisterAnimHandle(unsigned long key)
{
    s_AnimHandles.erase(key);
}

void ClearAnimHandles()
{
    s_AnimHandles.clear();
}

// Retail: 0x06612a00
void AnimPlayback::FreeChannels()
{
    for (CTypedChannel* typed : Typed)
        delete typed;
    Typed.clear();
    LongestTyped = nullptr;
}

// Retail: 0x06612d20
unsigned long DACOM_API CAnimScript::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Retail: 0x06612d30
unsigned long DACOM_API CAnimScript::Release()
{
    m_RefCount -= 1;
    const unsigned long left = m_RefCount;
    if (left != 0)
        return left;
    delete this;
    return 0;
}
