// The equipment wire records: their conversions from and to EquipDescVector, and the members of
// CServerEquipListPacketBase (0x24 SETEQUIPMENT, 0x25 SETCARGO and the channel-3 REQEQUIPMENT /
// REQCARGO). Compiled into both RemoteClient.dll and RemoteServer.dll. Declared in
// EquipmentCodecs.h and ServerChannelCodecs.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "EquipmentCodecs.h"
#include "ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <new>

// --- equipment list (0x24 SETEQUIPMENT, 0x25 SETCARGO) ---

// Only the remote cargo update skips equipped items. Mission stays zero in every record.
// Retail: 0x06b38210
void RPCServerEquipRecordsFromVector(const EquipDescVector* source,
    std::list<RPCEquipWireRecord>& records, bool includeEquipped)
{
    for (const EquipDesc& desc : *source)
    {
        if (!includeEquipped && desc.Equipped != 0) continue;
        records.push_back(RPCMakeEquipWireRecord(desc, HardpointRule::SKIP_INTERNAL, false));
    }
}

// Appends one item per record, in the order of the records.
// Retail: 0x06bd5130
void RPCServerEquipVectorFromRecords(const std::list<RPCEquipWireRecord>& records,
    EquipDescVector* dest)
{
    dest->Reserve(dest->Count() + records.size());
    for (const RPCEquipWireRecord& record : records)
    {
        EquipDesc item;
        RPCApplyEquipWireRecord(record, item, false);
        dest->Add(item);
    }
}

// Retail: 0x06bdc590 (RemoteServer), 0x06b3c370 (RemoteClient)
unsigned int CServerEquipListPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    // A nonzero helper result is returned unchanged without touching MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bdc660 (RemoteServer), 0x06b3c440 (RemoteClient)
unsigned int CServerEquipListPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// Wire: u16 count (list size truncated), then per record in list order: Count, Health,
// ArchID, u16 ID, byte Equipped, byte Mission, u16 HardpointSize, HardpointSize raw bytes. The
// walk covers the whole list, not the truncated count. A failed write returns
// PACKET_ENCODE_OVERFLOW without rewriting the sticky MarshalError.
// Retail: 0x06becfb0
unsigned int CServerEquipListPacketBase::EncodeEquipment(RPCWireStream& stream)
{
    const unsigned short count = (unsigned short)Equipment.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0) return 0;
    for (const RPCEquipWireRecord& record : Equipment)
    {
        if (!stream.Put(&record.Count, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.Health, sizeof(record.Health))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.ID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.Mission, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record.HardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(record.Hardpoint.get(), record.HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// The decoded records are appended to those the packet already has.
// Retail: 0x06bed1f0 (RemoteServer), 0x06b4fb10 (RemoteClient)
unsigned int CServerEquipListPacketBase::DecodeEquipment(RPCWireStream& stream)
{
    unsigned short count;
    if (!stream.Get(&count, 2)) return MarshalError;
    if (count == 0) return 0;
    for (unsigned short index = 0; index < count; ++index)
    {
        Equipment.emplace_back();
        RPCEquipWireRecord& record = Equipment.back();
        if (!stream.Get(&record.Count, 4)) return MarshalError;
        if (!stream.Get(&record.Health, 4)) return MarshalError;
        if (!stream.Get(&record.ArchID, 4)) return MarshalError;
        if (!stream.Get(&record.ID, 2)) return MarshalError;
        if (!stream.Get(&record.Equipped, 1)) return MarshalError;
        if (!stream.Get(&record.Mission, 1)) return MarshalError;
        if (!stream.Get(&record.HardpointSize, 2)) return MarshalError;
        const unsigned int result =
            RPCWireDecodeHardpoint(*this, stream, record.HardpointSize, record.Hardpoint);
        if (result != 0) return result;
    }
    return 0;
}
