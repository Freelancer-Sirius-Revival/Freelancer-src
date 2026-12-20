// The server packets' part of the wire codec: the helpers the id ranges share (the 127-scale
// quantizer, the hardpoint dictionary, the create-object block of CREATESHIP and CREATESOLAR).
// Compiled into both RemoteClient.dll and RemoteServer.dll. Declared in ServerChannelCodecs.h.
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
    // ===== shared SERVER helpers =====
    // The 127-scale quantizer and its inverse (e.g. CREATEGUIDED).
    const double RPC_SERVER_SCALE_127 = 127.0;
    const double RPC_SERVER_INVERSE_127 = 1.0 / 127.0;
} // namespace

// float * double 127.0, truncated to 64 bits (MSVCRT _ftol; here __ftol2), low byte.
unsigned char RPCServerQuantize127(const float* value)
{
    return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_127);
}

void RPCServerExpand127(unsigned char encoded, float* value)
{
    const int quantized = (signed char)encoded;
    *value = (float)(quantized * RPC_SERVER_INVERSE_127);
}

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// The RemoteClient encoder is the same as RemoteServer's.

// Helpers local to this file.
namespace
{
    // The two doubles behind the 255-scale health bytes.
    const double RPC_SERVER_SCALE_255 = 255.0;
    const double RPC_SERVER_INVERSE_255 = 1.0 / 255.0;

    // float * double 255.0, truncating _ftol, low byte (equipment and collision health).
    unsigned char RPCServerQuantize255(const float* value)
    {
        return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_255);
    }

    // The byte zero-extended, times double 1/255, stored as float.
    void RPCServerExpand255(unsigned char encoded, float* value)
    {
        const int widened = (int)encoded;
        *value = static_cast<float>(widened * RPC_SERVER_INVERSE_255);
    }

    // The hull byte: the int hit points are rounded to a float before the divide by
    // GetArchMaxHitPts (widened to double, exact), then * 255.0, _ftol, low byte. A zero maximum
    // divides to an infinity whose _ftol result (0x8000000000000000) has a low byte of 0.
    unsigned char RPCServerQuantizeHull(int hitPts, unsigned int archetypeID)
    {
        const float points = (float)hitPts;
        const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
        return (unsigned char)(
            (__int64)(points / (double)maxHitPts * RPC_SERVER_SCALE_255));
    }

    // The inverse: max * (zero-extended byte * 1/255), _ftol; the low dword is stored.
    int RPCServerExpandHull(unsigned char encoded, unsigned int archetypeID)
    {
        const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
        const int widened = (int)encoded;
        return (int)(__int64)(maxHitPts * (widened * RPC_SERVER_INVERSE_255));
    }

    // The hardpoint dictionary: 42 null-terminated names, the same in both DLLs, the
    // name-to-code map and the count.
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

    // A hardpoint code: 0 for a name outside the dictionary, else the name's position plus 1.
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
    // The caller keeps the low byte.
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
    // The flags select count and ID widths, omit default values and identify dictionary names.
    bool RPCServerEncodeCreateObjectEquip(RPCWireStream& stream,
        const RPCEquipWireRecord* record)
    {
        unsigned char flags = 0;
        if (record->Equipped != 0) flags = EQUIP_RECORD_EQUIPPED;
        if (record->Mission != 0) flags |= EQUIP_RECORD_MISSION;
        if (record->Count > UCHAR_MAX) flags |= EQUIP_RECORD_WIDE_COUNT;                  // signed
        if (record->ID > (unsigned int)UCHAR_MAX) flags |= EQUIP_RECORD_WIDE_ID;          // unsigned
        unsigned char code = HARDPOINT_CODE_NONE;
        if (record->Hardpoint == nullptr)
        {
            flags |= EQUIP_RECORD_NO_HARDPOINT;
        }
        else
        {
            code = (unsigned char)RPCServerHardpointNameToCode(record->Hardpoint);
            if (code == HARDPOINT_CODE_NONE) flags |= EQUIP_RECORD_HARDPOINT_TEXT;
        }
        if (record->Count == 1) flags |= EQUIP_RECORD_UNIT_COUNT;
        // float vs double 1.0: only an ordered equal sets the bit.
        if ((double)record->Health == 1.0) flags |= EQUIP_RECORD_FULL_HEALTH;
        if (!stream.Put(&flags, sizeof(flags))) return false;
        if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0)
        {
            if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
            {
                if (!stream.Put(&record->Count, sizeof(record->Count))) return false;
            }
            else
            {
                const unsigned char narrow = (unsigned char)record->Count;
                if (!stream.Put(&narrow, sizeof(narrow))) return false;
            }
        }
        if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0)
        {
            const unsigned char health = RPCServerQuantize255(&record->Health);   // before the check
            if (!stream.Put(&health, sizeof(health))) return false;
        }
        const unsigned short smallArch = Archetype::LargeIDToSmallID(record->ArchID);
        if (!stream.Put(&smallArch, sizeof(smallArch))) return false;
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
        {
            if (!stream.Put(&record->ID, sizeof(record->ID))) return false;
        }
        else
        {
            const unsigned char narrow = (unsigned char)record->ID;
            if (!stream.Put(&narrow, sizeof(narrow))) return false;
        }
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return true;
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            // The low byte of the size goes out, then the whole size's worth of bytes.
            const unsigned char length = (unsigned char)record->HardpointSize;
            if (!stream.Put(&length, sizeof(length))) return false;
            return stream.PutBlock(record->Hardpoint, record->HardpointSize);
        }
        return stream.Put(&code, sizeof(code));
    }
} // namespace

