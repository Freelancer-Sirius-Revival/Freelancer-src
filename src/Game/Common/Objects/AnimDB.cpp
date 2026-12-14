// AnimDB: the registry of animation channels that Common ticks every frame.
//
// Two collections share one value type, AnimSub: the CVChannel list, and the playback id map
// with unique keys (Add(int) stops when the id is already present). The sub-lists hold the
// CObject of each engine instance. CVChannel is declared in AnimDB.h.
//
// Retail: Common.dll, namespace AnimDB.

#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"  // IVP_Controller_Golem (through ivp_controller.h), PhySys::GetCurrentTime
#include "ivp_physics/ivp_core.h"  // ::IVP_Time, GetCurrentTime's return type
#include "Common/AnimDB.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <algorithm>
#include <list>
#include <map>
#include <vector>

namespace AnimDB {

// ============================================================================
// AnimSub -- the value type of both collections. Root is the root object of the resolved
// engine instance; Update() pushes the Members, with their child instances, into physics.
// ============================================================================

struct AnimSub
{
    CObject* Root = nullptr;
    std::list<CObject*> Members;
};

// ============================================================================
// AnimEntry -- node of the circular CVChannel list.
// ============================================================================

struct AnimEntry
{
    AnimEntry* Next;
    AnimEntry* Prev;
    CVChannel* Channel;
    AnimSub Sub;
};

// ============================================================================
// The playback id map.
// ============================================================================

using PlayMap = std::map<int, AnimSub>;

// ============================================================================
// CObject fields AnimDB::Update reads.
// ============================================================================

static_assert(sizeof(CObject) == 0x9c, "CObject sizeof 0x9c -- every offset in CObject::LayoutCheck is inside it");

static int GetTransformMode(CObject const* obj)
{
    return obj->PhysicsControlMode;
}

static IVP_Controller* GetGolemController(CObject const* obj)
{
    return obj->GolemController;
}

// ============================================================================
// Global state
// ============================================================================

static AnimEntry* s_VChannelSentinel = nullptr;
static int s_VChannelCount = 0;

static PlayMap s_PlayMap;

static AnimEntry* s_FreeList = nullptr;
static int s_FreeCount = 0;

// ============================================================================
// Internal helpers
// ============================================================================

// Reuse a live entry from the pool when possible. Its member list has already been cleared.
// Retail: 0x0627f210
static AnimEntry* AllocEntry()
{
    AnimEntry* entry;
    if (s_FreeList != nullptr)
    {
        entry = s_FreeList;
        s_FreeList = s_FreeList->Next;
        s_FreeCount--;
    }
    else
    {
        entry = new AnimEntry();
    }
    entry->Next = nullptr;
    entry->Prev = nullptr;
    entry->Channel = nullptr;
    entry->Sub.Root = nullptr;
    entry->Sub.Members.clear();
    return entry;
}

static void FreeEntry(AnimEntry* entry)
{
    // No null test: every caller hands it a live node. The embedded sub-list is emptied
    // before the node is recycled.
    entry->Sub.Members.clear();
    entry->Channel = nullptr;
    entry->Sub.Root = nullptr;
    if (s_FreeCount < 0x7FFFFFFF)
    {
        entry->Next = s_FreeList;
        s_FreeList = entry;
        s_FreeCount++;
    }
    else
    {
        delete entry;
    }
}

static void UnlinkVChannel(AnimEntry* entry)
{
    entry->Prev->Next = entry->Next;
    entry->Next->Prev = entry->Prev;
}

// Frees the recycled-node pool. Shutdown, the list constructor and the list destructor use it.
static void FlushFreeList()
{
    AnimEntry* cur = s_FreeList;
    while (cur != nullptr)
    {
        AnimEntry* next = cur->Next;
        delete cur;
        cur = next;
    }
    s_FreeList = nullptr;
    s_FreeCount = 0;
}

// How many live lists share the node pool. Only the global CVChannel list touches it, so it
// is 1 from DLL load until the list's destructor at exit drops it to 0 and drains the pool.
static int s_PoolListCount = 0;

// The CVChannel list object. Its static constructor creates the sentinel node; its destructor
// at exit frees every node and drains the pool.
struct FVChannelList
{
    // Retail: 0x0627d3b0
    FVChannelList()
    {
        // Two allocator copies are counted (the default-argument temporary and the list's own).
        s_PoolListCount += 2;

        AnimEntry* head;
        if (s_FreeList != nullptr)
        {
            head = s_FreeList;
            s_FreeList = head->Next;
            --s_FreeCount;
        }
        else
        {
            head = new AnimEntry();
        }

        head->Next = head;
        head->Prev = head;
        s_VChannelSentinel = head;
        s_VChannelCount = 0;

        // The temporary allocator dies; drain the pool at zero.
        if (--s_PoolListCount == 0)
            FlushFreeList();
    }

