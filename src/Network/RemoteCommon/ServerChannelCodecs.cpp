// The helpers shared by the server packets: the quantizers, the hardpoint dictionary and the
// create-object block of CREATESHIP and CREATESOLAR. Compiled into both remote DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs01To1F.h"
#include "ServerChannelCodecs20To3F.h"
#include "ServerChannelCodecs40To5B.h"
#include "Server/CreateInfo.h"
#include <climits>
#include <map>
#include <new>
#include <string>
#include "Decomp/BitCast.h"

// Constants local to this file.
namespace
{
    const double RPC_SERVER_SCALE_127 = 127.0;
    const double RPC_SERVER_INVERSE_127 = 1.0 / 127.0;
} // namespace

unsigned char RPCServerQuantize127(const float* value)
{
    return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_127);
}

void RPCServerExpand127(unsigned char encoded, float* value)
{
    const int quantized = (signed char)encoded;
    *value = (float)(quantized * RPC_SERVER_INVERSE_127);
}

// Helpers local to this file.
namespace
{
    const double RPC_SERVER_SCALE_255 = 255.0;
    const double RPC_SERVER_INVERSE_255 = 1.0 / 255.0;

    // Truncated; for the health of equipment and collision groups.
    unsigned char RPCServerQuantize255(const float* value)
    {
        return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_255);
    }

    void RPCServerExpand255(unsigned char encoded, float* value)
    {
        const int widened = (int)encoded;
        *value = static_cast<float>(widened * RPC_SERVER_INVERSE_255);
    }

    // The hit points become a float before the division; the bytes in the packet depend on it. An
    // archetype without hit points gives 0.
    unsigned char RPCServerQuantizeHull(int hitPts, unsigned int archetypeID)
    {
        const float points = (float)hitPts;
        const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
        return (unsigned char)(
            (__int64)(points / (double)maxHitPts * RPC_SERVER_SCALE_255));
    }

    // Truncated.
    int RPCServerExpandHull(unsigned char encoded, unsigned int archetypeID)
    {
        const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
        const int widened = (int)encoded;
        return (int)(__int64)(maxHitPts * (widened * RPC_SERVER_INVERSE_255));
    }

    // The position in this list is the hardpoint's code on the wire, so client and server need
    // the same list.
    const char* const RPC_SERVER_HARDPOINT_NAMES[] = {
        "HpCM01", "HpCargo01", "HpCargo02", "HpContrail01", "HpContrail02",
        "HpDockLight01", "HpDockLight02", "HpDockLight03", "HpHeadlight", "HpMine01",
        "HpRunningLight01", "HpRunningLight02", "HpRunningLight03", "HpRunningLight04",
        "HpRunningLight05", "HpRunningLight06", "HpRunningLight07", "HpRunningLight10",
        "HpRunningLight11", "HpRunningLight12", "HpRunningLight13", "HpShield01",
        "HpThruster01", "HpTurret01", "HpTurret02", "HpTurret03", "HpTurret04", "HpTurret05",
        "HpTurret06", "HpTurret07", "HpTurret08", "HpTurret09", "HpTurret_U1_01",
        "HpTurret_U1_02", "HpTurret_U1_03", "HpTurret_U1_04", "HpTurret_U1_05",
        "HpTurret_U3_01", "HpWeapon01", "HpWeapon02", "HpWeapon03", "HpWeapon04",
        nullptr
    };
    std::map<std::string, int> s_RPCServerHardpointMap;
    unsigned int s_RPCServerHardpointCount = 0;

    // A name outside the list has the code 0, the first name has the code 1.
    const int HARDPOINT_CODE_NONE = 0;
    const int FIRST_HARDPOINT_CODE = 1;
} // namespace

// Retail: 0x06bed590 (RemoteServer), 0x06b4fee0 (RemoteClient)
void RPCServerBuildHardpointDictionary()
{
    s_RPCServerHardpointCount = 0;
    int code = FIRST_HARDPOINT_CODE;
    for (const char* const* entry = &RPC_SERVER_HARDPOINT_NAMES[0]; *entry != nullptr; ++entry)
    {
        s_RPCServerHardpointMap[std::string(*entry)] = code;
        ++code;
        ++s_RPCServerHardpointCount;
    }
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06bed6f0 (RemoteServer), 0x06b50040 (RemoteClient)
    int RPCServerHardpointNameToCode(const char* name)
    {
        std::map<std::string, int>::const_iterator it =
            s_RPCServerHardpointMap.find(std::string(name));
        if (it == s_RPCServerHardpointMap.end()) return HARDPOINT_CODE_NONE;
        return it->second;
    }

    // Retail: 0x06bed7f0 (RemoteServer), 0x06b50140 (RemoteClient)
    const char* RPCServerHardpointCodeToName(unsigned int code)
    {
        if (code == HARDPOINT_CODE_NONE) return nullptr;
        if (code > s_RPCServerHardpointCount) return nullptr;
        return RPC_SERVER_HARDPOINT_NAMES[code - FIRST_HARDPOINT_CODE];
    }
} // namespace

