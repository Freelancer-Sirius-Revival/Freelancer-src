// One item of an equipment list between an EquipDesc and the packet, and the helpers that make
// and apply it. Shared by rpclocal.dll and the two remote DLLs.
//
// Retail: rpclocal.dll, RemoteClient.dll and remoteserver.dll.

#pragma once

#include "Common/EquipDesc.h"
#include "Common/StringCache.h"

#include <cstring>
#include <memory>

// The member order is not the order in the packets.
struct RPCEquipWireRecord
{
    GameArchetypeID ArchID = NO_ARCHETYPE_ID;
    int Count = 0;
    float Health = 0.0f;
    unsigned short ID = 0;
    unsigned char Equipped = 0;
    // Sent only in CHARACTERINFO and, in single player, in SETADDITEM; 0 everywhere else.
    unsigned char Mission = 0;
    unsigned short HardpointSize = 0;  // with the terminator; 0 for internal equipment
    std::unique_ptr<char[]> Hardpoint; // null for internal equipment
};

enum class HardpointRule
{
    // Internal equipment gets no name and is made internal again.
    SKIP_INTERNAL,
    // Every item has its name, internal equipment that of the cargo bay.
    ALWAYS,
};

// Mission stays 0 without withMission.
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

// The hardpoint name is copied with StringAlloc, because SetHardpoint keeps only the pointer and
// the record is freed with the packet. A record without a name makes the item internal. Mission
// is set only with withMission.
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