    // Retail: 0x0627e690
    ~FVChannelList()
    {
        AnimEntry* const head = s_VChannelSentinel;
        AnimEntry* node = head->Next;
        while (node != head)
        {
            AnimEntry* const next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            FreeEntry(node);
            --s_VChannelCount;
            node = next;
        }

        // The head goes back to the pool too.
        FreeEntry(head);

        s_VChannelSentinel = nullptr;
        s_VChannelCount = 0;

        if (--s_PoolListCount == 0)
            FlushFreeList();
    }
};

static FVChannelList s_VChannelList;

// ============================================================================
// Exported functions
// ============================================================================

// Drain the free list while keeping live channels and playbacks registered.
// Retail: 0x0627d470
void __cdecl Shutdown()
{
    FlushFreeList();
}

// Register a bound channel for one frame, ignoring duplicate pointers.
// Retail: 0x0627d4a0
void __cdecl Add(CVChannel* chan)
{
    // No null test on chan.
    AnimEntry* cur = s_VChannelSentinel->Next;
    while (cur != s_VChannelSentinel)
    {
        if (cur->Channel == chan)
            return;
        cur = cur->Next;
    }

    int chanID = chan->GetID();
    if (chanID == -1)
        return;  // Unbound channel, skip

    AnimEntry* entry = AllocEntry();
    entry->Next = s_VChannelSentinel;
    entry->Prev = s_VChannelSentinel->Prev;
    s_VChannelSentinel->Prev->Next = entry;
    s_VChannelSentinel->Prev = entry;
    s_VChannelCount++;

    entry->Channel = chan;

    // As in the original, GetID() is called three times and neither the engine nor the user
    // data is tested.
    CObject* const instObj = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(chan->GetID()));
    entry->Sub.Root = GetRoot(instObj);

    if (instObj->GetIndex() == chan->GetID())
    {
        // The element is the engine instance's CObject, not the channel.
        entry->Sub.Members.push_back(instObj);
    }
}

// Remove the channel registration, leaving the channel itself with its owner.
// Retail: 0x0627d680
void __cdecl Rem(CVChannel const* chan)
{
    // Removes the first entry whose Channel is chan (pointer compare, no null test).
    AnimEntry* cur = s_VChannelSentinel->Next;
    while (cur != s_VChannelSentinel)
    {
        if (cur->Channel == chan)
        {
            UnlinkVChannel(cur);
            FreeEntry(cur);
            s_VChannelCount--;
            return;
        }
        cur = cur->Next;
    }
}

// The IAnimation2::EnumObjects callback that Add(int) passes. context is the std::vector; it
// always returns 1 so enumeration continues.
// Retail: 0x0627d700
static unsigned char __cdecl CollectChannel(void* channel, void* context)
{
    static_cast<std::vector<void*>*>(context)->push_back(channel);
    return 1;
}

