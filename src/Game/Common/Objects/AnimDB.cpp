// AnimDB.
//
// Retail: Common.dll, namespace AnimDB.

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "ivp_physics/ivp_core.h"
#include "Common/AnimDB.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <algorithm>
#include <list>
#include <map>
#include <vector>

namespace AnimDB
{

// The objects that an animation moves. Root is the topmost object of the instance tree, for a gun its
// ship. PlaybackRoot is the instance that plays the script, for a gun the gun itself.
struct AnimSub
{
    CObject* Root = nullptr;
    InstanceIndex PlaybackRoot = INVALID_INSTANCE_INDEX;
    std::list<CObject*> Members;
};

struct AnimEntry
{
    CVChannel* Channel = nullptr;
    AnimSub Sub;
};

using PlayMap = std::map<int, AnimSub>;

static int GetTransformMode(const CObject* obj)
{
    return obj->PhysicsControlMode;
}

static IVP_Controller* GetGolemController(const CObject* obj)
{
    return obj->GolemController;
}

static std::list<AnimEntry> s_VChannels;

static PlayMap s_PlayMap;

// Retail: 0x0627d4a0
void __cdecl Add(CVChannel* chan)
{
    for (const AnimEntry& entry : s_VChannels)
    {
        if (entry.Channel == chan)
            return;
    }

    int chanID = chan->GetID();
    if (chanID == INVALID_INSTANCE_INDEX)
        return;

    AnimEntry& entry = s_VChannels.emplace_back();
    entry.Channel = chan;

    CObject* const instObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(chan->GetID()));
    entry.Sub.Root = GetRoot(instObj);

    if (instObj->GetIndex() == chan->GetID())
    {
        entry.Sub.Members.push_back(instObj);
    }
}

// Retail: 0x0627d680
void __cdecl Rem(const CVChannel* chan)
{
    const auto entry = std::find_if(s_VChannels.begin(), s_VChannels.end(),
                                    [chan](const AnimEntry& candidate) { return candidate.Channel == chan; });
    if (entry != s_VChannels.end())
        s_VChannels.erase(entry);
}

// Retail: 0x0627d700
static unsigned char __cdecl CollectChannel(void* channel, void* context)
{
    static_cast<std::vector<void*>*>(context)->push_back(channel);
    return 1;
}

// The root comes from the last instance of the script.
// Retail: 0x0627d8a0
COMMON_API void __cdecl Add(int playbackID)
{
    const std::pair<PlayMap::iterator, bool> ins = s_PlayMap.try_emplace(playbackID);
    const PlayMap::iterator it = ins.first;
    if (!ins.second)
        return;
    AnimSub& entry = it->second;

    std::vector<void*> channels;
    DALib::g_Anim->EnumObjects(&CollectChannel, (unsigned long)playbackID, &channels);

    const CObject* lastInstance = nullptr;
    for (const void* channel : channels)
    {
        ChannelBinding binding;
        DALib::g_Channel->GetBinding(&binding, (unsigned long)channel);
        if (binding.Kind != BIND_KIND_JOINT)
            continue;
        CObject* const inst = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(binding.Instance));
        lastInstance = inst;
        if (inst->GetIndex() == binding.Instance)
        {
            entry.Members.push_back(inst);
        }
    }

    if (lastInstance != nullptr)
    {
        entry.Root = GetRoot(lastInstance);
        entry.PlaybackRoot = DALib::g_Anim->GetPlaybackRoot((unsigned long)playbackID);
    }
    else
    {
        // A script without an instance is not registered.
        s_PlayMap.erase(it);
    }
}

// Retail: 0x0627dc80
COMMON_API void __cdecl Rem(int playbackID)
{
    const std::pair<PlayMap::iterator, PlayMap::iterator> range = s_PlayMap.equal_range(playbackID);
    s_PlayMap.erase(range.first, range.second);
}

// The order of insertion is the order in which physics gets the poses.
// Retail: 0x0627e7d0
template <typename T>
static std::pair<typename std::vector<T>::iterator, bool> InsertUnique(std::vector<T>& vec, T value)
{
    typename std::vector<T>::iterator it = std::find(vec.begin(), vec.end(), value);
    if (it != vec.end())
        return std::pair<typename std::vector<T>::iterator, bool>(it, false);
    vec.insert(vec.end(), 1, value);
    it = std::find(vec.begin(), vec.end(), value);
    return std::pair<typename std::vector<T>::iterator, bool>(it, true);
}

