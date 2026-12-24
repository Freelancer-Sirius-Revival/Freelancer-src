// The equipment record list, the create-object header, the conversions of the character records
// and the FmtStr helpers of ContainersInternal.h.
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

void RPCEquipWireList::AddItems(const EquipDescList& source, HardpointRule rule, bool withMission)
{
    for (const EquipDesc& item : source)
    {
        m_Records.push_back(RPCMakeEquipWireRecord(item, rule, withMission));
    }
}

// Combinable items are not merged.
void RPCEquipWireList::ApplyTo(EquipDescList& dest, bool withMission) const
{
    for (const RPCEquipWireRecord& record : m_Records)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(record, item, withMission);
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
    wire.VibeGroupID = source.VibeGroupID;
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
    dest.VibeGroupID = wire.VibeGroupID;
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
    wire.Equipment.ApplyTo(equipment, false);
    dest.Equipment.Append(EquipDescVector(equipment));
    dest.CollisionGroups = wire.CollisionGroups;
    dest.Damage = wire.Damage;
}

// Internal items keep their hardpoint name here.
void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord& wire,
                                  const CharacterSet::CharacterInfo& source)
{
    wire.CharID = source.ID;
    wire.IsRestart = source.IsRestart;
    wire.IsAutoSave = source.IsAutoSave;
    wire.CharacterName = source.Name;
    wire.Description = source.Description;
    wire.DescripStrID = source.DescripStrID;
    wire.TimestampLow = source.TimestampLow;
    wire.TimestampHigh = source.TimestampHigh;
    wire.ShipArchetype = source.ShipArchetype;
    wire.Money = source.Money;
    wire.SystemID = source.SystemID;
    wire.VoiceID = source.VoiceID;
    wire.Rank = source.Rank;
    wire.BaseID = source.BaseID;
    wire.LocationID = source.LocationID;
    wire.HullStatus = source.HullStatus;
    wire.NumKills = source.NumKills;
    wire.NumMissionFailures = source.NumMissionFailures;
    wire.NumMissionSuccesses = source.NumMissionSuccesses;
    wire.ComCostume.CopyFrom(&source.ComCostume);
    wire.BaseCostume.CopyFrom(&source.BaseCostume);
    wire.Equipment.AddItems(source.Equipment, HardpointRule::ALWAYS, true);
    wire.CollisionGroups = source.CollisionGroups;
}

// The hardpoint names are copied, so the character can outlive the packet.
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo& dest,
                                    const RPCCharacterInfoWireRecord& wire)
{
    dest.ID = wire.CharID;
    dest.IsRestart = wire.IsRestart != 0;
    dest.IsAutoSave = wire.IsAutoSave != 0;
    dest.Name = wire.CharacterName;
    dest.Description = wire.Description;
    dest.DescripStrID = wire.DescripStrID;
    dest.TimestampLow = wire.TimestampLow;
    dest.TimestampHigh = wire.TimestampHigh;
    dest.ShipArchetype = wire.ShipArchetype;
    dest.Money = wire.Money;
    dest.VoiceID = wire.VoiceID;
    dest.Rank = wire.Rank;
    dest.BaseID = wire.BaseID;
    dest.LocationID = wire.LocationID;
    dest.SystemID = wire.SystemID;
    dest.HullStatus = wire.HullStatus;
    dest.NumKills = wire.NumKills;
    dest.NumMissionFailures = wire.NumMissionFailures;
    dest.NumMissionSuccesses = wire.NumMissionSuccesses;
    dest.ComCostume = wire.ComCostume;
    dest.BaseCostume = wire.BaseCostume;

    dest.Equipment.Clear();
    wire.Equipment.ApplyTo(dest.Equipment, true);
    dest.CollisionGroups = wire.CollisionGroups;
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

void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize)
{
    const unsigned int size = RPCFlattenedFmtStrSize(source);
    outSize = size;
    void* block = ::operator new(size);
    source.Flatten(block, size);
    return block;
}

void RPCUnflattenFmtStr(FmtStr& dest, const std::vector<unsigned char>& flat)
{
    // Unflatten takes a pointer that is not const, but only reads.
    dest.Unflatten(const_cast<unsigned char*>(flat.data()), (unsigned int)flat.size());
}

void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size)
{
    dest.Unflatten(buffer, size);
}