// Collect the playback's instances once. The last resolved instance determines the root.
// Retail: 0x0627d8a0
COMMON_API void __cdecl Add(int playbackID)
{
    // No guards on the id, DALib::g_Anim / g_Channel / g_Engine or the resolved instance, as
    // in the original. An id already present is a no-op.
    std::pair<PlayMap::iterator, bool> const ins = s_PlayMap.try_emplace(playbackID);
    PlayMap::iterator const it = ins.first;
    if (!ins.second)
        return;
    AnimSub& entry = it->second;

    // The result of EnumObjects is ignored.
    std::vector<void*> channels;
    DALib::g_Anim->EnumObjects(&CollectChannel, (unsigned long)playbackID, &channels);

    // lastInstance is written before the instance index compare, so a non-matching instance
    // still counts as the last one resolved.
    CObject* lastInstance = nullptr;
    for (std::vector<void*>::const_iterator chanIt = channels.begin(); chanIt != channels.end(); ++chanIt)
    {
        ChannelBinding binding;
        DALib::g_Channel->GetBinding(&binding, (unsigned long)*chanIt);
        if (binding.Kind != BIND_KIND_JOINT)
            continue;
        CObject* const inst = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(binding.Instance));
        lastInstance = inst;
        if (inst->GetIndex() == binding.Instance)   // no null test
        {
            entry.Members.push_back(inst);
        }
    }

    if (lastInstance != nullptr)
    {
        entry.Root = GetRoot(lastInstance);
    }
    else
    {
        // No instance resolved: the entry just inserted is removed again.
        s_PlayMap.erase(it);
    }
}

// Retail: 0x0627dc80
COMMON_API void __cdecl Rem(int playbackID)
{
    std::pair<PlayMap::iterator, PlayMap::iterator> const range = s_PlayMap.equal_range(playbackID);
    s_PlayMap.erase(range.first, range.second);
}

// ============================================================================
// Update() helpers
// ============================================================================

// Linear find, append on a miss, find again after the insert. The scratch sets stay
// insertion-ordered vectors because that order is the phase C visiting order.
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

// Recursive scene-graph walk. A child with its own CObject (non-null and not obj)
// is added and becomes the current object; otherwise the walk recurses with obj. Either way it
// descends on the child's instance id, so instances without a CObject are still traversed.
// Retail: 0x0627e3b0
static void CollectInstanceChildren(CObject* obj, long instanceID, std::vector<CObject*>& objs)
{
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instanceID, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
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
        child = DALib::g_Engine->GetRelatedInstance(instanceID, RELATED_CHILDREN, child);
    }
}