// Ships and solars share this block. Only single player includes the loadout ID and damage list.
// Retail: 0x06c08640 (RemoteServer), 0x06b50e50 (RemoteClient)
unsigned int CDAPacket::EncodeCreateObject(RPCWireStream& stream,
    const RPCServerCreateObjectFields& fields)
{
    if (!stream.Put(&fields.ObjID, sizeof(fields.ObjID))) return PACKET_ENCODE_OVERFLOW;
    // The archetype is narrowed before its two bytes are checked.
    const unsigned short smallArch = Archetype::LargeIDToSmallID(fields.ArchetypeID);
    if (!stream.Put(&smallArch, sizeof(smallArch))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.DockingBaseID, sizeof(fields.DockingBaseID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.VibeGroupID, sizeof(fields.VibeGroupID))) return PACKET_ENCODE_OVERFLOW;
    // Body goes out before Head; LeftHand and RightHand never travel.
    if (!stream.Put(&fields.Costume.Body, sizeof(fields.Costume.Body))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.Costume.Head, sizeof(fields.Costume.Head))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char idCount = (unsigned char)fields.Costume.Count;
    if (!stream.Put(&idCount, sizeof(idCount))) return PACKET_ENCODE_OVERFLOW;
    // Count dwords as one block.
    if (!stream.PutBlock(fields.Costume.IDs,
            (unsigned int)fields.Costume.Count * sizeof(*fields.Costume.IDs)))
        return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.VoiceID, sizeof(fields.VoiceID))) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy.
    if (!stream.Put(&fields.Position, sizeof(fields.Position))) return PACKET_ENCODE_OVERFLOW;
    // All four bytes are computed first, x, y, z, w (memory order is w first), and only then
    // checked and written one by one.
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
    // A null equipment list ships a zero word.
    const std::list<RPCEquipWireRecord*>* records = fields.Equipment.Records;
    if (records == nullptr)
    {
        const unsigned short none = 0;
        if (!stream.Put(&none, sizeof(none))) return PACKET_ENCODE_OVERFLOW;
    }
    else
    {
        const unsigned short count = (unsigned short)records->size();
        if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
        for (std::list<RPCEquipWireRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it)
        {
            if (!RPCServerEncodeCreateObjectEquip(stream, *it)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    // Collision groups: low byte of the count, then per node the Id's low byte and a 255-scale
    // health byte.
    const unsigned char groupCount = (unsigned char)fields.CollisionGroups.size();
    if (!stream.Put(&groupCount, sizeof(groupCount))) return PACKET_ENCODE_OVERFLOW;
    for (std::list<CollisionGroupDesc>::const_iterator group = fields.CollisionGroups.begin();
         group != fields.CollisionGroups.end(); ++group)
    {
        const unsigned char groupID = (unsigned char)group->ID;
        if (!stream.Put(&groupID, sizeof(groupID))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char health = RPCServerQuantize255(&group->Health);
        if (!stream.Put(&health, sizeof(health))) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) return 0;
    // The damage list only travels in single player; HitPts goes through x87.
    const unsigned int damageCount = (unsigned int)fields.Damage.Entries.size();
    if (!stream.Put(&damageCount, sizeof(damageCount))) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator entry = fields.Damage.Entries.begin();
         entry != fields.Damage.Entries.end(); ++entry)
    {
        if (!stream.Put(&entry->SubObjID, sizeof(entry->SubObjID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry->Fate, sizeof(entry->Fate))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(entry->HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    // One record into the zeroed record. Returns 0, the stream error, or PACKET_NO_MEMORY
    // when the hardpoint text allocation fails.
    unsigned int RPCServerDecodeCreateObjectEquip(CDAPacket& packet,
        RPCWireStream& stream, RPCEquipWireRecord* record)
    {
        unsigned char flags = 0;
        if (!stream.Get(&flags, sizeof(flags))) return packet.MarshalError;
        record->Mission = (unsigned char)((flags & EQUIP_RECORD_MISSION) != 0);
        record->Equipped = (unsigned char)((flags & EQUIP_RECORD_EQUIPPED) != 0);
        if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0)
        {
            record->Count = 1;
        }
        else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0)
        {
            if (!stream.Get(&record->Count, sizeof(record->Count))) return packet.MarshalError;
        }
        else
        {
            unsigned char narrow = 0;
            if (!stream.Get(&narrow, sizeof(narrow))) return packet.MarshalError;
            record->Count = (int)narrow;
        }
        if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0)
        {
            record->Health = 1.0f;
        }
        else
        {
            unsigned char health = 0;
            if (!stream.Get(&health, sizeof(health))) return packet.MarshalError;
            RPCServerExpand255(health, &record->Health);
        }
        unsigned short smallArch = 0;
        if (!stream.Get(&smallArch, sizeof(smallArch))) return packet.MarshalError;
        record->ArchID = Archetype::SmallIDToLargeID(smallArch);
        if ((flags & EQUIP_RECORD_WIDE_ID) != 0)
        {
            if (!stream.Get(&record->ID, sizeof(record->ID))) return packet.MarshalError;
        }
        else
        {
            unsigned char narrow = 0;
            if (!stream.Get(&narrow, sizeof(narrow))) return packet.MarshalError;
            record->ID = (unsigned short)narrow;
        }
        if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0)
        {
            record->HardpointSize = 0;
            record->Hardpoint = nullptr;
            return 0;
        }
        if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0)
        {
            unsigned char length = 0;
            if (!stream.Get(&length, sizeof(length))) return packet.MarshalError;
            record->HardpointSize = (unsigned short)length;
            if (record->HardpointSize == 0) return 0;
            // The room is tested before allocating.
            if (!RPCWireFits(packet, record->HardpointSize)) packet.MarshalError = PACKET_DECODE_OVERRUN;
            if (packet.MarshalError != 0) return packet.MarshalError;
            record->Hardpoint = static_cast<char*>(
                ::operator new(record->HardpointSize, std::nothrow));
            if (record->Hardpoint == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(record->Hardpoint, record->HardpointSize)) return packet.MarshalError;
            // StringAlloc (in RPCServerCreateObjectRead) copies the hardpoint to its terminator,
            // so a hardpoint whose last byte is not 0 fails.
            if (record->Hardpoint[record->HardpointSize - 1] != '\0')
            {
                packet.MarshalError = PACKET_DECODE_OVERRUN;
                return packet.MarshalError;
            }
            return 0;
        }
        unsigned char code = 0;
        if (!stream.Get(&code, sizeof(code))) return packet.MarshalError;
        // An unknown code leaves the record without a hardpoint.
        const char* name = RPCServerHardpointCodeToName((unsigned int)code);
        if (name == nullptr) return 0;
        // strlen + 1 as a word, a bare operator new of that word.
        record->HardpointSize = (unsigned short)(std::strlen(name) + 1);
        record->Hardpoint = static_cast<char*>(
            ::operator new((unsigned int)record->HardpointSize, std::nothrow));
        // As in the text path: a failed allocation returns PACKET_NO_MEMORY.
        if (record->Hardpoint == nullptr)
        {
            record->HardpointSize = 0;
            return PACKET_NO_MEMORY;
        }
        const char* text = name;
        char* out = record->Hardpoint;
        char value;
        do
        {
            value = *text++;
            *out++ = value;
        } while (value != '\0');
        return 0;
    }
} // namespace

// A failed read returns at once; the record being decoded is linked first, so the packet frees
// it.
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
    // RPCServerCreateObjectRead copies Count ids into CEqObjCreateInfo::CostumeAccessory[8]
    // with no bound. Here a count above the eight slots fails; the sticky error stops the
    // caller's next field.
    if (idCount > COSTUME_ACCESSORY_CAPACITY)
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    fields.Costume.Count = (int)idCount;
    if (fields.Costume.Count != 0)
    {
        const unsigned int bytes = (unsigned int)fields.Costume.Count * sizeof(*fields.Costume.IDs);
        // The room is tested before allocating.
        if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        fields.Costume.IDs = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
        if (fields.Costume.IDs == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(fields.Costume.IDs, bytes)) return MarshalError;
    }
    if (!stream.Get(&fields.VoiceID, sizeof(fields.VoiceID))) return MarshalError;
    // One 12-byte check, then an integer copy.
    if (!stream.Get(&fields.Position, sizeof(fields.Position))) return MarshalError;
    // The four bytes are read first, then sign-extended and stored x, y, z, w.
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
    // The collision loop below seeds its nodes from this counter.
    unsigned int equipIndex = 0;
    for (; (unsigned short)equipIndex < equipCount; ++equipIndex)
    {
        RPCEquipWireRecord* record = RPCNewEquipWireRecord();
        // The record can be missing when memory is exhausted. Its bytes would stay unread, so
        // the packet fails, as for a missing accessory or hardpoint block.
        if (record == nullptr) return PACKET_NO_MEMORY;
        // The record is linked first, so the packet frees it when a field fails. A record the
        // list cannot take (address space exhausted) is freed and the packet fails.
        if (!fields.Equipment.PushBack(record))
        {
            ::operator delete(record);
            return PACKET_NO_MEMORY;
        }
        const unsigned int error = RPCServerDecodeCreateObjectEquip(*this, stream, record);
        if (error != 0) return error;
    }
    unsigned char groupCount = 0;
    if (!stream.Get(&groupCount, sizeof(groupCount))) return MarshalError;
    for (unsigned int group = 0; group < (unsigned int)groupCount; ++group)
    {
        // The node is linked first; its value is {equipment counter, leftover}. ID is
        // overwritten below and the counter's high word is 0; the leftover is
        // overwritten by the health read or the packet fails, so 0 here is exact.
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
        // The seeded entry is linked and counted before the reads fill it in place. The
        // original also stored SUBOBJ_ID_NONE, -1.0f and NONE into the entry, the values its
        // constructor had just stored.
        DamageEntry value;
        fields.Damage.Entries.push_back(value);
        ++fields.Damage.Count;
        DamageEntry& linked = fields.Damage.Entries.back();
        if (!stream.Get(&linked.SubObjID, sizeof(linked.SubObjID))) return MarshalError;
        if (!stream.Get(&linked.Fate, sizeof(linked.Fate))) return MarshalError;
        if (!stream.Get(&linked.HitPts, sizeof(linked.HitPts))) return MarshalError;     // integer move
    }
    return 0;
}

