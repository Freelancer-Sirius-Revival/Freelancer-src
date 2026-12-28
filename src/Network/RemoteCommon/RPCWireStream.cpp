// The larger helpers of the wire stream. Compiled into both remote DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPCWireStream.h"
#include "Common/FmtStr.h"

// Helpers local to this file.
namespace
{
    // Retail: 0x06b347e0
    unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text)
    {
        unsigned int size = sizeof(FmtStrFlat);
        for (const FmtStr::Val* node = text.GetHead(); node != nullptr; node = node->Next)
        {
            size += node->GetFlattenedSize();
        }
        return size;
    }
} // namespace

bool RPCFlatText::Set(const FmtStr& text)
{
    Size = RPCGetFlattenedFmtStrSize(text);
    Data.reset(new (std::nothrow) unsigned char[Size]);
    if (Data == nullptr)
        return false;
    text.Flatten(Data.get(), Size);
    return true;
}

bool RPCFlatText::Fits() const
{
    return Size == 0 || Data == nullptr || FmtStrFlatSize(Data.get(), Size) != 0;
}

void RPCFlatText::Get(FmtStr& outText) const
{
    outText.Unflatten(Size != 0 ? Data.get() : nullptr, Size);
}

void RPCWirePutText(RPCWireStream& stream, const RPCFlatText& text)
{
    stream.Put(text.Size);
    stream.PutBytes(text.Data.get(), text.Size);
}

void RPCWireGetText(RPCWireStream& stream, RPCFlatText& text)
{
    RPCWireDecodeOwnedBlock(stream, text.Size, text.Data);
}

// The count is cut to 16 bits, but every group goes out, unless the cut count is 0.
// Retail: 0x06bda4e0 (RemoteServer), 0x06b3a180 (RemoteClient)
void RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups)
{
    const unsigned short count = (unsigned short)groups.size();
    stream.Put(count);
    if (count == 0)
        return;
    for (const CollisionGroupDesc& group : groups)
    {
        stream.Put(group.ID);
        stream.Put(group.Health);
    }
}

// Retail: 0x06bda590 (RemoteServer), 0x06b3a230 (RemoteClient)
void RPCWireDecodeCollisionGroups(RPCWireStream& stream, std::list<CollisionGroupDesc>& groups)
{
    groups.clear();
    const unsigned short count = stream.Read<unsigned short>();
    for (unsigned int index = 0; index < count && !stream.Failed(); ++index)
    {
        CollisionGroupDesc& group = groups.emplace_back();
        stream.Get(group.ID);
        stream.Get(group.Health);
    }
}

// Retail: 0x06bec240 (RemoteServer), 0x06b4eb30 (RemoteClient)
void RPCWireDecodeOwnedBlock(RPCWireStream& stream, unsigned int& blockSize,
    std::unique_ptr<unsigned char[]>& data)
{
    stream.Get(blockSize);
    RPCWireDecodeBlock(stream, blockSize, data);
}

void RPCWireDecodeHardpoint(RPCWireStream& stream, unsigned int size,
    std::unique_ptr<char[]>& hardpoint)
{
    if (size > RPC_HARDPOINT_MAX_SIZE)
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return;
    }
    RPCWireDecodeBlock(stream, size, hardpoint);
    if (!stream.Failed() && size != 0 && hardpoint[size - 1] != '\0')
        stream.Fail(PACKET_DECODE_OVERRUN);
}

// Constants local to this file.
namespace
{
    const double RPC_UNIT_SCALE = 127.0;
    const double RPC_UNIT_INVERSE_SCALE = 1.0 / 127.0;
} // namespace

void RPCWirePutUnit(RPCWireStream& stream, float value)
{
    stream.Put((signed char)(__int64)(value * RPC_UNIT_SCALE));
}

void RPCWireGetUnit(RPCWireStream& stream, float& value)
{
    const signed char encoded = stream.Read<signed char>();
    value = (float)(encoded * RPC_UNIT_INVERSE_SCALE);
}

void RPCWirePutOrientation(RPCWireStream& stream, const Quaternion& orientation)
{
    RPCWirePutUnit(stream, orientation.x);
    RPCWirePutUnit(stream, orientation.y);
    RPCWirePutUnit(stream, orientation.z);
    RPCWirePutUnit(stream, orientation.w);
}

void RPCWireGetOrientation(RPCWireStream& stream, Quaternion& orientation)
{
    RPCWireGetUnit(stream, orientation.x);
    RPCWireGetUnit(stream, orientation.y);
    RPCWireGetUnit(stream, orientation.z);
    RPCWireGetUnit(stream, orientation.w);
}
