// The equipment record list, the create-object header, the character-info record conversions
// and the FmtStr flatten helpers declared in ContainersInternal.h.
//
// Retail: rpclocal.dll.

#include "ContainersInternal.h"

// EquipDesc::IsInternal and MakeInternal are the hardpoint gate on both sides of the wire.
#include "Common/CmnMisc.h"

#include <new>

// ===========================================================================
// The equipment list
// ===========================================================================

// Retail: 0x06d91340
RPCEquipWireList::~RPCEquipWireList()
{
    for (RPCEquipWireRecord* record : m_Records)
    {
        RPCFreeEquipWireRecord(record);
    }
}

// The shared record helper answers null when memory runs out; the list throws then.
void RPCEquipWireList::Add(const EquipDesc& item, HardpointRule rule, bool withMission)
{
    RPCEquipWireRecord* record = RPCMakeEquipWireRecord(item, rule, withMission);
    if (record == nullptr)
    {
        throw std::bad_alloc();
    }
    m_Records.push_back(record);
}

// Remote cargo updates leave out equipped items. SETCARGO and SETEQUIPMENT keep the whole
// vector. A non-internal hardpoint travels even when it is the empty string, as size 1 and a
// lone NUL.
// Retail: 0x06d8c750
void RPCEquipWireList::AddItems(const EquipDescVector& source, bool includeEquipped)
{
    for (const EquipDesc* item = source.begin(); item != source.End; ++item)
    {
        if (!includeEquipped && item->Equipped)
        {
            continue;
        }
        Add(*item, HardpointRule::SKIP_INTERNAL, false);
    }
}

void RPCEquipWireList::AddItems(const EquipDescList& source, HardpointRule rule, bool withMission)
{
    for (std::list<EquipDesc>::const_iterator it = source.begin(); it != source.end(); ++it)
    {
        Add(*it, rule, withMission);
    }
}

// Each item is a default EquipDesc filled from its record and appended as it is: there is no
// merging of combinable items.
void RPCEquipWireList::ApplyTo(EquipDescList& dest, HardpointRule rule, bool withMission) const
{
    for (const RPCEquipWireRecord* record : m_Records)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(*record, item, rule, withMission);
        dest.Add(item);
    }
}

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
// ===========================================================================

// Copies the shared ship and solar fields. A count above the accessory slots is cut to
// COSTUME_ACCESSORY_CAPACITY, a negative count gives none.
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
    wire.PosX = source.Position.x;
    wire.PosY = source.Position.y;
    wire.PosZ = source.Position.z;
    wire.OrientW = source.Orientation.w;
    wire.OrientX = source.Orientation.x;
    wire.OrientY = source.Orientation.y;
    wire.OrientZ = source.Orientation.z;
    wire.HitPts = (unsigned int)source.HitPts;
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
    dest.Position = {wire.PosX, wire.PosY, wire.PosZ};
    dest.Orientation.w = wire.OrientW;
    dest.Orientation.x = wire.OrientX;
    dest.Orientation.y = wire.OrientY;
    dest.Orientation.z = wire.OrientZ;
    dest.HitPts = (int)wire.HitPts;
    dest.LoadoutID = wire.LoadoutID;

    EquipDescList equipment;
    wire.Equipment.ApplyTo(equipment, HardpointRule::SKIP_INTERNAL, false);
    dest.Equipment.Append(EquipDescVector(equipment));
    dest.CollisionGroups = wire.CollisionGroups;
    dest.Damage = wire.Damage;
}

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions
// ===========================================================================

// Helpers local to this file.
namespace
{
    // A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY, a negative
    // count gives none.
    RPCCostumeWire ToCostumeWire(const Costume& source)
    {
        RPCCostumeWire wire;
        wire.Head = source.PartIDs[COSTUME_HEAD];
        wire.Body = source.PartIDs[COSTUME_BODY];
        wire.LeftHand = source.PartIDs[COSTUME_LEFT_HAND];
        wire.RightHand = source.PartIDs[COSTUME_RIGHT_HAND];
        wire.Count = (int)source.AccessoryCount;
        if (wire.Count < 0)
        {
            wire.Count = 0;
        }
        else if (wire.Count > (int)COSTUME_ACCESSORY_CAPACITY)
        {
            wire.Count = (int)COSTUME_ACCESSORY_CAPACITY;
        }
        for (int i = 0; i < wire.Count; ++i)
        {
            wire.IDs[i] = source.AccessoryIDs[i];
        }
        return wire;
    }

