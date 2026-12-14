// Animation scripts and playbacks: loading a channel node into a track, CAnimScript, and
// AnimPlayback, which filters and evaluates typed channels.
//
// Retail: EngBase.dll, Src\EngBase\Anim\Anim.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/BitCast.h"
#include "Decomp/TextOrEmpty.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <set>
#include <string>


// Helpers local to this file.
namespace
{
    // From itself, then its descendants through IEngine GetRelatedInstance.
    // Retail: 0x06611190
    EngineInstance* AnimEngineFindInstanceByName(EngineInstance* from, const char* name)
    {
        ArchetypeName out;
        const char* text = g_AnimEngine->GetInstanceName(&out, (InstanceIndex)from)->Name;
        if (text == nullptr)
            text = "";
        if (std::strcmp(text, name) == 0)
            return from;
        EngineInstance* cursor = reinterpret_cast<EngineInstance*>(g_AnimEngine->GetRelatedInstance(
            (InstanceIndex)from, RELATED_DESCENDANTS, (InstanceIndex)INVALID_INSTANCE));
        while (cursor != INVALID_INSTANCE)
        {
            text = g_AnimEngine->GetInstanceName(&out, (InstanceIndex)cursor)->Name;
            if (text == nullptr)
                text = "";
            if (std::strcmp(text, name) == 0)
                return cursor;
            cursor = reinterpret_cast<EngineInstance*>(g_AnimEngine->GetRelatedInstance(
                (InstanceIndex)from, RELATED_DESCENDANTS, (InstanceIndex)cursor));
        }
        return INVALID_INSTANCE;
    }

    // The track owns the allocated name. If the file cannot be opened, hash the
    // previous value of *out instead.
    // Retail: 0x06611290
    unsigned long ReadUTFNameCRC(IFileSystem* fileSystem, const char* name, char** out)
    {
        IFileSystem* fs = fileSystem;
        FileSystemDesc desc;
        desc.Init(name, NAME_FILE_SYSTEM);
        const int handle = fs->OpenByDesc(&desc);
        if (handle != -1)
        {
            const unsigned long size = fs->GetSize((unsigned long)handle, 0);
            *out = (char*)(std::malloc(size));
            unsigned long bytesRead = 0;
            fs->Read((unsigned long)handle, *out, size, &bytesRead, 0);
            fs->CloseFile((unsigned long)handle);
        }
        return DACOM_CRC::GetCRC32(*out);
    }
} // namespace

// Replace the track's archetype only if the Channel node opens.
// Retail: 0x06611350
void AnimTrack::LoadChannelNode(IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(NAME_CHANNEL) == 0)
        return;
    if (Channel != nullptr)
    {
        Channel->Release();
        Channel = nullptr;
    }
    ComponentDesc desc;
    desc.Size = AGG_DESC_SIZE_CHANNEL_ARCHETYPE;
    desc.InterfaceName = NAME_CHANNEL_ARCHETYPE;
    ICOManager* dacom = DACOM_Acquire();
    if (dacom->CreateInstance(&desc,
                              (void**)(&Channel)) == 0)
        Channel->Load(fileSystem);
    fileSystem->OpenNode(NAME_PARENT_DOT);
}

// Retail: 0x066113c0
AnimNameEntry::~AnimNameEntry()
{
    std::free(Name);
    std::vector<AnimTrack>().swap(Tracks);
    if (LongestChannel != nullptr)
    {
        LongestChannel->Release();
        LongestChannel = nullptr;
    }
}

// Variables local to this file.
namespace
{
    unsigned long s_JointMapLength = 0;
    unsigned long s_ObjectMapLength = 0;
    unsigned long s_EventMapLength = 0;
} // namespace

