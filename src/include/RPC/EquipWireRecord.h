// The equipment wire record: one item of an equipment list as the packet layers hold it between
// an EquipDesc and the wire, and the helpers that make, copy, apply and free it. Shared by
// rpclocal.dll and the two remote DLLs (RemoteCommon).
//
// Retail: rpclocal.dll, RemoteClient.dll and remoteserver.dll.

#pragma once

#include "Common/EquipDesc.h"
#include "Common/StringCache.h"

#include <cstring>
#include <new>

// One equipment wire record; every producer allocates it with operator new. The member order is
// the record's, not the wire's.
struct RPCEquipWireRecord
{
    unsigned int ArchID;          // EquipDesc::ArchID
    int Count;                    // EquipDesc::Count
    float Health;                 // EquipDesc::Health (SetStatus / GetStatus)
    unsigned short ID;            // EquipDesc::ID
    unsigned char Equipped;       // EquipDesc::Equipped, raw byte
    // EquipDesc::Mission, carried only by the channel 2 CHARACTERINFO packet; every other user
    // leaves it zero or copies it.
    unsigned char Mission;
    unsigned short HardpointSize; // strlen + 1; 0 for internal equipment
    char* Hardpoint;              // owned by the record: operator new(HardpointSize)
};

// Which items carry their hardpoint name in a record.
enum class HardpointRule
{
    // Internal equipment carries no name (HardpointSize 0) and is made internal again.
    SKIP_INTERNAL,
    // Every item carries its name, internal equipment the cargo bay's.
    ALWAYS,
};

// A zeroed record; null when it cannot be allocated (memory exhausted).
inline RPCEquipWireRecord* RPCNewEquipWireRecord()
{
    RPCEquipWireRecord* record =
        static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
    if (record == nullptr)
    {
        return nullptr;
    }
    record->ArchID = 0;
    record->Count = 0;
    record->Health = 0.0f;
    record->ID = 0;
    record->Equipped = 0;
    record->Mission = 0;
    record->HardpointSize = 0;
    record->Hardpoint = nullptr;
    return record;
}

// Frees the record and its hardpoint name. Null is allowed.
inline void RPCFreeEquipWireRecord(RPCEquipWireRecord* record)
{
    if (record == nullptr)
    {
        return;
    }
    ::operator delete(record->Hardpoint);
    ::operator delete(record);
}

// A record of item. Mission is copied only with withMission and stays zero otherwise. Null when
// the record or its hardpoint name cannot be allocated (memory exhausted): a mounted item without
// its name would read as internal.
inline RPCEquipWireRecord* RPCMakeEquipWireRecord(const EquipDesc& item, HardpointRule rule,
                                                  bool withMission)
{
    RPCEquipWireRecord* record = RPCNewEquipWireRecord();
    if (record == nullptr)
    {
        return nullptr;
    }
    record->ArchID = item.ArchID;
    record->Count = item.Count;
    record->Health = item.Health;
    record->ID = item.ID;
    record->Equipped = item.Equipped;
    if (withMission)
    {
        record->Mission = (unsigned char)(item.Mission ? 1 : 0);
    }
    if (rule == HardpointRule::ALWAYS || !item.IsInternal())
    {
        const unsigned int size = (unsigned int)std::strlen(item.Hardpoint.Value) + 1;
        record->Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
        if (record->Hardpoint == nullptr)
        {
            RPCFreeEquipWireRecord(record);
            return nullptr;
        }
        std::memcpy(record->Hardpoint, item.Hardpoint.Value, size);
        record->HardpointSize = (unsigned short)size;
    }
    return record;
}

// A copy of source with its own hardpoint block. Null when the record or the block cannot be
// allocated (memory exhausted).
inline RPCEquipWireRecord* RPCCopyEquipWireRecord(const RPCEquipWireRecord& source)
{
    RPCEquipWireRecord* record = RPCNewEquipWireRecord();
    if (record == nullptr)
    {
        return nullptr;
    }
    *record = source;
    record->Hardpoint = nullptr;
    if (source.HardpointSize != 0)
    {
        record->Hardpoint = static_cast<char*>(::operator new(source.HardpointSize, std::nothrow));
        if (record->Hardpoint == nullptr)
        {
            RPCFreeEquipWireRecord(record);
            return nullptr;
        }
        std::memcpy(record->Hardpoint, source.Hardpoint, source.HardpointSize);
    }
    return record;
}

// Fills item from record through EquipDesc's setters. The hardpoint name is interned
// (StringAlloc), because SetHardpoint keeps only the pointer and the record's block is freed with
// the packet. With SKIP_INTERNAL a record without a name makes the item internal. Mission is set
// only with withMission.
inline void RPCApplyEquipWireRecord(const RPCEquipWireRecord& record, EquipDesc& item,
                                    HardpointRule rule, bool withMission)
{
    item.SetArchID(record.ArchID);
    item.SetCount(record.Count);
    item.SetStatus(record.Health);
    item.SetID(record.ID);
    item.SetEquipped(record.Equipped);
    if (withMission)
    {
        item.Mission = (record.Mission != 0);
    }
    if (rule == HardpointRule::ALWAYS || record.HardpointSize != 0)
    {
        CacheString hardpoint;
        hardpoint.Value = StringAlloc(record.Hardpoint, false);
        item.SetHardpoint(hardpoint);
    }
    else
    {
        item.MakeInternal();
    }
}
