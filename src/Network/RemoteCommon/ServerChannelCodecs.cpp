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

// Helpers local to this file.
namespace
{
    const double RPC_SERVER_SCALE_255 = 255.0;
    const double RPC_SERVER_INVERSE_255 = 1.0 / 255.0;

    // Truncated; for the health of equipment and collision groups.
    unsigned char RPCServerQuantize255(float value)
    {
        return (unsigned char)(__int64)(value * RPC_SERVER_SCALE_255);
    }

    void RPCServerGetHealth(RPCWireStream& stream, float& health)
    {
        health = (float)(stream.Read<unsigned char>() * RPC_SERVER_INVERSE_255);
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
    void RPCServerEncodeCreateObjectEquip(RPCWireStream& stream,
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
        stream.Put(flags);
        if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0)
        {
            if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
                stream.Put(record.Count);
            else
                stream.Put((unsigned char)record.Count);
        }
        if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0)
            stream.Put(RPCServerQuantize255(record.Health));
        stream.Put(Archetype::LargeIDToSmallID(record.ArchID));
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
            stream.Put(record.ID);
        else
            stream.Put((unsigned char)record.ID);
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return;
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            // The length byte is the low byte of the size, but every byte goes out.
            stream.Put((unsigned char)record.HardpointSize);
            stream.PutBytes(record.Hardpoint.get(), record.HardpointSize);
        }
        else
        {
            stream.Put(code);
        }
    }
} // namespace

// Ships and solars share this block. Only single player sends the loadout id and the damage list.
// Retail: 0x06c08640 (RemoteServer), 0x06b50e50 (RemoteClient)
void CDAPacket::EncodeCreateObject(RPCWireStream& stream,
    const RPCServerCreateObjectFields& fields)
{
    stream.Put(fields.ObjID);
    stream.Put(Archetype::LargeIDToSmallID(fields.ArchetypeID));
    stream.Put(fields.DockingBaseID);
    stream.Put(fields.VibeGroupID);
    // LeftHand and RightHand are not sent.
    stream.Put(fields.Costume.Body);
    stream.Put(fields.Costume.Head);
    stream.Put((unsigned char)fields.Costume.Count);
    stream.PutBytes(fields.Costume.IDs, (unsigned int)fields.Costume.Count * sizeof(*fields.Costume.IDs));
    stream.Put(fields.VoiceID);
    stream.Put(fields.Position);
    RPCWirePutOrientation(stream, fields.Orientation);
    stream.Put(RPCServerQuantizeHull(fields.HitPts, fields.ArchetypeID));
    if (SinglePlayer())
        stream.Put(fields.LoadoutID);
    stream.Put((unsigned short)fields.Equipment.size());
    for (const RPCEquipWireRecord& record : fields.Equipment)
        RPCServerEncodeCreateObjectEquip(stream, record);
    // Per group the low byte of the id and a health byte.
    stream.Put((unsigned char)fields.CollisionGroups.size());
    for (const CollisionGroupDesc& group : fields.CollisionGroups)
    {
        stream.Put((unsigned char)group.ID);
        stream.Put(RPCServerQuantize255(group.Health));
    }
    if (!SinglePlayer()) return;
    stream.Put((unsigned int)fields.Damage.Entries.size());
    for (const DamageEntry& entry : fields.Damage.Entries)
    {
        stream.Put(entry.SubObjID);
        stream.Put(entry.Fate);
        stream.Put(entry.HitPts);
    }
}

// Helpers local to this file.
namespace
{
    // record must be zeroed.
    void RPCServerDecodeCreateObjectEquip(RPCWireStream& stream, RPCEquipWireRecord& record)
    {
        const unsigned char flags = stream.Read<unsigned char>();
        record.Mission = (flags & EQUIP_RECORD_MISSION) != 0;
        record.Equipped = (flags & EQUIP_RECORD_EQUIPPED) != 0;
        if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0)
            record.Count = 1;
        else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
            stream.Get(record.Count);
        else
            record.Count = stream.Read<unsigned char>();
        if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0)
            record.Health = 1.0f;
        else
            RPCServerGetHealth(stream, record.Health);
        record.ArchID = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
            stream.Get(record.ID);
        else
            record.ID = stream.Read<unsigned char>();
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return;
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            record.HardpointSize = stream.Read<unsigned char>();
            if (record.HardpointSize != 0)
                RPCWireDecodeHardpoint(stream, record.HardpointSize, record.Hardpoint);
            return;
        }
        // An unknown code leaves the record without a hardpoint.
        const char* const name = RPCServerHardpointCodeToName(stream.Read<unsigned char>());
        if (name == nullptr) return;
        record.HardpointSize = (unsigned short)(std::strlen(name) + 1);
        if (!RPCWireCopyBlock(record.Hardpoint, name, record.HardpointSize))
            stream.Fail(PACKET_NO_MEMORY);
    }
} // namespace

// Retail: 0x06c08f40 (RemoteServer), 0x06b51750 (RemoteClient)
void CDAPacket::DecodeCreateObject(RPCWireStream& stream,
    RPCServerCreateObjectFields& fields)
{
    stream.Get(fields.ObjID);
    fields.ArchetypeID = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
    stream.Get(fields.DockingBaseID);
    stream.Get(fields.VibeGroupID);
    stream.Get(fields.Costume.Body);
    stream.Get(fields.Costume.Head);
    fields.Costume.LeftHand = 0;
    fields.Costume.RightHand = 0;
    const unsigned char idCount = stream.Read<unsigned char>();
    // CEqObjCreateInfo::CostumeAccessory has eight slots; a larger count is refused.
    if (idCount > COSTUME_ACCESSORY_CAPACITY)
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return;
    }
    fields.Costume.Count = idCount;
    stream.GetBytes(fields.Costume.IDs, idCount * sizeof(fields.Costume.IDs[0]));
    stream.Get(fields.VoiceID);
    stream.Get(fields.Position);
    RPCWireGetOrientation(stream, fields.Orientation);
    fields.HitPts = RPCServerExpandHull(stream.Read<unsigned char>(), fields.ArchetypeID);
    if (SinglePlayer())
        stream.Get(fields.LoadoutID);
    const unsigned short equipCount = stream.Read<unsigned short>();
    for (unsigned int index = 0; index < equipCount && !stream.Failed(); ++index)
        RPCServerDecodeCreateObjectEquip(stream, fields.Equipment.emplace_back());
    const unsigned char groupCount = stream.Read<unsigned char>();
    for (unsigned int index = 0; index < groupCount && !stream.Failed(); ++index)
    {
        CollisionGroupDesc& group = fields.CollisionGroups.emplace_back();
        group.ID = stream.Read<unsigned char>();
        RPCServerGetHealth(stream, group.Health);
    }
    if (!SinglePlayer()) return;
    const unsigned int damageCount = stream.Read<unsigned int>();
    for (unsigned int index = 0; index < damageCount && !stream.Failed(); ++index)
    {
        DamageEntry& entry = fields.Damage.Entries.emplace_back();
        ++fields.Damage.Count;
        stream.Get(entry.SubObjID);
        stream.Get(entry.Fate);
        stream.Get(entry.HitPts);
    }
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