// All objects below the instance. An instance without an object does not end the walk.
// Retail: 0x0627e3b0
static void CollectInstanceChildren(const CObject* obj, long instanceID, std::vector<CObject*>& objs)
{
    for (long child = NextChildInstance(instanceID); child != INVALID_INSTANCE_INDEX; child = NextChildInstance(instanceID, child))
    {
        CObject* const childObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(child));
        if (childObj != nullptr && childObj != obj)
        {
            InsertUnique(objs, childObj);
            CollectInstanceChildren(childObj, child, objs);
        }
        else
        {
            CollectInstanceChildren(obj, child, objs);
        }
    }
}

// First all animations advance, then physics gets the new poses.
// Retail: 0x0627dda0
void __cdecl Update(float dt)
{
    // Physics needs only the objects whose root has a body. Each instance is advanced once per
    // frame. Freelancer 1.1 advances only the scripts of the topmost objects, and guns never move.
    std::vector<InstanceIndex> advanced;
    std::vector<int> seenIDs;
    std::vector<AnimSub*> subs;

    for (PlayMap::value_type& playback : s_PlayMap)
    {
        AnimSub& sub = playback.second;
        if (InsertUnique(advanced, sub.PlaybackRoot).second)
            DALib::g_Anim->MixerWalk((unsigned long)sub.PlaybackRoot, dt);
        InsertUnique(seenIDs, (int)sub.Root->GetIndex());
        if (sub.Root->BodyPtr != nullptr)
            subs.push_back(&sub);
    }

    for (AnimEntry& entry : s_VChannels)
    {
        entry.Channel->Tick(dt);
        InsertUnique(seenIDs, (int)entry.Sub.Root->GetIndex());
        if (entry.Sub.Root->BodyPtr != nullptr)
            subs.push_back(&entry.Sub);
    }

    for (const int instanceID : seenIDs)
        DALib::g_Engine->UpdateInstance(instanceID, 0, 0.0f);

    std::vector<CObject*> objs;
    for (const AnimSub* sub : subs)
    {
        for (CObject* member : sub->Members)
        {
            InsertUnique(objs, member);
            CollectInstanceChildren(member, member->GetIndex(), objs);
        }
    }

    for (const CObject* obj : objs)
    {
        const int mode = GetTransformMode(obj);
        if (mode == PhySys::ANIM_TECHNIQUE_GOLEM)
        {
            // The controller moves the body to this pose.
            IVP_Controller_Golem* const golem =
                static_cast<IVP_Controller_Golem*>(GetGolemController(obj));
            if (golem == nullptr)
                continue;

            const IVP_Time now = PhySys::GetCurrentTime(obj->PhysicsSystemID);

            const Quaternion golemQuat = MatrixToQuaternion(obj->GetOrientation());
            const IVP_U_Quat golemIvpQuat = {golemQuat.x, golemQuat.y, golemQuat.z, golemQuat.w};

            const Vector golemZeroSpeed = {0.0f, 0.0f, 0.0f};

            golem->set_target_position(obj->GetPosition(), golemZeroSpeed, now);
            golem->set_target_quaternion(&golemIvpQuat, now, nullptr, 0.0f);
            continue;
        }
        if (mode != PhySys::ANIM_TECHNIQUE_MERGED)
            continue;

        const Vector pos = obj->GetPosition();

        const Quaternion mathQuat = MatrixToQuaternion(obj->GetOrientation());

        // IVP has w as the last value.
        const IVP_U_Quat ivpQuat = {mathQuat.x, mathQuat.y, mathQuat.z, mathQuat.w};

        PhySys::BeamBodyToWorldPose(nullptr, obj->BodyPtr, &ivpQuat, pos);
    }

    // A channel is registered for one frame.
    s_VChannels.clear();

    PlayMap::iterator playIt = s_PlayMap.begin();
    while (playIt != s_PlayMap.end())
    {
        if (DALib::g_Anim->IsPlaybackFinished(playIt->first))
            playIt = s_PlayMap.erase(playIt);
        else
            ++playIt;
    }
}

// Retail: 0x0627e480
unsigned int __cdecl Count()
{
    return (unsigned int)s_PlayMap.size() + (unsigned int)s_VChannels.size();
}

} // namespace AnimDB