// Retain the longest channel for duration queries. The first channel wins ties.
// Retail: 0x06611440
void AnimNameEntry::LoadScriptMaps(const char* scriptName, IFileSystem* fileSystem)
{
    this->Name = _strdup(scriptName);
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(NAME_STAR,
                                      &findData);
    if (findHandle == -1)
        return;
    float bestDuration = -1.0f;
    do
    {
        if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            if (std::strcmp(findData.cFileName, NAME_ROOT_HEIGHT) != 0)
                continue;
            FileSystemDesc desc;
            desc.Init(findData.cFileName, NAME_FILE_SYSTEM);
            desc.FindHandle = (unsigned long)findHandle;
            const int handle = fileSystem->OpenByDesc(&desc);
            if (handle == -1)
                continue;
            unsigned long bytesRead = 0;
            fileSystem->Read((unsigned long)handle, &RootHeight, 4, &bytesRead, 0);
            fileSystem->CloseFile((unsigned long)handle);
            HasRootHeight = 1;
            continue;
        }
        if (findData.cFileName[0] == '.')
            continue;
        FileSystemDesc desc;
        desc.Init(findData.cFileName, NAME_FILE_SYSTEM);
        desc.FindHandle = (unsigned long)findHandle;
        IFileSystem* mapFs = nullptr;
        fileSystem->CreateInstance(&desc, (void**)&mapFs);
        if (std::strncmp(findData.cFileName, NAME_EVENT_MAP, s_EventMapLength) != 0)
        {
            Tracks.resize(Tracks.size() + 1, AnimTrack());
            AnimTrack* track = &Tracks.back();
            if (std::strncmp(findData.cFileName, NAME_JOINT_MAP, s_JointMapLength) == 0)
            {
                track->ParentCRC = ReadUTFNameCRC(mapFs, NAME_PARENT_NAME, &track->ParentName);
                track->ChildCRC = ReadUTFNameCRC(mapFs, NAME_CHILD_NAME, &track->ChildName);
                track->LoadChannelNode(mapFs);
            }
            else if (std::strncmp(findData.cFileName, NAME_OBJECT_MAP, s_ObjectMapLength) == 0)
            {
                track->ParentCRC = ReadUTFNameCRC(mapFs, NAME_PARENT_NAME, &track->ParentName);
                track->LoadChannelNode(mapFs);
            }
            // Unreachable under the outer "Event map" test, so event maps are never loaded, as in
            // the original.
            else if (std::strncmp(findData.cFileName, NAME_EVENT_MAP, s_EventMapLength) == 0)
            {
                track->LoadChannelNode(mapFs);
            }
            if (track->Channel != nullptr)
            {
                float duration;
                track->Channel->GetDuration(&duration);
                if (bestDuration < duration)
                {
                    if (LongestChannel != nullptr)
                    {
                        LongestChannel->Release();
                        LongestChannel = nullptr;
                    }
                    LongestChannel = track->Channel;
                    LongestChannel->AddRef();
                    bestDuration = duration;
                }
            }
        }
        if (mapFs != nullptr)
            mapFs->Release();
    } while (fileSystem->FindNext((unsigned long)findHandle,
                        &findData) != 0);
    fileSystem->GetFileSystemError();
    fileSystem->FindClose((unsigned long)findHandle);
}

// Helpers local to this file.
namespace
{
    AnimNameEntry* InsertAnimName(CAnimScript* script, unsigned long crc)
    {
        return &script->Names[crc];
    }

    void StoreAnimMapNameLengths()
    {
        s_JointMapLength = (unsigned long)(std::strlen(NAME_JOINT_MAP));
        s_ObjectMapLength = (unsigned long)(std::strlen(NAME_OBJECT_MAP));
        s_EventMapLength = (unsigned long)(std::strlen(NAME_EVENT_MAP));
    }
} // namespace

