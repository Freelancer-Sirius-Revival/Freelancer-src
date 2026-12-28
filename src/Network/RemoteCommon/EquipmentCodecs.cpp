// The equipment wire records: conversions from and to EquipDescVector, and the codec of the
// packets with an equipment list (SETEQUIPMENT, SETCARGO, REQEQUIPMENT, REQCARGO). Compiled into
// both remote DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "EquipmentCodecs.h"
#include "ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <new>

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

// Appends to dest.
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeEquipment(stream);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdc660 (RemoteServer), 0x06b3c440 (RemoteClient)
unsigned int CServerEquipListPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    DecodeEquipment(stream);
    return stream.FinishDecode(outLength);
}

void RPCWirePutEquipment(RPCWireStream& stream, const RPCEquipWireRecord& record)
{
    stream.Put(record.Count);
    stream.Put(record.Health);
    stream.Put(record.ArchID);
    stream.Put(record.ID);
    stream.Put(record.Equipped);
    stream.Put(record.Mission);
    stream.Put(record.HardpointSize);
    stream.PutBytes(record.Hardpoint.get(), record.HardpointSize);
}

void RPCWireGetEquipment(RPCWireStream& stream, RPCEquipWireRecord& record)
{
    stream.Get(record.Count);
    stream.Get(record.Health);
    stream.Get(record.ArchID);
    stream.Get(record.ID);
    stream.Get(record.Equipped);
    stream.Get(record.Mission);
    stream.Get(record.HardpointSize);
    RPCWireDecodeHardpoint(stream, record.HardpointSize, record.Hardpoint);
}

// Wire: u16 count, then the records. The count is cut to 16 bits, but every record goes out.
// Retail: 0x06becfb0
void CServerEquipListPacketBase::EncodeEquipment(RPCWireStream& stream)
{
    const unsigned short count = (unsigned short)Equipment.size();
    stream.Put(count);
    if (count == 0) return;
    for (const RPCEquipWireRecord& record : Equipment)
        RPCWirePutEquipment(stream, record);
}

// Appends to Equipment.
// Retail: 0x06bed1f0 (RemoteServer), 0x06b4fb10 (RemoteClient)
void CServerEquipListPacketBase::DecodeEquipment(RPCWireStream& stream)
{
    const unsigned short count = stream.Read<unsigned short>();
    for (unsigned short index = 0; index < count && !stream.Failed(); ++index)
        RPCWireGetEquipment(stream, Equipment.emplace_back());
}
