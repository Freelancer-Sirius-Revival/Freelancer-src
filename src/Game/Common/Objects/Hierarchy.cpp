// Engine-instance helpers: the instance hierarchy and the hardpoints of an instance.
//
// Hierarchy::GetDepth, IsDescendant, GetRoot and FindChild, the CompoundInstance walkers,
// hardpoint queries (HardpointPosition, HardpointPositionLocal, HardpointToObject,
// NumHardpoints). Engine instance handles are long (InstanceIndex, -1 = none).
//
// FindHardpoint, FindHardpointOS and FindHardpointPS resolve a named hardpoint of an instance
// (the OS and PS forms also return its frame, in object space or in the space of the instance
// searched from); HardpointToWorld moves a frame into world space, and CHardpointSummary lists
// every hardpoint of an instance with its info.
//
// Retail: Common.dll.

#include "Common/Hardpoint.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstring>
#include <string.h>
#include <vector>

// Count parent links up to parentInst. Return -1 if the chain ends first.
// Retail: 0x0630e6d0
int __cdecl Hierarchy::GetDepth(long parentInst, long childInst)
{
    int depth = 0;
    while (childInst != INVALID_INSTANCE_INDEX)
    {
        if (childInst == parentInst)
            return depth;
        ++depth;
        childInst = DALib::g_Engine->GetInstanceParent(childInst);
    }
    return -1;
}

// A valid instance counts as its own descendant.
// Retail: 0x0630e710
bool __cdecl IsDescendant(long parentInst, long childInst)
{
    // The GetDepth walk, inline. A child of -1 is never a descendant, even of -1.
    int depth = 0;
    while (true)
    {
        if (childInst == INVALID_INSTANCE_INDEX)
        {
            depth = -1;
            break;
        }
        if (childInst == parentInst)
            break;
        ++depth;
        childInst = DALib::g_Engine->GetInstanceParent(childInst);
    }
    return depth != -1;
}

// Return the world pose using the instance that actually carries the hardpoint.
// Retail: 0x0630ef30
bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    long foundOn;
    HardpointInfo info;
    if (!FindHardpointOS(instance, hpName, foundOn, info))
        return false;

    const Vector* const instancePos = DALib::g_Engine->GetInstancePosition(foundOn);
    float const posX = instancePos->x;
    float const posY = instancePos->y;
    float const posZ = instancePos->z;
    Matrix const instanceOrient =
        *DALib::g_Engine->GetInstanceOrientation(foundOn);

    if (outPos != nullptr)
    {
        Vector const rotated = RotateVector(instanceOrient, info.Position);
        outPos->x = rotated.x + posX;
        outPos->y = rotated.y + posY;
        outPos->z = rotated.z + posZ;
    }
    if (outOrient != nullptr)
    {
        *outOrient = MultiplyMatrices(instanceOrient, info.Orient);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // Pass -1 for the first child. Returns -1 after the last child.
    long NextChildInstance(long instance, long previous)
    {
        return DALib::g_Engine->GetRelatedInstance(instance, RELATED_CHILDREN, previous);
    }
} // namespace