unsigned long LoadAnimScriptNames(CAnimScript* script, IFileSystem* fileSystem)
{
    if (fileSystem->OpenNode(NAME_SCRIPT) == 0)
        return 0;
    StoreAnimMapNameLengths();
    WIN32_FIND_DATAA findData;
    const int findHandle = fileSystem->FindFirst(NAME_STAR,
                                      &findData);
    if (findHandle != -1)
    {
        do
        {
            if (findData.cFileName[0] == '.')
                continue;
            FileSystemDesc desc;
            desc.Init(findData.cFileName, NAME_FILE_SYSTEM);
            desc.FindHandle = (unsigned long)findHandle;
            IFileSystem* nestedFs = nullptr;
            fileSystem->CreateInstance(&desc, (void**)&nestedFs);
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                AnimNameEntry* entry =
                    InsertAnimName(script, DACOM_CRC::GetCRC32(findData.cFileName));
                entry->LoadScriptMaps(findData.cFileName, nestedFs);
            }
            if (nestedFs != nullptr)
                nestedFs->Release();
        } while (fileSystem->FindNext((unsigned long)findHandle,
                            &findData) != 0);
        fileSystem->GetFileSystemError();
        fileSystem->FindClose((unsigned long)findHandle);
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return 0;
}

// The source path the FDUMP warnings of LoadAnimScriptsByNameList, RemoveScriptNames and
// BindTracks report.
const char* const FDUMP_FILE_ANIM =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Anim\\Anim.cpp";

// Helpers local to this file.
namespace
{
    // A playback whose animation bound none of its channels to the object has no longest
    // channel to read the time or the play state from. Reported once per animation.
    void ReportNoBoundChannel(const AnimPlayback* playback)
    {
        static std::set<std::string> s_Reported;
        const char* const name = TextOrEmpty(playback->Name->Name);
        if (!s_Reported.insert(name).second)
            return;
        char message[0x200];
        _snprintf(message, sizeof(message),
                  "%s binds none of its channels to the object it plays on; the animation has no "
                  "time",
                  name);
        message[sizeof(message) - 1] = '\0';
        FdumpAt(FDUMP_ERROR, FDUMP_FILE_ANIM, __LINE__, message);
    }
} // namespace

AnimNameEntry* FindAnimName(CAnimScript* script, unsigned long crc)
{
    AnimNameMap::iterator it = script->Names.find(crc);
    if (it == script->Names.end())
        return nullptr;
    return &it->second;
}

