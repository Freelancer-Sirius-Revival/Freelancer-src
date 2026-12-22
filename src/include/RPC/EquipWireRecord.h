// The equipment wire record: one item of an equipment list as the packet layers hold it between
// an EquipDesc and the wire, and the helpers that make and apply it. Shared by
// rpclocal.dll and the two remote DLLs (RemoteCommon).
//
// Retail: rpclocal.dll, RemoteClient.dll and remoteserver.dll.

#pragma once

#include "Common/EquipDesc.h"
#include "Common/StringCache.h"

#include <cstring>
#include <memory>

// One equipment wire record. The member order is the record's, not the wire's.
struct RPCEquipWireRecord
{
    unsigned int ArchID = 0;      // EquipDesc::ArchID
    int Count = 0;                // EquipDesc::Count
    float Health = 0.0f;          // EquipDesc::Health (SetStatus / GetStatus)
    unsigned short ID = 0;        // EquipDesc::ID
    unsigned char Equipped = 0;   // EquipDesc::Equipped, raw byte
    // EquipDesc::Mission, carried only by the channel 2 CHARACTERINFO packet; every other user
    // leaves it zero or copies it.
    unsigned char Mission = 0;
    unsigned short HardpointSize = 0;  // strlen + 1; 0 for internal equipment
    std::unique_ptr<char[]> Hardpoint; // null for internal equipment
};

// Which items carry their hardpoint name in a record.
enum class HardpointRule
{
    // Internal equipment carries no name (HardpointSize 0) and is made internal again.
    SKIP_INTERNAL,
    // Every item carries its name, internal equipment the cargo bay's.
    ALWAYS,
};

// A record of item. Mission is copied only with withMission and stays zero otherwise.
inline RPCEquipWireRecord RPCMakeEquipWireRecord(const EquipDesc& item, HardpointRule rule,
                                                 bool withMission)
{
    RPCEquipWireRecord record;
    record.ArchID = item.ArchID;
    record.Count = item.Count;
    record.Health = item.Health;
    record.ID = item.ID;
    record.Equipped = item.Equipped;
    if (withMission)
    {
        record.Mission = (unsigned char)(item.Mission ? 1 : 0);
    }
    if (rule == HardpointRule::ALWAYS || !item.IsInternal())
    {
        const unsigned int size = (unsigned int)std::strlen(item.Hardpoint.Value) + 1;
        record.HardpointSize = (unsigned short)size;
        record.Hardpoint = std::make_unique<char[]>(size);
        std::memcpy(record.Hardpoint.get(), item.Hardpoint.Value, size);
    }
    return record;
}

// Fills item from record through EquipDesc's setters. The hardpoint name is interned
// (StringAlloc), because SetHardpoint keeps only the pointer and the record's name is freed with
// the packet. A record without a name makes the item internal. Mission is set only with
// withMission.
inline void RPCApplyEquipWireRecord(const RPCEquipWireRecord& record, EquipDesc& item,
                                    bool withMission)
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
    if (record.HardpointSize != 0)
    {
        CacheString hardpoint;
        hardpoint.Value = StringAlloc(record.Hardpoint.get(), false);
        item.SetHardpoint(hardpoint);
    }
    else
    {
        item.MakeInternal();
    }
}