// Every store is an integer move except the equipment records' health (x87 inside the record
// builder).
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
    // A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY, a negative count
    // gives none; with the address space exhausted the record carries no accessories.
    fields->Costume.Count = info->CostumeAccessoryCount;
    if (fields->Costume.Count < 0)
        fields->Costume.Count = 0;
    else if (fields->Costume.Count > (int)COSTUME_ACCESSORY_CAPACITY)
        fields->Costume.Count = (int)COSTUME_ACCESSORY_CAPACITY;
    fields->Costume.IDs = static_cast<unsigned int*>(::operator new(
        (unsigned int)fields->Costume.Count * sizeof(*fields->Costume.IDs), std::nothrow));
    if (fields->Costume.IDs == nullptr)
        fields->Costume.Count = 0;
    const unsigned int* accessories = &info->CostumeAccessory[0];
    for (int index = 0; index < fields->Costume.Count; ++index)
    {
        fields->Costume.IDs[index] = accessories[index];
    }
    BitCopy(fields->Position, info->Position);
    BitCopy(fields->Orientation, info->Orientation);
    // Ship and solar creation include both mounted equipment and cargo.
    RPCServerEquipHandleFromVector(&info->Equipment, &fields->Equipment, true);
    fields->CollisionGroups = info->CollisionGroups;
    fields->Damage = info->Damage;
}