// Skip names already loaded and stop the subset at the first null name.
unsigned long LoadAnimScriptsByNameList(CAnimScript* script, IFileSystem* fileSystem,
                                       const char** names, int count)
{
    if (fileSystem->OpenNode(NAME_SCRIPT) == 0)
        return 0;
    StoreAnimMapNameLengths();
    for (int index = 0; index < count; ++index)
    {
        const char* name = names[index];
        if (name == nullptr)
        {
            FdumpAt(FDUMP_WARNING, FDUMP_FILE_ANIM, 0x176,
                    "Null name in animation sub set. Aborting subset load.\n");
            break;
        }
        char message[0x2000];
        if ((fileSystem->GetPathAttributes(name) & FILE_ATTRIBUTE_DIRECTORY) == 0)
        {
            FormatFdumpText(message,"Unknown or old style animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, FDUMP_FILE_ANIM, 0x193, message);
            continue;
        }
        if (FindAnimName(script, DACOM_CRC::GetCRC32(name)) != nullptr)
            continue;
        FileSystemDesc desc;
        desc.Init(name, NAME_FILE_SYSTEM);
        IFileSystem* nestedFs = nullptr;
        if (fileSystem->CreateInstance(&desc, (void**)&nestedFs) == 0)
        {
            AnimNameEntry* entry = InsertAnimName(script, DACOM_CRC::GetCRC32(name));
            entry->LoadScriptMaps(name, nestedFs);
        }
        else
        {
            FormatFdumpText(message,"Failed to open animation \"%s\". Skipping.\n", name);
            FdumpAt(FDUMP_WARNING, FDUMP_FILE_ANIM, 0x189, message);
        }
        if (nestedFs != nullptr)
            nestedFs->Release();
    }
    fileSystem->OpenNode(NAME_PARENT_DOT);
    return 0;
}

// Create a stopped playback channel for each track, sharing its archetype.
// Retail: 0x06611f90
void AnimPlayback::CloneTypedChannels(AnimNameEntry* entry)
{
    Name = entry;
    this->Typed.resize(entry->Tracks.size(), nullptr);
    std::vector<CTypedChannel*>::iterator slot = this->Typed.begin();
    std::vector<AnimTrack>::iterator cursor = entry->Tracks.begin();
    while (cursor != entry->Tracks.end())
    {
        unsigned long type = 0;
        cursor->Channel->GetFlags(&type);
        CTypedChannel* typed = NewTypedChannelWithArchetype(type, cursor->Channel);
        typed->StopPlaying();
        *slot = typed;
        ++slot;
        ++cursor;
    }
}

// Return 1 if no non-base channel in this playback belongs to a mixer.
// Retail: 0x06612250
unsigned long AnimPlayback::FilterTyped(IChannel* filter)
{
    std::vector<CTypedChannel*>::iterator cursor = this->Typed.begin();
    while (cursor != this->Typed.end())
    {
        CTypedChannel* typed = *cursor;
        const unsigned long type = typed->GetType();
        if (type != TYPED_TYPE_BASE)
        {
            if (filter->InMixer((unsigned long)((size_t)typed)) != 0)
                return 0;
        }
        ++cursor;
    }
    return 1;
}

// Retail: 0x066122a0
unsigned long AnimPlayback::HasTyped(void* object)
{
    std::vector<CTypedChannel*>::iterator cursor = Typed.begin();
    while (cursor != Typed.end())
    {
        if (*cursor == object)
            return 1;
        ++cursor;
    }
    return 0;
}

// Use the first vector or position-quaternion channel in track order.
// Retail: 0x066122d0
unsigned long AnimPlayback::TouchMappedTyped(Vector* outPos, Vector* outSampledPos)
{
    std::vector<CTypedChannel*>::iterator cursor = this->Typed.begin();
    while (cursor != this->Typed.end())
    {
        CTypedChannel* typed = *cursor;
        const unsigned long type = typed->GetType();
        if ((type & TYPED_TYPE_VECTOR) != 0)
        {
            typed->TouchMapped(outPos, outSampledPos);
            return 1;
        }
        ++cursor;
    }
    return 0;
}

AnimHandleNode* g_AnimHandleHead = nullptr;

bool FindAnimHandle(unsigned long key)
{
    AnimHandleNode* node = g_AnimHandleHead;
    while (node != nullptr)
    {
        if (node->Key == key)
            return true;
        node = node->Next;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    // Match joints by child name and parent CRC. Object tracks fall back to the root.
    // Set already when a registered handle prevents binding.
    // Retail: 0x06612320
    unsigned char BindTrackTarget(ChannelBinding* out, EngineInstance* root, AnimTrack* track,
                                 void* sink, void* sinkContext, unsigned char* already)
    {
        *already = 0;
        if (root == INVALID_INSTANCE && sink == nullptr)
        {
            out->Kind = 0;
            out->Sink = nullptr;
            out->SinkContext = nullptr;
            out->Instance = 0;
            return 0;
        }
        out->SinkContext = sinkContext;
        if (track->ChildCRC != 0)
        {
            const char* childName = TextOrEmpty(track->ChildName);
            EngineInstance* inst = AnimEngineFindInstanceByName(root, childName);
            if (inst == INVALID_INSTANCE)
                return 0;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *already = mapped ? 1 : 0;
            if (mapped)
                return 0;
            EngineInstance* parent = reinterpret_cast<EngineInstance*>(g_AnimEngine->GetInstanceParent((InstanceIndex)inst));
            if (parent == INVALID_INSTANCE)
                return 0;
            ArchetypeName nameOut;
            if (track->ParentCRC != g_AnimEngine->GetInstanceName(&nameOut, (InstanceIndex)parent)->CRC)
                return 0;
            out->Kind = BIND_KIND_JOINT;
            out->Instance = (InstanceIndex)inst;
            out->Sink = static_cast<IChannelSink*>(sink);
            return 1;
        }
        if (track->ParentCRC != 0)
        {
            const char* parentName = TextOrEmpty(track->ParentName);
            EngineInstance* inst = AnimEngineFindInstanceByName(root, parentName);
            if (inst == INVALID_INSTANCE)
                inst = root;
            const bool mapped = FindAnimHandle((unsigned long)((size_t)inst));
            *already = mapped ? 1 : 0;
            if (mapped)
                return 0;
            out->Instance = (InstanceIndex)inst;
            out->Kind = BIND_KIND_OBJECT;
            out->Sink = static_cast<IChannelSink*>(sink);
            return 1;
        }
        out->Instance = (InstanceIndex)root;
        out->Kind = BIND_KIND_ROOT;
        out->Sink = static_cast<IChannelSink*>(sink);
        return sink != nullptr ? 1 : 0;
    }
} // namespace

// Discard unbound channels and use the longest surviving one for playback time.
// Retail: 0x066124e0
void AnimPlayback::BindTracks(EngineInstance* root, void* sink, void* sinkContext)
{
    this->Root = root;
    LongestTyped = nullptr;
    float bestDuration = -1.0f;
    if (this->Typed.empty())
        return;
    std::vector<CTypedChannel*>::iterator cursor = this->Typed.begin();
    // The track cursor walks Name->Tracks alongside, advancing once per iteration whether or
    // not the channel was kept.
    AnimTrack* track = Name->Tracks.data();
    while (cursor != this->Typed.end())
    {
        ChannelBinding bind;
        bind.Kind = BIND_KIND_ROOT;
        bind.Sink = nullptr;
        bind.SinkContext = nullptr;
        bind.Instance = INVALID_INSTANCE_INDEX;
        unsigned char already = 0;
        unsigned char bound = BindTrackTarget(&bind, root, track, sink, sinkContext, &already);
        if (bound != 0)
        {
            CTypedChannel* typed = *cursor;
            bound = (unsigned char)typed->BindMap(&bind, (InstanceIndex)root);
        }
        if (bound != 0)
        {
            float duration = 0.0f;
            track->Channel->GetDuration(&duration);
            if (bestDuration < duration)
            {
                LongestTyped = *cursor;
                bestDuration = duration;
            }
            ++cursor;
        }
        else
        {
            if (already == 0)
            {
                if (track->ChildCRC != 0)
                {
                    const char* parent = TextOrEmpty(track->ParentName);
                    const char* child = TextOrEmpty(track->ChildName);
                    char message[0x2000];
                    _snprintf(message, sizeof(message),
                              "%s failed to map JOINT (parent: %s, child: %s) channel",
                              Name->Name, parent, child);
                    message[sizeof(message) - 1] = '\0';
                    FdumpAt(FDUMP_WARNING, FDUMP_FILE_ANIM, 0x2F5, message);
                }
                else if (track->ParentCRC != 0)
                {
                    const char* parent = TextOrEmpty(track->ParentName);
                    char message[0x2000];
                    _snprintf(message, sizeof(message), "%s failed to map OBJECT (%s) channel",
                              Name->Name, parent);
                    message[sizeof(message) - 1] = '\0';
                    FdumpAt(FDUMP_WARNING, FDUMP_FILE_ANIM, 0x2FA, message);
                }
            }
            CTypedChannel* typed = *cursor;
            if (typed != nullptr)
            {
                typed->ReleaseArchetype();
                ::operator delete(typed); // Nonvirtual base: archetype released above, trivial tails.
            }
            cursor = this->Typed.erase(cursor);
        }
        ++track;
    }
}

// Helpers local to this file.
namespace
{
    // Rebind every channel with one play header (shared by EvalTyped and EvalStoredTyped).
    unsigned long PlaybackBindAll(AnimPlayback* playback, const ChannelPlayHeader* header,
                                  unsigned long result)
    {
        unsigned long index = 0;
        while (index < playback->Typed.size())
        {
            if ((playback->Typed[index]->TryBindIfTimeValid(header) & 0xFF) == 0)
                result = 0xFFFFFFFF;                                 // no break
            index += 1;
        }
        return result;
    }

    // Reverse playback requires compatible track durations.
    unsigned long PlaybackDurationsDiffer(AnimPlayback* playback)
    {
        unsigned long result = 0;
        float first = -1.0f;
        unsigned long index = 0;
        while (index < playback->Typed.size())
        {
            CTypedChannel* typed = playback->Typed[index];
            if (first < 0.0f)
                typed->Archetype->GetDuration(&first);
            else
            {
                float duration = 0.0f;
                typed->Archetype->GetDuration(&duration);
                if (!(first == duration))
                    result = 1;
            }
            index += 1;
        }
        return result;
    }
} // namespace

// Build the play header and bind every channel with it. The three float fields
// after Rate arrive as raw dwords and are stored bit for bit.
// Retail: 0x066126e0
unsigned long AnimPlayback::EvalTyped(unsigned long flags, float start, float speed,
                                       unsigned long blendDurationBits, unsigned long scaleBits,
                                       unsigned long translationScaleBits, const ::Transform* transform)
{
    const long sign = (flags & PLAY_FLAG_REVERSE) == 0 ? 1 : -1;
    const float rate = (float)(std::fabs((double)speed) * (double)sign);
    ChannelPlayHeader header;
    header.StartTime = start;
    header.LoopFlags = flags & CHANNEL_LOOP_FLAGS_MASK;
    header.Rate = rate;
    BitCopy(header.BlendDuration, blendDurationBits);
    BitCopy(header.Scale, scaleBits);
    BitCopy(header.TranslationScale, translationScaleBits);
    header.PlayTransform = transform;
    unsigned long result = 0;
    if ((flags & PLAY_FLAG_REVERSE) != 0 && Typed.size() != 0)
        result = PlaybackDurationsDiffer(this);
    return PlaybackBindAll(this, &header, result);
}

// Rebind every channel from the longest one's own state.
// Retail: 0x066127e0
unsigned long AnimPlayback::EvalStoredTyped()
{
    if (LongestTyped == nullptr)
    {
        ReportNoBoundChannel(this);
        return 0xFFFFFFFF;
    }
    CTypedChannel* longest = LongestTyped;
    ChannelPlayHeader header;
    header.StartTime = CHANNEL_TIME_RESUME;
    header.LoopFlags = longest->LoopFlags & CHANNEL_LOOP_FLAGS_MASK;
    header.Rate = longest->Rate;
    header.BlendDuration = 0.0f;
    BitCopy(header.Scale, longest->GetScaleBits()); // may hold a SetUser dword
    header.TranslationScale = longest->TranslationScale;
    header.PlayTransform = nullptr;
    return PlaybackBindAll(this, &header, 0);
}

// Clear the play bit first, then pose (unlike CAnimationChannelFacet::StopGraph).
// Retail: 0x066128f0
void AnimPlayback::StopTyped()
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->StopPlaying();
        typed->ApplyFromArchetype();
        index += 1;
    }
}

