// The collision group types, read from collision_groups.ini.
//
// The declarations are in CollisionGroupTypes.h.
//
// Not in the original.

#include "Common/CollisionGroupTypes.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    std::vector<CollisionGroupType> s_CollisionGroupTypes;

    // The keys of one [CollisionGroupType] section. A repeated nickname is not looked for.
    void ReadCollisionGroupType(INIReader& reader)
    {
        CollisionGroupType type = {};
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                type.NicknameID = CreateNicknameID(reader.GetValueString(0));
            }
            else if (reader.IsValue("ids_name"))
            {
                type.IDsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("damage_notification"))
            {
                CollisionGroupDamageNotification notification;
                notification.NNVoiceMsgID = (VoiceLineID)CreateNicknameID(reader.GetValueString(0));
                notification.RelativeHealth = reader.GetValueFloat(1);
                type.DamageNotifications.push_back(notification);
            }
            else if (reader.IsValue("destruction_notification"))
            {
                type.DestructionNNVoiceMsgID = (VoiceLineID)CreateNicknameID(reader.GetValueString(0));
            }
        }
        s_CollisionGroupTypes.push_back(type);
    }
} // namespace

// The path is opened as given.
void __cdecl CollisionGroupTypesLoad(const char* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to open CollisionGroupTypes file %s.", __FILE__, __LINE__, path);
        return;
    }

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("CollisionGroupType"))
            ReadCollisionGroupType(reader);
    }
}

void __cdecl CollisionGroupTypesDestroy()
{
    s_CollisionGroupTypes.clear();
}

const CollisionGroupType* __cdecl CollisionGroupTypeFind(unsigned nicknameID)
{
    for (const CollisionGroupType& type : s_CollisionGroupTypes)
    {
        if (type.NicknameID == nicknameID)
            return &type;
    }
    return nullptr;
}