// Visit the root first, then each child subtree in engine order.
// Retail: 0x063034f0
void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context)
{
    callback(instance, context);
    long child = INVALID_INSTANCE_INDEX;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != INVALID_INSTANCE_INDEX)
            CompoundInstanceAnalyze(child, callback, context);
    } while (child != INVALID_INSTANCE_INDEX);
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06303550
    void __cdecl CompoundInstanceCountAnalyzeCallback(long /*Instance*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

// Retail: 0x06303560
int __cdecl CompoundInstanceCount(long instance)
{
    int count = 1;
    long child = INVALID_INSTANCE_INDEX;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != INVALID_INSTANCE_INDEX)
            CompoundInstanceAnalyze(child, CompoundInstanceCountAnalyzeCallback, &count);
    } while (child != INVALID_INSTANCE_INDEX);
    return count;
}

// Types and helpers local to this file.
namespace
{
    // GetInstanceName fills a NameKey whose first word is the name; null reads as "".
    // Retail: 0x063036d0
    bool __cdecl CompoundInstanceNameMatches(long instance, char const* name)
    {
        NameKey info = {nullptr, 0};
        NameKey* const result = DALib::g_Engine->GetInstanceName(&info, instance);
        char const* found = result->Name;
        if (found == nullptr)
            found = "";
        return CallDacomStricmp(found, name) == 0;
    }

    // CompoundInstanceFindFirstName's context.
    struct NameSearch
    {
        char const* Name;
        long Match;
    };

    // Retail: 0x063036a0
    void __cdecl MatchInstanceName(long instance, void* context)
    {
        NameSearch* const search = static_cast<NameSearch*>(context);
        if (search->Match == INVALID_INSTANCE_INDEX && CompoundInstanceNameMatches(instance, search->Name))
            search->Match = instance;
    }

    // Retail: 0x063035b0
    void __cdecl AppendInstance(long instance, void* context)
    {
        static_cast<std::vector<long>*>(context)->push_back(instance);
    }
} // namespace

// Retail: 0x063035c0
std::vector<long> __cdecl CompoundInstanceList(long instance)
{
    std::vector<long> instances;
    CompoundInstanceAnalyze(instance, AppendInstance, &instances);
    return instances;
}

// Search the root as well as its descendants, in the same order as CompoundInstanceList.
// Retail: 0x06303720
long __cdecl CompoundInstanceFindFirstName(long instance, char const* name)
{
    NameSearch search = {name, INVALID_INSTANCE_INDEX};
    CompoundInstanceAnalyze(instance, MatchInstanceName, &search);
    return search.Match;
}

// Depth-first search for the first descendant named name (CRT _stricmp, null name read as
// ""). found is tested at the top of the loop, so after a successful recursive find one more
// sibling is fetched before returning.
// Retail: 0x0630e750
long __cdecl FindChild(long instance, char const* name)
{
    long found = INVALID_INSTANCE_INDEX;
    long child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    if (child == INVALID_INSTANCE_INDEX)
        return found;

    do
    {
        if (found != INVALID_INSTANCE_INDEX)
            return found;
        NameKey info = {nullptr, 0};
        char const* childName = DALib::g_Engine->GetInstanceName(&info, child)->Name;
        if (childName == nullptr)
            childName = "";
        if (_stricmp(childName, name) == 0)
            return child;
        found = FindChild(child, name);
        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_CHILDREN, child);
    } while (child != INVALID_INSTANCE_INDEX);
    return found;
}

// A CObject rides on its engine instance as the instance's user data (GetInstanceUserData).

// Retail: 0x0630e6a0
COMMON_API long __cdecl GetRoot(long inst)
{
    long parentInst;
    do
    {
        parentInst = inst;
        inst = DALib::g_Engine->GetInstanceParent(parentInst);
    } while (inst != INVALID_INSTANCE_INDEX);
    return parentInst;
}

// Return the root instance user data, or the object itself if it has no instance.
// Retail: 0x0630e660
COMMON_API CObject* __cdecl GetRoot(CObject const* obj)
{
    long inst = obj->GetIndex();
    if (inst == INVALID_INSTANCE_INDEX)
        return const_cast<CObject*>(obj);

    long parentInst;
    do
    {
        parentInst = inst;
        inst = DALib::g_Engine->GetInstanceParent(parentInst);
    } while (inst != INVALID_INSTANCE_INDEX);
    return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(parentInst));
}

// Convert a world hardpoint frame to local coordinates in place.
// Retail: 0x0630ec40
COMMON_API void __cdecl HardpointToObject(long inst, HardpointInfo& info)
{
    Transform world;
    world.rotation = info.Orient;
    world.translation = info.Position;

    Transform const* const instXform =
        DALib::g_Engine->GetInstanceTransform(inst);

    Vector const rotated = InverseRotateVector(instXform->rotation, instXform->translation);
    Matrix const& r = instXform->rotation;
    Transform inverse;
    inverse.rotation = Matrix(r.e[0][0], r.e[1][0], r.e[2][0],
                              r.e[0][1], r.e[1][1], r.e[2][1],
                              r.e[0][2], r.e[1][2], r.e[2][2]);
    inverse.translation.x = -rotated.x;
    inverse.translation.y = -rotated.y;
    inverse.translation.z = -rotated.z;

    Transform const local = MultiplyTransforms(inverse, world);
    info.Position = local.translation;
    info.Orient = local.rotation;
}

// Helpers local to this file.
namespace
{
    // Counts hardpoints for EnumerateHardpoints, with the hardpoint callback's signature.
    void __cdecl NumHardpointsCountCallback(char const* /*Name*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

// Retail: 0x0630f070
COMMON_API int __cdecl NumHardpoints(long inst, bool includeDescendants)
{
    // The archetype handle is released at once but stays a valid lookup key.
    int count = 0;
    auto const countHardpointsOn = [&](long handle)
    {
        const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(handle);
        DALib::g_Engine->ReleaseHandle(arch);
        DALib::g_Hardpoint->EnumerateHardpoints(&NumHardpointsCountCallback, arch, &count);
    };

    countHardpointsOn(inst);

    if (!includeDescendants)
        return count;

    for (InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
             inst, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
         child != INVALID_INSTANCE_INDEX;
         child = DALib::g_Engine->GetRelatedInstance(inst, RELATED_DESCENDANTS, child))
    {
        countHardpointsOn(child);
    }

    return count;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x0630e7f0
    int __cdecl AppendArchetypeChild(ArchetypeIndex /*parent*/, ArchetypeIndex child, int /*joint*/, void* context)
    {
        static_cast<std::vector<ArchetypeIndex>*>(context)->push_back(child);
        return 1; // go on enumerating
    }
} // namespace