// Retail: 0x06612920
void AnimPlayback::ApplyTyped()
{
    unsigned long index = 0;
    while (index < Typed.size())
    {
        Typed[index]->ApplyFromArchetype();
        index += 1;
    }
}

// Match on the bind descriptor (CTypedChannel::BindOut). BIND_KIND_JOINT and BIND_KIND_OBJECT
// compare the instance, BIND_KIND_ROOT the sink; other kinds never match.
// Retail: 0x06612940
CTypedChannel* AnimPlayback::FindTypedByBinding(const ChannelBinding* binding)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        const ChannelBinding* desc = typed->BindDesc();
        if (desc->Kind == binding->Kind)
        {
            if (desc->Kind == BIND_KIND_JOINT || desc->Kind == BIND_KIND_OBJECT)
            {
                if (desc->Instance == binding->Instance)
                    return typed;
            }
            else if (desc->Kind == BIND_KIND_ROOT)
            {
                if (desc->Sink == binding->Sink)
                    return typed;
            }
        }
        index += 1;
    }
    return INVALID_TYPED_CHANNEL;
}

// Retail: 0x066129c0
void AnimPlayback::SetTypedTime(float time)
{
    unsigned long index = 0;
    while (index < this->Typed.size())
    {
        CTypedChannel* typed = this->Typed[index];
        typed->SetTime(time);
        index += 1;
    }
}

