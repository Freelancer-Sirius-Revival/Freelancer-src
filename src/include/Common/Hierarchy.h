// Functions for the tree of engine instances. An instance of -1 is none.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "EngBase/IEngineInstance.h"

#include <vector>

struct CObject;

// The object of the topmost instance above obj. An object without an instance is its own root.
COMMON_API CObject* __cdecl GetRoot(CObject const* obj);
COMMON_API long __cdecl GetRoot(long inst);

// Also true if both are the same instance.
COMMON_API bool __cdecl IsDescendant(long parentInst, long childInst);

namespace Hierarchy
{
    // The number of steps from childInst up to parentInst, -1 if it is not above childInst.
    COMMON_API int __cdecl GetDepth(long parentInst, long childInst);
}
// In world space.
COMMON_API bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient);
// The hardpoint of an engine archetype, in the space of the part that carries it.
// retail: HardpointPositionA
COMMON_API bool __cdecl HardpointPositionLocal(ArchetypeIndex archetype, char const* hpName, Vector* outPos, Matrix* outOrient);
// The next child of instance after previous, or its first child. INVALID_INSTANCE_INDEX after the last
// one.
COMMON_API long __cdecl NextChildInstance(long instance, long previous = INVALID_INSTANCE_INDEX);
// The root first, then each child with its children.
COMMON_API void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context);
COMMON_API int __cdecl CompoundInstanceCount(long instance);

// In the order of CompoundInstanceAnalyze.
COMMON_API std::vector<long> __cdecl CompoundInstanceList(long instance);

// The first instance with this name, the root included, or -1. Without case.
COMMON_API long __cdecl CompoundInstanceFindFirstName(long instance, char const* name);

// As CompoundInstanceFindFirstName, but without the root. A null name is an empty one.
COMMON_API long __cdecl FindChild(long instance, char const* name);
