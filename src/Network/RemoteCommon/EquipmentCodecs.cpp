// The equipment wire records: RPCServerEquipHandle, its conversions from and to
// EquipDescVector, and the members of CServerEquipListPacketBase (0x24 SETEQUIPMENT,
// 0x25 SETCARGO and the channel-3 REQEQUIPMENT / REQCARGO). Compiled into both
// RemoteClient.dll and RemoteServer.dll. Declared in EquipmentCodecs.h and
// ServerChannelCodecs.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "EquipmentCodecs.h"
#include "ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <new>
#include "Decomp/BitCast.h"

// --- equipment list (0x24 SETEQUIPMENT, 0x25 SETCARGO) ---

// Frees every record's hardpoint, then the record, then the list (nodes, dummy node, header).
// The handle pointer itself is left as it is.
// Retail: 0x06bdc790 (RemoteServer), 0x06b3a450 (RemoteClient)
RPCServerEquipHandle::~RPCServerEquipHandle()
{
    if (Records == nullptr) return;
    for (std::list<RPCEquipWireRecord*>::iterator it = Records->begin();
        it != Records->end(); ++it)
    {
        RPCFreeEquipWireRecord(*it);
    }
    delete Records;
}

// The list is created on the first push_back; when that allocation fails the record is not
// linked and the result is false.
// Retail: 0x06b3a820
bool RPCServerEquipHandle::PushBack(RPCEquipWireRecord* record)
{
    if (Records == nullptr)
    {
        Records = new (std::nothrow) std::list<RPCEquipWireRecord*>();
        if (Records == nullptr) return false;
    }
    Records->push_back(record);
    return true;
}

// A record whose allocation or hardpoint copy fails is left out, and the result is then false
// (address space exhausted).
// Retail: 0x06bdc850 (RemoteServer), 0x06b3a510 (RemoteClient)
bool RPCServerEquipHandle::AppendCopy(const RPCServerEquipHandle& source)
{
    if (source.Records == nullptr) return true;
    if (Records == nullptr)
    {
        Records = new (std::nothrow) std::list<RPCEquipWireRecord*>();
        if (Records == nullptr) return false;
    }
    bool complete = true;
    for (std::list<RPCEquipWireRecord*>::const_iterator it = source.Records->begin();
        it != source.Records->end(); ++it)
    {
        RPCEquipWireRecord* record = RPCCopyEquipWireRecord(**it);
        if (record == nullptr)
        {
            complete = false;
            continue;
        }
        Records->push_back(record);
    }
    return complete;
}

// Only the remote cargo update skips equipped items. Mission stays zero in every record.
// Retail: 0x06b38210
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    RPCServerEquipHandle* handle, bool includeEquipped)
{
    const EquipDesc* end = source->End;
    for (const EquipDesc* desc = source->begin(); desc != end; ++desc)
    {
        if (!includeEquipped && desc->Equipped != 0) continue;
        // A record that cannot be made or linked (address space exhausted) is left out.
        RPCEquipWireRecord* record =
            RPCMakeEquipWireRecord(*desc, HardpointRule::SKIP_INTERNAL, false);
        if (record != nullptr && !handle->PushBack(record))
        {
            RPCFreeEquipWireRecord(record);
        }
    }
}

// Reserves the list size first (Common's vector<EquipDesc> reserve), then appends one default
// EquipDesc per non-null record, filled through Common's setters. The vector must be fresh, so
// the insert never grows it here.
// Retail: 0x06bd5130
void RPCServerEquipVectorFromHandle(const RPCServerEquipHandle* handle,
    EquipDescVector* dest)
{
    const std::list<RPCEquipWireRecord*>* list = handle->Records;
    if (list == nullptr) return;
    const unsigned int wanted = (unsigned int)list->size();
    const unsigned int capacity = (dest->begin() == nullptr)
        ? 0 : (unsigned int)(dest->Cap - dest->begin());
    if (capacity < wanted)
    {
        EquipDesc* block = static_cast<EquipDesc*>(::operator new(sizeof(EquipDesc) * wanted));
        EquipDesc* out = block;
        for (EquipDesc* in = dest->begin(); in != dest->End; ++in, ++out)
        {
            new (out) EquipDesc(*in);
        }
        const unsigned int oldSize = (unsigned int)(dest->End - dest->begin());
        ::operator delete(dest->begin());
        dest->Cap = block + wanted;
        dest->End = block + oldSize;
        dest->Begin = block;
    }
    for (std::list<RPCEquipWireRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it)
    {
        const RPCEquipWireRecord* record = *it;
        if (record == nullptr) continue;
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        RPCApplyEquipWireRecord(*record, *slot, HardpointRule::SKIP_INTERNAL, false);
    }
}

// Shared by SETEQUIPMENT and SETCARGO: frees the handle's contents, then the handle itself.
// Retail: 0x06b4f860
CServerEquipListPacketBase::~CServerEquipListPacketBase()
{
    delete Equipment;
}