// The longest channel's current Time, despite the caller's name.
// Retail: 0x066129f0
float AnimPlayback::StoredDuration()
{
    // -1, the answer for an unknown playback.
    if (LongestTyped == nullptr)
    {
        ReportNoBoundChannel(this);
        return -1.0f;
    }
    return LongestTyped->Time;
}

// Exclude the instance from later track binding. Repeated registration succeeds.
unsigned long RegisterAnimHandle(unsigned long key)
{
    if (key == 0xFFFFFFFF)
        return 0xFFFFFFFF;
    if (FindAnimHandle(key))
        return 0;
    AnimHandleNode* node = static_cast<AnimHandleNode*>(std::calloc(1, sizeof(AnimHandleNode)));
    if (node == nullptr)
        return 0xFFFFFFFF;
    node->Key = key;
    node->Next = g_AnimHandleHead;
    g_AnimHandleHead = node;
    return 0;
}

void UnregisterAnimHandle(unsigned long key)
{
    AnimHandleNode* prev = nullptr;
    AnimHandleNode* node = g_AnimHandleHead;
    while (node != nullptr)
    {
        if (node->Key == key)
        {
            if (prev != nullptr)
                prev->Next = node->Next;
            else
                g_AnimHandleHead = node->Next;
            std::free(node);
            return;
        }
        prev = node;
        node = node->Next;
    }
}