// Advance animation before copying instance poses to physics. Channels expire each frame.
// Retail: 0x0627dda0
void __cdecl Update(float dt)
{
    // Phases, with three scratch sets (seenIDs instance ids, subs AnimSub* whose Root has a
    // body, objs CObject* to push into physics):
    //   A. Playback id map: MixerWalk each Root's instance id the first time it enters
    //      seenIDs; record physical Roots in subs.
    //   B. CVChannel list: Tick each channel, same seenIDs insert (no MixerWalk) and subs
    //      insert.
    //   C. Engine->UpdateInstance for every id in seenIDs.
    //   D. Every member of every subs entry, plus its engine child subtree, goes into objs.
    //   E. Push each objs object's transform into physics by PhysicsControlMode.
    //   F. Clear the CVChannel list: Add(CVChannel*) registration is per frame.
    //   G. Erase every map entry for which FilterObjects(key) is non-zero.
    // As in the original, there is no early-out and no null check on Root, the members,
    // DALib::g_Anim, DALib::g_Engine or the math singleton.

    std::vector<int> seenIDs;
    std::vector<AnimSub*> subs;

    // ---- Phase A ----------------------------------------------------------
    for (PlayMap::iterator it = s_PlayMap.begin(); it != s_PlayMap.end(); ++it)
    {
        AnimSub& sub = it->second;
        int const instanceID = sub.Root->GetIndex();
        if (InsertUnique(seenIDs, instanceID).second)
        {
            // EngBase.h calls the parameter playbackID, but the root's engine instance id is
            // passed, not the map key.
            DALib::g_Anim->MixerWalk((unsigned long)instanceID, dt);
        }
        if (sub.Root->BodyPtr != nullptr)
            subs.push_back(&sub);
    }

    // ---- Phase B ----------------------------------------------------------
    // The head always exists (static FVChannelList).
    for (AnimEntry* cur = s_VChannelSentinel->Next; cur != s_VChannelSentinel; cur = cur->Next)
    {
        cur->Channel->Tick(dt);
        // Result discarded; the insert keeps phase C from updating an instance twice.
        InsertUnique(seenIDs, (int)cur->Sub.Root->GetIndex());
        if (cur->Sub.Root->BodyPtr != nullptr)
            subs.push_back(&cur->Sub);
    }

    // ---- Phase C ----------------------------------------------------------
    for (std::vector<int>::const_iterator it = seenIDs.begin(); it != seenIDs.end(); ++it)
        DALib::g_Engine->UpdateInstance(*it, 0, nullptr);

    // ---- Phase D ----------------------------------------------------------
    std::vector<CObject*> objs;
    for (std::vector<AnimSub*>::const_iterator subIt = subs.begin(); subIt != subs.end(); ++subIt)
    {
        AnimSub const& sub = **subIt;
        for (std::list<CObject*>::const_iterator memberIt = sub.Members.begin();
             memberIt != sub.Members.end(); ++memberIt)
        {
            CObject* const member = *memberIt;
            InsertUnique(objs, member);
            CollectInstanceChildren(member, member->GetIndex(), objs);
        }
    }

    // ---- Phase E ----------------------------------------------------------
    for (std::vector<CObject*>::const_iterator it = objs.begin(); it != objs.end(); ++it)
    {
        CObject* const obj = *it;
        int const mode = GetTransformMode(obj);
        if (mode == PhySys::ANIM_TECHNIQUE_GOLEM)
        {
            // Tell the golem controller "be here, at rest" with the live position,
            // IVP-ordered orientation and one PhySys time; the controller's own tick does the
            // blending.
            IVP_Controller_Golem* const golem =
                static_cast<IVP_Controller_Golem*>(GetGolemController(obj));
            if (golem == nullptr)
                continue;

            IVP_Time const now = PhySys::GetCurrentTime(obj->PhysicsSystemID);

            // Lazily cached singleton, no null test.
            CI3DMathEngine* const golemMath = Acquire3DMathEngine();

            // Same (W,X,Y,Z) -> (X,Y,Z,W) rotation as the ANIM_TECHNIQUE_MERGED branch.
            Quaternion golemQuat = {0.0f, 0.0f, 0.0f, 0.0f};
            golemMath->MatrixToQuaternion(golemQuat, obj->GetOrientation());
            IVP_U_Quat const golemIvpQuat = {golemQuat.x, golemQuat.y, golemQuat.z, golemQuat.w};

            Vector const golemZeroSpeed = {0.0f, 0.0f, 0.0f};

            golem->set_target_position(obj->GetPosition(), golemZeroSpeed, now);
            golem->set_target_quaternion(&golemIvpQuat, now, nullptr, 0.0f);
            continue;
        }
        if (mode != PhySys::ANIM_TECHNIQUE_MERGED)
            continue;

        Vector const pos = obj->GetPosition();

        // Lazily cached singleton, no null test.
        CI3DMathEngine* const math = Acquire3DMathEngine();

        Quaternion mathQuat = {0.0f, 0.0f, 0.0f, 0.0f};
        math->MatrixToQuaternion(mathQuat, obj->GetOrientation());

        // The components rotate by one place: Quaternion (W,X,Y,Z) becomes IVP's (X,Y,Z,W).
        IVP_U_Quat const ivpQuat = {mathQuat.x, mathQuat.y, mathQuat.z, mathQuat.w};

        // The original passes a fifth argument that BeamBodyToWorldPose never reads.
        PhySys::BeamBodyToWorldPose(nullptr, obj->BodyPtr, &ivpQuat, pos);
    }

    // ---- Phase F ----------------------------------------------------------
    {
        AnimEntry* cur = s_VChannelSentinel->Next;
        while (cur != s_VChannelSentinel)
        {
            AnimEntry* const next = cur->Next;  // FreeEntry overwrites cur->Next
            FreeEntry(cur);
            cur = next;
        }
        s_VChannelSentinel->Next = s_VChannelSentinel;
        s_VChannelSentinel->Prev = s_VChannelSentinel;
        s_VChannelCount = 0;
    }

    // ---- Phase G: FilterObjects with the map key --------------------------
    PlayMap::iterator playIt = s_PlayMap.begin();
    while (playIt != s_PlayMap.end())
    {
        if (DALib::g_Anim->FilterObjects(reinterpret_cast<void*>((intptr_t)playIt->first)) != 0)
            playIt = s_PlayMap.erase(playIt);
        else
            ++playIt;
    }
}

// Retail: 0x0627e480
unsigned int __cdecl Count()
{
    return (unsigned int)s_PlayMap.size() + (unsigned int)s_VChannelCount;
}

} // namespace AnimDB