RPCServerCreateObjectFields::RPCServerCreateObjectFields()
    : ObjID(0), ArchetypeID(0), DockingBaseID(0), VibeGroupID(0), VoiceID(0), HitPts(0),
      LoadoutID(0)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Helpers local to this file.
namespace
{
    // The flags give the widths of count and id, leave out default values and say whether the
    // hardpoint is a code or a text.
    bool RPCServerEncodeCreateObjectEquip(RPCWireStream& stream,
        const RPCEquipWireRecord& record)
    {
        unsigned char flags = 0;
        if (record.Equipped != 0) flags = EQUIP_RECORD_EQUIPPED;
        if (record.Mission != 0) flags |= EQUIP_RECORD_MISSION;
        if (record.Count > UCHAR_MAX) flags |= EQUIP_RECORD_WIDE_COUNT;
        if (record.ID > (unsigned int)UCHAR_MAX) flags |= EQUIP_RECORD_WIDE_ID;
        unsigned char code = HARDPOINT_CODE_NONE;
        if (record.Hardpoint == nullptr)
        {
            flags |= EQUIP_RECORD_NO_HARDPOINT;
        }
        else
        {
            code = (unsigned char)RPCServerHardpointNameToCode(record.Hardpoint.get());
            if (code == HARDPOINT_CODE_NONE) flags |= EQUIP_RECORD_HARDPOINT_TEXT;
        }
        if (record.Count == 1) flags |= EQUIP_RECORD_UNIT_COUNT;
        if ((double)record.Health == 1.0) flags |= EQUIP_RECORD_FULL_HEALTH;
        if (!stream.Put(&flags, sizeof(flags))) return false;
        if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0)
        {
            if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
            {
                if (!stream.Put(&record.Count, sizeof(record.Count))) return false;
            }
            else
            {
                const unsigned char narrow = (unsigned char)record.Count;
                if (!stream.Put(&narrow, sizeof(narrow))) return false;
            }
        }
        if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0)
        {
            const unsigned char health = RPCServerQuantize255(&record.Health);
            if (!stream.Put(&health, sizeof(health))) return false;
        }
        const unsigned short smallArch = Archetype::LargeIDToSmallID(record.ArchID);
        if (!stream.Put(&smallArch, sizeof(smallArch))) return false;
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
        {
            if (!stream.Put(&record.ID, sizeof(record.ID))) return false;
        }
        else
        {
            const unsigned char narrow = (unsigned char)record.ID;
            if (!stream.Put(&narrow, sizeof(narrow))) return false;
        }
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return true;
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            // The length byte is the low byte of the size, but every byte goes out.
            const unsigned char length = (unsigned char)record.HardpointSize;
            if (!stream.Put(&length, sizeof(length))) return false;
            return stream.Put(record.Hardpoint.get(), record.HardpointSize);
        }
        return stream.Put(&code, sizeof(code));
    }
} // namespace