    // The accessory slots past Count are zero.
    void FromCostumeWire(Costume& dest, const RPCCostumeWire& wire)
    {
        dest = Costume();
        dest.PartIDs[COSTUME_HEAD] = wire.Head;
        dest.PartIDs[COSTUME_BODY] = wire.Body;
        dest.PartIDs[COSTUME_LEFT_HAND] = wire.LeftHand;
        dest.PartIDs[COSTUME_RIGHT_HAND] = wire.RightHand;
        dest.AccessoryCount = (unsigned int)wire.Count;
        for (int i = 0; i < wire.Count; ++i)
        {
            dest.AccessoryIDs[i] = wire.IDs[i];
        }
    }
} // namespace

// The character list carries the mission flag and a hardpoint name even for internal items.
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
    wire.Money = (unsigned int)source.Money;
    wire.SystemID = source.SystemID;
    wire.VoiceID = source.VoiceID;
    wire.Rank = source.Rank;
    wire.BaseID = source.BaseID;
    wire.LocationID = source.LocationID;
    wire.HullStatus = source.HullStatus;
    wire.NumKills = (unsigned int)source.NumKills;
    wire.NumMissionFailures = (unsigned int)source.NumMissionFailures;
    wire.NumMissionSuccesses = (unsigned int)source.NumMissionSuccesses;
    wire.ComCostume = ToCostumeWire(source.ComCostume);
    wire.BaseCostume = ToCostumeWire(source.BaseCostume);
    wire.Equipment.AddItems(source.Equipment, HardpointRule::ALWAYS, true);
    wire.CollisionGroups = source.CollisionGroups;
}

// Interns the hardpoint names so the character can outlive the packet.
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo& dest,
                                    const RPCCharacterInfoWireRecord& wire)
{
    dest.ID = wire.CharID;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    dest.IsRestart = wire.IsRestart != 0;
    dest.IsAutoSave = wire.IsAutoSave != 0;
    dest.Name = wire.CharacterName;
    dest.Description = wire.Description;
    dest.DescripStrID = wire.DescripStrID;
    dest.TimestampLow = wire.TimestampLow;
    dest.TimestampHigh = wire.TimestampHigh;
    dest.ShipArchetype = wire.ShipArchetype;
    dest.Money = (int)wire.Money;
    dest.VoiceID = wire.VoiceID;
    dest.Rank = wire.Rank;
    dest.BaseID = wire.BaseID;
    dest.LocationID = wire.LocationID;
    dest.SystemID = wire.SystemID;
    dest.HullStatus = wire.HullStatus;
    dest.NumKills = (int)wire.NumKills;
    dest.NumMissionFailures = (int)wire.NumMissionFailures;
    dest.NumMissionSuccesses = (int)wire.NumMissionSuccesses;

    FromCostumeWire(dest.ComCostume, wire.ComCostume);
    FromCostumeWire(dest.BaseCostume, wire.BaseCostume);

    // Every record carries a hardpoint name, internal equipment the cargo bay's.
    dest.Equipment.Clear();
    wire.Equipment.ApplyTo(dest.Equipment, HardpointRule::ALWAYS, true);
    dest.CollisionGroups = wire.CollisionGroups;
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

// Counts the four-byte string ID and two-byte node count before the variable-length nodes.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source)
{
    unsigned int total = sizeof(FmtStrFlat);
    for (const FmtStr::Val* node = source.GetHead(); node != nullptr; node = node->Next)
    {
        total += node->GetFlattenedSize();
    }
    return total;
}

void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize)
{
    const unsigned int size = RPCFlattenedFmtStrSize(source);
    outSize = size;
    void* block = ::operator new(size);
    source.Flatten(block, size);
    return block;
}

void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size)
{
    dest.Unflatten(buffer, size);
}