// Retail: 0x06612a00
void AnimPlayback::FreeTyped()
{
    std::vector<CTypedChannel*>::iterator cursor = this->Typed.begin();
    while (cursor != this->Typed.end())
    {
        CTypedChannel* typed = *cursor;
        if (typed != nullptr)
        {
            typed->ReleaseArchetype();
            ::operator delete(typed); // Nonvirtual base: archetype released above, trivial tails.
        }
        ++cursor;
    }
    this->Typed.clear();
    LongestTyped = nullptr;
}

// Retail: 0x06612d20
unsigned long DACOM_API CAnimScript::AddRef()
{
    RefCount += 1;
    return RefCount;
}

// Retail: 0x06612d30
unsigned long DACOM_API CAnimScript::Release()
{
    RefCount -= 1;
    const unsigned long left = RefCount;
    if (left != 0)
        return left;
    delete this;
    return 0;
}

// Retail: 0x06612df0
unsigned long DACOM_API CAnimScript::RejectOperation(void* argA, void* argB)
{
    (void)argA;
    (void)argB;
    return 0xFFFFFFFF;
}

// Retail: 0x066131d0
AnimTrack::~AnimTrack()
{
    if (ParentName != nullptr)
        std::free(ParentName);
    if (ChildName != nullptr)
        std::free(ChildName);
    if (Channel != nullptr)
    {
        Channel->Release();
        Channel = nullptr;
    }
}

// Retail: 0x06613210
AnimTrack::AnimTrack(const AnimTrack& other)
    : Channel(other.Channel)
    , ParentCRC(other.ParentCRC)
    , ChildCRC(other.ChildCRC)
    , ParentName(nullptr)
    , ChildName(nullptr)
{
    if (Channel != nullptr)
        Channel->AddRef();
    if (other.ParentName != nullptr)
        ParentName = _strdup(other.ParentName);
    if (other.ChildName != nullptr)
        ChildName = _strdup(other.ChildName);
}