// Ships and solars share this block. Only single player sends the loadout id and the damage list.
// Retail: 0x06c08640 (RemoteServer), 0x06b50e50 (RemoteClient)
unsigned int CDAPacket::EncodeCreateObject(RPCWireStream& stream,
    const RPCServerCreateObjectFields& fields)
{
    if (!stream.Put(&fields.ObjID, sizeof(fields.ObjID))) return PACKET_ENCODE_OVERFLOW;
    const unsigned short smallArch = Archetype::LargeIDToSmallID(fields.ArchetypeID);
    if (!stream.Put(&smallArch, sizeof(smallArch))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.DockingBaseID, sizeof(fields.DockingBaseID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.VibeGroupID, sizeof(fields.VibeGroupID))) return PACKET_ENCODE_OVERFLOW;
    // LeftHand and RightHand are not sent.
    if (!stream.Put(&fields.Costume.Body, sizeof(fields.Costume.Body))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.Costume.Head, sizeof(fields.Costume.Head))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char idCount = (unsigned char)fields.Costume.Count;
    if (!stream.Put(&idCount, sizeof(idCount))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(fields.Costume.IDs,
            (unsigned int)fields.Costume.Count * sizeof(*fields.Costume.IDs)))
        return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.VoiceID, sizeof(fields.VoiceID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.Position, sizeof(fields.Position))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char quatX = RPCServerQuantize127(&fields.Orientation.x);
    const unsigned char quatY = RPCServerQuantize127(&fields.Orientation.y);
    const unsigned char quatZ = RPCServerQuantize127(&fields.Orientation.z);
    const unsigned char quatW = RPCServerQuantize127(&fields.Orientation.w);
    if (!stream.Put(&quatX, sizeof(quatX))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatY, sizeof(quatY))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatZ, sizeof(quatZ))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatW, sizeof(quatW))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char hull = RPCServerQuantizeHull(fields.HitPts, fields.ArchetypeID);
    if (!stream.Put(&hull, sizeof(hull))) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer())
    {
        if (!stream.Put(&fields.LoadoutID, sizeof(fields.LoadoutID))) return PACKET_ENCODE_OVERFLOW;
    }
    const unsigned short count = (unsigned short)fields.Equipment.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    for (const RPCEquipWireRecord& record : fields.Equipment)
    {
        if (!RPCServerEncodeCreateObjectEquip(stream, record)) return PACKET_ENCODE_OVERFLOW;
    }
    // Per group the low byte of the id and a health byte.
    const unsigned char groupCount = (unsigned char)fields.CollisionGroups.size();
    if (!stream.Put(&groupCount, sizeof(groupCount))) return PACKET_ENCODE_OVERFLOW;
    for (const CollisionGroupDesc& group : fields.CollisionGroups)
    {
        const unsigned char groupID = (unsigned char)group.ID;
        if (!stream.Put(&groupID, sizeof(groupID))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char health = RPCServerQuantize255(&group.Health);
        if (!stream.Put(&health, sizeof(health))) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) return 0;
    // Only single player sends the damage list.
    const unsigned int damageCount = (unsigned int)fields.Damage.Entries.size();
    if (!stream.Put(&damageCount, sizeof(damageCount))) return PACKET_ENCODE_OVERFLOW;
    for (const DamageEntry& entry : fields.Damage.Entries)
    {
        if (!stream.Put(&entry.SubObjID, sizeof(entry.SubObjID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry.Fate, sizeof(entry.Fate))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry.HitPts, sizeof(entry.HitPts))) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // Returns 0, the stream error or PACKET_NO_MEMORY. record must be zeroed.
    unsigned int RPCServerDecodeCreateObjectEquip(CDAPacket& packet,
        RPCWireStream& stream, RPCEquipWireRecord& record)
    {
        unsigned char flags = 0;
        if (!stream.Get(&flags, sizeof(flags))) return packet.MarshalError;
        record.Mission = (unsigned char)((flags & EQUIP_RECORD_MISSION) != 0);
        record.Equipped = (unsigned char)((flags & EQUIP_RECORD_EQUIPPED) != 0);
        if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0)
        {
            record.Count = 1;
        }
        else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
        {
            if (!stream.Get(&record.Count, sizeof(record.Count))) return packet.MarshalError;
        }
        else
        {
            unsigned char narrow = 0;
            if (!stream.Get(&narrow, sizeof(narrow))) return packet.MarshalError;
            record.Count = (int)narrow;
        }
        if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0)
        {
            record.Health = 1.0f;
        }
        else
        {
            unsigned char health = 0;
            if (!stream.Get(&health, sizeof(health))) return packet.MarshalError;
            RPCServerExpand255(health, &record.Health);
        }
        unsigned short smallArch = 0;
        if (!stream.Get(&smallArch, sizeof(smallArch))) return packet.MarshalError;
        record.ArchID = Archetype::SmallIDToLargeID(smallArch);
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
        {
            if (!stream.Get(&record.ID, sizeof(record.ID))) return packet.MarshalError;
        }
        else
        {
            unsigned char narrow = 0;
            if (!stream.Get(&narrow, sizeof(narrow))) return packet.MarshalError;
            record.ID = (unsigned short)narrow;
        }
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0)
        {
            record.HardpointSize = 0;
            record.Hardpoint = nullptr;
            return 0;
        }
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            unsigned char length = 0;
            if (!stream.Get(&length, sizeof(length))) return packet.MarshalError;
            record.HardpointSize = (unsigned short)length;
            if (record.HardpointSize == 0) return 0;
            return RPCWireDecodeHardpoint(packet, stream, record.HardpointSize, record.Hardpoint);
        }
        unsigned char code = 0;
        if (!stream.Get(&code, sizeof(code))) return packet.MarshalError;
        // An unknown code leaves the record without a hardpoint.
        const char* name = RPCServerHardpointCodeToName((unsigned int)code);
        if (name == nullptr) return 0;
        record.HardpointSize = (unsigned short)(std::strlen(name) + 1);
        if (!RPCWireCopyBlock(record.Hardpoint, name, record.HardpointSize))
        {
            record.HardpointSize = 0;
            return PACKET_NO_MEMORY;
        }
        return 0;
    }
} // namespace