// Search the archetype tree and return the frame local to the matching part.
// Retail: 0x0630eda0
bool __cdecl HardpointPositionLocal(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    if (DALib::g_Engine->IsCompoundArchetype(instance))
    {
        std::vector<ArchetypeIndex> children;
        DALib::g_Engine->EnumerateArchetypeChildren(instance, &AppendArchetypeChild, &children);
        for (ArchetypeIndex child : children)
        {
            if (HardpointPositionLocal(child, hpName, outPos, outOrient))
                return true;
        }
        return false;
    }

    NameKey key;
    key.Name = hpName;
    key.CRC = DACOM_CRC::GetCRC32(hpName);
    HardpointInfo info;
    if (!DALib::g_Hardpoint->GetHardpoint(instance, &key, &info))
        return false;
    if (outPos != nullptr)
        *outPos = info.Position;
    if (outOrient != nullptr)
        *outOrient = info.Orient;
    return true;
}

// Helpers local to this file.
namespace
{
    // The search shared by FindHardpoint and FindHardpointOS. Returns the
    // handle it matched on, which for a child hit is the child's, not handle.
    // Retail: 0x0630e870
    bool FindHardpointCore(long handle, char const* name, long* outHandle, HardpointInfo* outInfo)
    {
        IEngine* const engine = DALib::g_Engine;

        // The archetype (part) handle of the instance; -1 when there is none.
        const ArchetypeIndex part = engine->GetInstanceArchetype(handle);
        if (part == INVALID_ARCHETYPE_INDEX)
            return false;

        NameKey query;
        query.Name = name;
        query.CRC = DACOM_CRC::GetCRC32(name);

        bool const found = DALib::g_Hardpoint->GetHardpoint(part, &query, outInfo);

        // The part is released whether or not the name matched.
        engine->ReleaseHandle(part);

        if (found)
        {
            *outHandle = handle;
            return true;
        }

        long child = INVALID_INSTANCE_INDEX;
        while (true)
        {
            child = engine->GetRelatedInstance(handle, RELATED_CHILDREN, child);
            if (child == INVALID_INSTANCE_INDEX)
                return false;
            if (FindHardpointCore(child, name, outHandle, outInfo))
                return true;
        }
    }

    // The engine hands back the instance's transform: a 3x3 followed by a vector, which is a
    // Transform.
    Transform const* EngineGetTransform(long handle)
    {
        IEngine* const engine = DALib::g_Engine;
        return engine->GetInstanceTransform(handle);
    }
} // namespace

// Retail: 0x0630e940
bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle)
{
    // The info goes to an uninitialised scratch that is thrown away.
    HardpointInfo scratch;
    return FindHardpointCore(handle, name, &outHandle, &scratch);
}

// Return the frame in the local coordinates of the part that carries the hardpoint.
// Retail: 0x0630eb70
bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    return FindHardpointCore(handle, name, &outHandle, &outInfo);
}

// Return the matching instance handle but express the frame relative to the search root.
// Retail: 0x0630e960
bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    // A hardpoint on handle itself is returned in object space. Otherwise its frame is lifted
    // to world through the found instance's transform, then brought into handle's space with
    // the inverse of handle's transform built by hand (transposed rotation, minus the
    // transposed-rotated translation).
    if (!FindHardpointCore(handle, name, &outHandle, &outInfo))
        return false;
    if (outHandle == handle)
        return true;

    Transform local;
    local.rotation = outInfo.Orient;
    local.translation = outInfo.Position;

    Transform const* const found = EngineGetTransform(outHandle);
    Transform const world = MultiplyTransforms(*found, local);
    outInfo.Position = world.translation;
    outInfo.Orient = world.rotation;
    local = world;

    Transform const* const space = EngineGetTransform(handle);
    Vector const rotated = InverseRotateVector(space->rotation, space->translation);
    Vector negRotated;
    Vec3Assign(&negRotated, -rotated.x, -rotated.y, -rotated.z);
    Matrix const& r = space->rotation;
    Matrix const transposed(r.e[0][0], r.e[1][0], r.e[2][0],
                            r.e[0][1], r.e[1][1], r.e[2][1],
                            r.e[0][2], r.e[1][2], r.e[2][2]);
    Transform inverse;
    inverse.rotation = transposed;
    inverse.translation = negRotated;

    Transform const result = MultiplyTransforms(inverse, local);
    outInfo.Position = result.translation;
    outInfo.Orient = result.rotation;
    return true;
}