// Helpers local to this file.
namespace
{
    // Common's vector<EquipDesc>::insert(end, 1, value) as RPCServerCreateObjectRead calls it:
    // without room, a block of size + max(size, 1) elements, the old elements and the
    // new one copy-constructed into it, the old block freed; otherwise one copy at end.
    // Returns false when the vector cannot grow (address space exhausted): nothing is
    // inserted and the vector is kept.
    bool RPCServerEquipDescVectorInsertEnd(EquipDescVector* vector, const EquipDesc& value)
    {
        if ((unsigned int)(vector->Cap - vector->End) < 1)
        {
            const unsigned int size = (vector->begin() == nullptr)
                ? 0 : (unsigned int)(vector->End - vector->begin());
            const unsigned int capacity = size + ((1 < size) ? size : 1);
            EquipDesc* block = static_cast<EquipDesc*>(
                ::operator new(sizeof(EquipDesc) * capacity, std::nothrow));
            if (block == nullptr)
                return false;
            EquipDesc* out = block;
            for (EquipDesc* in = vector->begin(); in != vector->End; ++in, ++out)
            {
                new (out) EquipDesc(*in);
            }
            new (out) EquipDesc(value);
            ::operator delete(vector->begin());
            vector->Cap = block + capacity;
            vector->End = block + size + 1;
            vector->Begin = block;
            return true;
        }
        new (vector->End) EquipDesc(value);
        ++vector->End;
        return true;
    }
} // namespace