// Append a deep copy to the packet. Return false if the handle or any record cannot be copied.
// Retail: 0x06b3c510
bool CServerEquipListPacketBase::AssignEquipment(const RPCServerEquipHandle& source)
{
    if (Equipment == nullptr)
    {
        Equipment = new (std::nothrow) RPCServerEquipHandle();
    }
    if (Equipment == nullptr)
        return false;
    return Equipment->AppendCopy(source);
}

// Append a deep copy to the destination. The packet keeps its own records.
// Retail: 0x06bdc770
void CServerEquipListPacketBase::ExtractEquipment(RPCServerEquipHandle* dest) const
{
    if (Equipment != nullptr)
    {
        dest->AppendCopy(*Equipment);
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

// Wire: u16 count (list size truncated), then per record in list order: Count, Health (x87),
// ArchID, u16 ID, byte Equipped, byte Mission, u16 HardpointSize, HardpointSize raw bytes. The
// walk covers the whole list, not the truncated count. A failed reservation returns
// PACKET_ENCODE_OVERFLOW without rewriting the sticky MarshalError.
// Retail: 0x06becfb0
unsigned int CServerEquipListPacketBase::EncodeEquipment(RPCWireStream& stream)
{
    const std::list<RPCEquipWireRecord*>* countList =
        (Equipment != nullptr) ? Equipment->Records : nullptr;
    const unsigned short count =
        (countList != nullptr) ? (unsigned short)countList->size() : (unsigned short)0;
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0) return 0;
    // The list is fetched again after the count write; a null holder ends the encode
    // successfully.
    const std::list<RPCEquipWireRecord*>* list =
        (Equipment != nullptr) ? Equipment->Records : nullptr;
    if (list == nullptr) return 0;
    for (std::list<RPCEquipWireRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it)
    {
        const RPCEquipWireRecord* record = *it;
        if (!stream.Put(&record->Count, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(record->Health)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->ID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->Mission, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->HardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(record->Hardpoint, record->HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// The decoded records are appended to whatever handle the packet already has. A record whose
// allocation fails fails the packet (PACKET_NO_MEMORY). A record is linked before its fields
// are read, so the packet frees it when a field fails. The hardpoint body is bounds-checked
// before the cursor moves, and a failed allocation returns PACKET_NO_MEMORY.
// Retail: 0x06bed1f0 (RemoteServer), 0x06b4fb10 (RemoteClient)
unsigned int CServerEquipListPacketBase::DecodeEquipment(RPCWireStream& stream)
{
    unsigned short count;
    if (!stream.Get(&count, 2)) return MarshalError;
    if (count == 0) return 0;
    if (Equipment == nullptr)
    {
        Equipment = new (std::nothrow) RPCServerEquipHandle();
        if (Equipment == nullptr) return PACKET_NO_MEMORY;
    }
    for (unsigned short index = 0; index < count; ++index)
    {
        RPCEquipWireRecord* record = RPCNewEquipWireRecord();
        // The record can be missing when memory is exhausted. Its bytes would stay unread, so
        // the packet fails, as for a missing hardpoint block.
        if (record == nullptr) return PACKET_NO_MEMORY;
        // The record is linked first, so the packet frees it when a field fails. A record the
        // list cannot take (address
        // space exhausted) is freed and the packet fails.
        if (!Equipment->PushBack(record))
        {
            ::operator delete(record);
            return PACKET_NO_MEMORY;
        }
        if (!stream.Get(&record->Count, 4)) return MarshalError;
        if (!stream.Get(&record->Health, 4)) return MarshalError;
        if (!stream.Get(&record->ArchID, 4)) return MarshalError;
        if (!stream.Get(&record->ID, 2)) return MarshalError;
        if (!stream.Get(&record->Equipped, 1)) return MarshalError;
        if (!stream.Get(&record->Mission, 1)) return MarshalError;
        if (!stream.Get(&record->HardpointSize, 2)) return MarshalError;
        // The receivers intern the name for the life of the process, so a hardpoint block above
        // RPC_HARDPOINT_MAX_SIZE fails.
        if (record->HardpointSize > RPC_HARDPOINT_MAX_SIZE)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        if (!RPCWireFits(*this, record->HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        record->Hardpoint = static_cast<char*>(::operator new(record->HardpointSize, std::nothrow));
        if (record->Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(record->Hardpoint, record->HardpointSize)) return MarshalError;
        // A hardpoint without a terminator is refused with the decoder's overrun error:
        // RPCServerEquipHandle::AppendCopy would copy it to the first zero byte past both blocks
        // and StringAlloc would run strlen on it.
        if (record->HardpointSize != 0 && record->Hardpoint[record->HardpointSize - 1] != '\0')
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return 0;
}