// Retail: 0x0630eba0
void __cdecl HardpointToWorld(long handle, HardpointInfo& info)
{
    Transform const* const parent = EngineGetTransform(handle);

    Transform local;
    local.rotation = info.Orient;
    local.translation = info.Position;

    Transform const world = MultiplyTransforms(*parent, local);
    info.Position = world.translation;
    info.Orient = world.rotation;
}

// ---------------------------------------------------------------------------
// CHardpointSummary
// ---------------------------------------------------------------------------

// Retail: 0x063345c0
CHardpointSummary::CHardpointSummary()
{
}

// Retail: 0x063345f0
CHardpointSummary::~CHardpointSummary()
{
}

// Retail: 0x06334680
void CHardpointSummary::Clear()
{
    m_Entries.clear();
}

int CHardpointSummary::GetCount() const
{
    return (int)m_Entries.size();
}

// Unchecked.
// Retail: 0x063346f0
char const* CHardpointSummary::GetName(int index) const
{
    return m_Entries[index].Name.c_str();
}

// Unchecked.
// Retail: 0x06334700
HardpointInfo const& CHardpointSummary::GetInfo(int index) const
{
    return m_Entries[index].Info;
}

// Unchecked.
// Retail: 0x06334710
long CHardpointSummary::GetInstance(int index) const
{
    return m_Entries[index].Instance;
}

// The last match wins; NO_HARDPOINT when none.
// Retail: 0x06334720
int CHardpointSummary::FindName(char const* name) const
{
    for (int index = GetCount() - 1; index >= 0; --index)
    {
        if (_stricmp(GetName(index), name) == 0)
            return index;
    }
    return NO_HARDPOINT;
}

// Retail: 0x06334770
long CHardpointSummary::FindNameInstance(char const* name) const
{
    int const index = FindName(name);
    return index != NO_HARDPOINT ? GetInstance(index) : INVALID_INSTANCE_INDEX;
}

// Null when no hardpoint has the name.
// Retail: 0x063347c0
HardpointInfo const* CHardpointSummary::GetInfoByName(char const* name) const
{
    int const index = FindName(name);
    return index != NO_HARDPOINT ? &GetInfo(index) : nullptr;
}

// What the walk of AnalyzeInstance hands to its callbacks: the entries to fill and the part whose
// hardpoints are being enumerated.
struct CHardpointSummary::FillContext
{
    std::vector<Entry>* Entries;
    long Instance;
    ArchetypeIndex Part;
};

// Retail: 0x06334880
void CHardpointSummary::FillHardpointNameCallback(char const* name, void* context)
{
    FillContext const* const fill = static_cast<FillContext const*>(context);

    // The info stays zeroed when the part does not answer for the name.
    Entry entry = {};
    entry.Name = name;
    entry.Instance = fill->Instance;

    NameKey query;
    query.Name = name;
    query.CRC = DACOM_CRC::GetCRC32(name);
    HardpointInfo found;
    if (DALib::g_Hardpoint->GetHardpoint(fill->Part, &query, &found))
        entry.Info = found;

    fill->Entries->push_back(entry);
}

// Retail: 0x06334900
void CHardpointSummary::FillHardpointsCallback(long instance, void* context)
{
    const ArchetypeIndex part = DALib::g_Engine->GetInstanceArchetype(instance);
    FillContext* const fill = static_cast<FillContext*>(context);
    fill->Instance = instance;
    fill->Part = part;
    DALib::g_Hardpoint->EnumerateHardpoints(&FillHardpointNameCallback, part, context);
    DALib::g_Engine->ReleaseHandle(part);
}

// Lists the hardpoints of the instance and of every part below it, replacing the previous list.
// Retail: 0x06334970
int CHardpointSummary::AnalyzeInstance(long instance)
{
    Clear();

    if (instance != INVALID_INSTANCE_INDEX)
    {
        FillContext fill = {&m_Entries, INVALID_INSTANCE_INDEX, INVALID_ARCHETYPE_INDEX};
        CompoundInstanceAnalyze(instance, FillHardpointsCallback, &fill);
    }
    return GetCount();
}

// Invalidate instance handles while retaining names and hardpoint frames.
// Retail: 0x06334a60
void CHardpointSummary::ExpireInstance()
{
    for (Entry& entry : m_Entries)
        entry.Instance = INVALID_INSTANCE_INDEX;
}