// Append the equipment to the receiver's list and replace its collision groups and damage.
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
    // A signed count > 0, then an unsigned loop that re-reads the packet's count; not bounded
    // by the eight slots; the decoder admits at most eight.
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
    // An identity quaternion is built in place, then overwritten with integer moves.
    info->Orientation.w = 1.0f;
    info->Orientation.z = 0.0f;
    info->Orientation.y = 0.0f;
    info->Orientation.x = 0.0f;
    BitCopy(info->Orientation, fields->Orientation);
    // Per record a default EquipDesc is appended and filled from the record.
    const std::list<RPCEquipWireRecord*>* records = fields->Equipment.Records;
    if (records != nullptr)
    {
        for (std::list<RPCEquipWireRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it)
        {
            const RPCEquipWireRecord* record = *it;
            const EquipDesc blank;
            // An item the vector has no room for (address space exhausted) is left out.
            if (!RPCServerEquipDescVectorInsertEnd(&info->Equipment, blank))
                continue;
            RPCApplyEquipWireRecord(*record, *(info->Equipment.End - 1),
                                    HardpointRule::SKIP_INTERNAL, false);
        }
    }
    info->CollisionGroups = fields->CollisionGroups;
    info->Damage = fields->Damage;
}
// ===== end shared SERVER helpers =====
