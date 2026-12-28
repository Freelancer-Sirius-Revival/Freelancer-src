// The equipment record list, the create-object header and the FmtStr helpers of ContainersInternal.h.
//
// Retail: rpclocal.dll.

#include "ContainersInternal.h"

#include "Common/CmnMisc.h"

// An empty hardpoint name of a mounted item is sent too.
// Retail: 0x06d8c750
void RPCEquipWireList::AddItems(const EquipDescVector& source, bool includeEquipped)
{
    for (const EquipDesc& item : source)
    {
        if (!includeEquipped && item.Equipped)
        {
            continue;
        }
        m_Records.push_back(RPCMakeEquipWireRecord(item, HardpointRule::SKIP_INTERNAL, false));
    }
}

void RPCEquipWireList::AddItems(const EquipDescList& source)
{
    for (const EquipDesc& item : source)
    {
        m_Records.push_back(RPCMakeEquipWireRecord(item, HardpointRule::SKIP_INTERNAL, false));
    }
}

// Combinable items are not merged.
void RPCEquipWireList::ApplyTo(EquipDescList& dest) const
{
    for (const RPCEquipWireRecord& record : m_Records)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(record, item, false);
        dest.Add(item);
    }
}

// The number of accessories is limited to 0..COSTUME_ACCESSORY_CAPACITY.
// Retail: 0x06d8c830
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire& wire, const CEqObjCreateInfo& source)
{
    wire.ObjID = source.ObjID;
    wire.ArchetypeNickname = source.ArchetypeNickname;
    wire.DockingBaseID = source.DockingBaseID;
    wire.VibeHandle = source.VibeHandle;
    wire.CostumeHead = source.CostumeHead;
    wire.CostumeBody = source.CostumeBody;
    wire.CostumeLeftHand = source.CostumeLeftHand;
    wire.CostumeRightHand = source.CostumeRightHand;

    int count = source.CostumeAccessoryCount;
    if (count < 0)
    {
        count = 0;
    }
    else if (count > (int)COSTUME_ACCESSORY_CAPACITY)
    {
        count = (int)COSTUME_ACCESSORY_CAPACITY;
    }
    wire.IDCount = count;
    for (int i = 0; i < count; ++i)
    {
        wire.IDs[i] = source.CostumeAccessory[i];
    }

    wire.VoiceID = source.VoiceID;
    wire.Position = source.Position;
    wire.Orientation = source.Orientation;
    wire.HitPts = source.HitPts;
    wire.LoadoutID = source.LoadoutID;

    wire.Equipment.AddItems(source.Equipment, true);
    wire.CollisionGroups = source.CollisionGroups;
    wire.Damage = source.Damage;
}

// Retail: 0x06d84ed0
void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest, const RPCCreateObjectWire& wire)
{
    dest.ObjID = wire.ObjID;
    dest.ArchetypeNickname = wire.ArchetypeNickname;
    dest.DockingBaseID = wire.DockingBaseID;
    dest.VibeHandle = wire.VibeHandle;
    dest.CostumeHead = wire.CostumeHead;
    dest.CostumeBody = wire.CostumeBody;
    dest.CostumeLeftHand = wire.CostumeLeftHand;
    dest.CostumeRightHand = wire.CostumeRightHand;

    dest.CostumeAccessoryCount = wire.IDCount;
    for (int i = 0; i < wire.IDCount; ++i)
    {
        dest.CostumeAccessory[i] = wire.IDs[i];
    }

    dest.VoiceID = wire.VoiceID;
    dest.Position = wire.Position;
    dest.Orientation = wire.Orientation;
    dest.HitPts = wire.HitPts;
    dest.LoadoutID = wire.LoadoutID;

    EquipDescList equipment;
    wire.Equipment.ApplyTo(equipment);
    dest.Equipment.Append(EquipDescVector(equipment));
    dest.CollisionGroups = wire.CollisionGroups;
    dest.Damage = wire.Damage;
}

unsigned int RPCFlattenedFmtStrSize(const FmtStr& source)
{
    unsigned int total = sizeof(FmtStrFlat);
    for (const FmtStr::Val* node = source.GetHead(); node != nullptr; node = node->Next)
    {
        total += node->GetFlattenedSize();
    }
    return total;
}

std::vector<unsigned char> RPCFlattenFmtStr(const FmtStr& source)
{
    std::vector<unsigned char> flat(RPCFlattenedFmtStrSize(source));
    source.Flatten(flat.data(), (unsigned int)flat.size());
    return flat;
}

void RPCUnflattenFmtStr(FmtStr& dest, const std::vector<unsigned char>& flat)
{
    dest.Unflatten(flat.data(), (unsigned int)flat.size());
}