// Retail: 0x06c08f40 (RemoteServer), 0x06b51750 (RemoteClient)
unsigned int CDAPacket::DecodeCreateObject(RPCWireStream& stream,
    RPCServerCreateObjectFields& fields)
{
    if (!stream.Get(&fields.ObjID, sizeof(fields.ObjID))) return MarshalError;
    unsigned short smallArch = 0;
    if (!stream.Get(&smallArch, sizeof(smallArch))) return MarshalError;
    fields.ArchetypeID = Archetype::SmallIDToLargeID(smallArch);
    if (!stream.Get(&fields.DockingBaseID, sizeof(fields.DockingBaseID))) return MarshalError;
    if (!stream.Get(&fields.VibeGroupID, sizeof(fields.VibeGroupID))) return MarshalError;
    if (!stream.Get(&fields.Costume.Body, sizeof(fields.Costume.Body))) return MarshalError;
    if (!stream.Get(&fields.Costume.Head, sizeof(fields.Costume.Head))) return MarshalError;
    fields.Costume.LeftHand = 0;
    fields.Costume.RightHand = 0;
    unsigned char idCount = 0;
    if (!stream.Get(&idCount, sizeof(idCount))) return MarshalError;
    // CEqObjCreateInfo::CostumeAccessory has eight slots; a larger count is refused.
    if (idCount > COSTUME_ACCESSORY_CAPACITY)
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    fields.Costume.Count = (int)idCount;
    if (!stream.Get(fields.Costume.IDs, idCount * sizeof(fields.Costume.IDs[0]))) return MarshalError;
    if (!stream.Get(&fields.VoiceID, sizeof(fields.VoiceID))) return MarshalError;
    if (!stream.Get(&fields.Position, sizeof(fields.Position))) return MarshalError;
    unsigned char quatX = 0;
    unsigned char quatY = 0;
    unsigned char quatZ = 0;
    unsigned char quatW = 0;
    if (!stream.Get(&quatX, sizeof(quatX))) return MarshalError;
    if (!stream.Get(&quatY, sizeof(quatY))) return MarshalError;
    if (!stream.Get(&quatZ, sizeof(quatZ))) return MarshalError;
    if (!stream.Get(&quatW, sizeof(quatW))) return MarshalError;
    RPCServerExpand127(quatX, &fields.Orientation.x);
    RPCServerExpand127(quatY, &fields.Orientation.y);
    RPCServerExpand127(quatZ, &fields.Orientation.z);
    RPCServerExpand127(quatW, &fields.Orientation.w);
    unsigned char hull = 0;
    if (!stream.Get(&hull, sizeof(hull))) return MarshalError;
    fields.HitPts = RPCServerExpandHull(hull, fields.ArchetypeID);
    if (SinglePlayer())
    {
        if (!stream.Get(&fields.LoadoutID, sizeof(fields.LoadoutID))) return MarshalError;
    }
    unsigned short equipCount = 0;
    if (!stream.Get(&equipCount, sizeof(equipCount))) return MarshalError;
    unsigned int equipIndex = 0;
    for (; (unsigned short)equipIndex < equipCount; ++equipIndex)
    {
        fields.Equipment.emplace_back();
        const unsigned int error =
            RPCServerDecodeCreateObjectEquip(*this, stream, fields.Equipment.back());
        if (error != 0) return error;
    }
    unsigned char groupCount = 0;
    if (!stream.Get(&groupCount, sizeof(groupCount))) return MarshalError;
    for (unsigned int group = 0; group < (unsigned int)groupCount; ++group)
    {
        // The start value of a group is not visible: the reads below replace ID and Health or the
        // packet fails.
        CollisionGroupDesc value;
        value.ID = (unsigned short)equipIndex;
        value.Pad02 = (unsigned short)(equipIndex >> 16);
        value.Health = 0.0f;
        fields.CollisionGroups.push_back(value);
        CollisionGroupDesc& linked = fields.CollisionGroups.back();
        unsigned char groupID = 0;
        if (!stream.Get(&groupID, sizeof(groupID))) return MarshalError;
        linked.ID = (unsigned short)groupID;
        unsigned char health = 0;
        if (!stream.Get(&health, sizeof(health))) return MarshalError;
        RPCServerExpand255(health, &linked.Health);
    }
    if (!SinglePlayer()) return 0;
    unsigned int damageCount = 0;
    if (!stream.Get(&damageCount, sizeof(damageCount))) return MarshalError;
    for (unsigned int index = 0; index < damageCount; ++index)
    {
        DamageEntry value;
        fields.Damage.Entries.push_back(value);
        ++fields.Damage.Count;
        DamageEntry& linked = fields.Damage.Entries.back();
        if (!stream.Get(&linked.SubObjID, sizeof(linked.SubObjID))) return MarshalError;
        if (!stream.Get(&linked.Fate, sizeof(linked.Fate))) return MarshalError;
        if (!stream.Get(&linked.HitPts, sizeof(linked.HitPts))) return MarshalError;
    }
    return 0;
}

