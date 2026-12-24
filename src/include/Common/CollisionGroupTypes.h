// The collision group types of ships and solars: their names and the voice lines for damage and
// destruction, read from collision_groups.ini.
//
// Implemented in Archetypes/CollisionGroupTypes.cpp.
//
// Not in the original.

#pragma once

#include "Exports.h"

#include <vector>

// One damage_notification line.
struct CollisionGroupDamageNotification
{
    unsigned NNVoiceMsgID;    // CreateID of an NNVoice message
    float RelativeHealth;  // plays when the group falls below this share of its hit points, 0 to 1
};

// One [CollisionGroupType] section.
struct CollisionGroupType
{
    unsigned NicknameID;  // CreateID of the nickname, which ignores case
    int IDsName;
    std::vector<CollisionGroupDamageNotification> DamageNotifications;  // in file order
    unsigned DestructionNNVoiceMsgID;  // CreateID of an NNVoice message, 0: none
};

COMMON_API void __cdecl CollisionGroupTypesLoad(const char* path);
COMMON_API void __cdecl CollisionGroupTypesDestroy();

// Null for an unknown type.
COMMON_API const CollisionGroupType* __cdecl CollisionGroupTypeFind(unsigned nicknameID);