// Retail: 0x06b382f0
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields)
{
    fields->ObjID = info->ObjID;
    fields->ArchetypeID = info->ArchetypeNickname;
    fields->DockingBaseID = info->DockingBaseID;
    fields->VibeGroupID = info->VibeGroupID;
    fields->VoiceID = info->VoiceID;
    fields->HitPts = info->HitPts;
    fields->LoadoutID = info->LoadoutID;
    fields->Costume.Head = info->CostumeHead;
    fields->Costume.Body = info->CostumeBody;
    fields->Costume.LeftHand = info->CostumeLeftHand;
    fields->Costume.RightHand = info->CostumeRightHand;
    // A count outside the eight slots is limited, a negative one to 0.
    fields->Costume.Count = info->CostumeAccessoryCount;
    if (fields->Costume.Count < 0)
        fields->Costume.Count = 0;
    else if (fields->Costume.Count > (int)COSTUME_ACCESSORY_CAPACITY)
        fields->Costume.Count = (int)COSTUME_ACCESSORY_CAPACITY;
    const unsigned int* accessories = &info->CostumeAccessory[0];
    for (int index = 0; index < fields->Costume.Count; ++index)
    {
        fields->Costume.IDs[index] = accessories[index];
    }
    BitCopy(fields->Position, info->Position);
    BitCopy(fields->Orientation, info->Orientation);
    // Mounted equipment and cargo.
    RPCServerEquipRecordsFromVector(&info->Equipment, fields->Equipment, true);
    fields->CollisionGroups = info->CollisionGroups;
    fields->Damage = info->Damage;
}

// Adds to info->Equipment, but replaces the collision groups and the damage.
// Retail: 0x06bd52a0
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info)
{
    info->ObjID = fields->ObjID;
    info->ArchetypeNickname = fields->ArchetypeID;
    info->DockingBaseID = fields->DockingBaseID;
    info->CostumeBody = fields->Costume.Body;
    info->CostumeHead = fields->Costume.Head;
    info->CostumeRightHand = fields->Costume.RightHand;
    info->CostumeLeftHand = fields->Costume.LeftHand;
    info->CostumeAccessoryCount = fields->Costume.Count;
    // The decoder admits at most eight.
    if (fields->Costume.Count > 0)
    {
        unsigned int* accessories = &info->CostumeAccessory[0];
        for (unsigned int index = 0; index < (unsigned int)fields->Costume.Count;
             ++index)
        {
            accessories[index] = fields->Costume.IDs[index];
        }
    }
    info->VibeGroupID = fields->VibeGroupID;
    info->VoiceID = fields->VoiceID;
    info->HitPts = fields->HitPts;
    info->LoadoutID = fields->LoadoutID;
    info->Position.x = fields->Position.x;
    info->Position.y = fields->Position.y;
    info->Position.z = fields->Position.z;
    info->Orientation.w = 1.0f;
    info->Orientation.z = 0.0f;
    info->Orientation.y = 0.0f;
    info->Orientation.x = 0.0f;
    BitCopy(info->Orientation, fields->Orientation);
    for (const RPCEquipWireRecord& record : fields->Equipment)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(record, item, false);
        info->Equipment.Add(item);
    }
    info->CollisionGroups = fields->CollisionGroups;
    info->Damage = fields->Damage;
}
