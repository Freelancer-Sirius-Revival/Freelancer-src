// The wire codecs of the server packet types 0x40..0x5b. Compiled into both RemoteClient.dll
// and RemoteServer.dll. Declared in ServerChannelCodecs40To5B.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs40To5B.h"
#include "Common/PubTypes.h"
#include <cstddef>
#include <cstdlib>
#include <cwchar>
#include <new>
#include <string>

// ===== SERVER 0x40..0x5b =====
// Bodies compiled into both DLLs. Encode failures return PACKET_ENCODE_OVERFLOW, decode
// failures PACKET_DECODE_OVERRUN.

// --- 0x41 BURNFUSE ---
// Retail: 0x06be7350
CServerBurnFusePacket::CServerBurnFusePacket()
    : CDAPacket(FLPACKET_SERVER_BURNFUSE), SourceID(0), ObjectID(0), FuseID(0), SubObjID(SUBOBJ_ID_NONE),
      AtT(0.0f), Lifetime(-1.0f), Lit(0) {}

// Both floats are moved as floats.
// Retail: 0x06bf8420 (RemoteServer), 0x06b62240 (RemoteClient)
unsigned int CServerBurnFusePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SourceID, sizeof(SourceID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&FuseID, sizeof(FuseID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, sizeof(SubObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(AtT)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Lifetime)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Lit, sizeof(Lit))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// The floats are integer moves here.
// Retail: 0x06bf8620 (RemoteServer), 0x06b62440 (RemoteClient)
unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SourceID, sizeof(SourceID))) return MarshalError;
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&FuseID, sizeof(FuseID))) return MarshalError;
    if (!stream.Get(&SubObjID, sizeof(SubObjID))) return MarshalError;
    if (!stream.Get(&AtT, sizeof(AtT))) return MarshalError;
    if (!stream.Get(&Lifetime, sizeof(Lifetime))) return MarshalError;
    if (!stream.Get(&Lit, sizeof(Lit))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x44 REQUEST_RETURNED ---
// 7 body bytes, no padding byte.
// Retail: 0x06bf2a20 (RemoteServer), 0x06b5a540 (RemoteClient)
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&RequestType, sizeof(RequestType))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Response, sizeof(Response))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DockPort, sizeof(DockPort))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf2b90 (RemoteServer), 0x06b5a6b0 (RemoteClient)
unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&RequestType, sizeof(RequestType))) return MarshalError;
    if (!stream.Get(&Response, sizeof(Response))) return MarshalError;
    if (!stream.Get(&DockPort, sizeof(DockPort))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x45 SET_MISSION_MESSAGE ---
// Retail: 0x06be6380 (RemoteServer), 0x06b4b860 (RemoteClient)
CServerSetMissionMessagePacket::~CServerSetMissionMessagePacket()
{
    if (TextData != nullptr) ::operator delete(TextData);
}

// The block goes out even when TextSize is 0.
// Retail: 0x06bf44e0 (RemoteServer), 0x06b5fc90 (RemoteClient)
unsigned int CServerSetMissionMessagePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Type, sizeof(Type))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextSize, sizeof(TextSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(TextData, TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf4630 (RemoteServer), 0x06b5fde0 (RemoteClient)
unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Type, sizeof(Type))) return MarshalError;
    // The block helper's failure is returned.
    const unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, TextSize, TextData);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x46 MARKOBJ ---
// Retail: 0x06bf3690 (RemoteServer), 0x06b5ee40 (RemoteClient)
unsigned int CServerMarkObjPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&MarkType, sizeof(MarkType))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf37b0 (RemoteServer), 0x06b5ef60 (RemoteClient)
unsigned int CServerMarkObjPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&MarkType, sizeof(MarkType))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x47 CFGINTERFACENOTIFICATION ---
// The byte travels between the two dwords.
// Retail: 0x06bf38c0 (RemoteServer), 0x06b5f070 (RemoteClient)
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&NotifType, sizeof(NotifType))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Enable, sizeof(Enable))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Param, sizeof(Param))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf3a10 (RemoteServer), 0x06b5f1c0 (RemoteClient)
unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&NotifType, sizeof(NotifType))) return MarshalError;
    if (!stream.Get(&Enable, sizeof(Enable))) return MarshalError;
    if (!stream.Get(&Param, sizeof(Param))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4a SETGUIDEDTARGET ---
// Retail: 0x06bf90c0 (RemoteServer), 0x06b62ee0 (RemoteClient)
unsigned int CServerSetGuidedTargetPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&GuidedID, sizeof(GuidedID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetSubObjID, sizeof(TargetSubObjID))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf9210 (RemoteServer), 0x06b63030 (RemoteClient)
unsigned int CServerSetGuidedTargetPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&GuidedID, sizeof(GuidedID))) return MarshalError;
    if (!stream.Get(&TargetID, sizeof(TargetID))) return MarshalError;
    if (!stream.Get(&TargetSubObjID, sizeof(TargetSubObjID))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4b SET_CAMERA ---
// Position = 0, Orientation.w = 1.0f, Orientation.x..z = 0.
// Retail: 0x06be61e0
CServerSetCameraPacket::CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Position and Orientation as integer copies, the two floats moved as floats.
// Retail: 0x06bf4000 (RemoteServer), 0x06b5f7b0 (RemoteClient)
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Position, sizeof(Position))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, sizeof(Orientation))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Fov)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Aspect)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// All integer copies.
// Retail: 0x06bf41e0 (RemoteServer), 0x06b5f990 (RemoteClient)
unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Position, sizeof(Position))) return MarshalError;
    if (!stream.Get(&Orientation, sizeof(Orientation))) return MarshalError;
    if (!stream.Get(&Fov, sizeof(Fov))) return MarshalError;
    if (!stream.Get(&Aspect, sizeof(Aspect))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x51 USE_ITEM ---
// Retail: 0x06bf9a00 (RemoteServer), 0x06b63850 (RemoteClient)
unsigned int CServerUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, sizeof(EquipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, sizeof(Count))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf9b50 (RemoteServer), 0x06b639a0 (RemoteClient)
unsigned int CServerUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&EquipID, sizeof(EquipID))) return MarshalError;
    if (!stream.Get(&Count, sizeof(Count))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x53 FORMATION_UPDATE ---
// All four dwords zero.
// Retail: 0x06be7c30
CServerFormationUpdatePacket::CServerFormationUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE), LeaderID(0)
{
    Offset = {0.0f, 0.0f, 0.0f};
}

// Offset as an integer copy.
// Retail: 0x06bfa330 (RemoteServer), 0x06b63d60 (RemoteClient)
unsigned int CServerFormationUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&LeaderID, sizeof(LeaderID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Offset, sizeof(Offset))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bfa480 (RemoteServer), 0x06b63eb0 (RemoteClient)
unsigned int CServerFormationUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&LeaderID, sizeof(LeaderID))) return MarshalError;
    if (!stream.Get(&Offset, sizeof(Offset))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x55 OBJECTCARGOUPDATE ---
// Retail: 0x06be7da0
CServerObjectCargoUpdatePacket::CServerObjectCargoUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE), ObjectID(0), ArchID(0), EquipID(0), Count(1), Status(1.0f),
      Mission(0) {}

// Status is moved as a float.
// Retail: 0x06bfb4c0 (RemoteServer), 0x06b64040 (RemoteClient)
unsigned int CServerObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ArchID, sizeof(ArchID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, sizeof(EquipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, sizeof(Count))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Status)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Mission, sizeof(Mission))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bfb690 (RemoteServer), 0x06b64210 (RemoteClient)
unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&ArchID, sizeof(ArchID))) return MarshalError;
    if (!stream.Get(&EquipID, sizeof(EquipID))) return MarshalError;
    if (!stream.Get(&Count, sizeof(Count))) return MarshalError;
    if (!stream.Get(&Status, sizeof(Status))) return MarshalError;
    if (!stream.Get(&Mission, sizeof(Mission))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x57 SET_MUSIC ---
// The float is moved as a float.
// Retail: 0x06bfba30 (RemoteServer), 0x06b645b0 (RemoteClient)
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SpaceMusic, sizeof(SpaceMusic))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DangerMusic, sizeof(DangerMusic))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BattleMusic, sizeof(BattleMusic))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OverrideMusic, sizeof(OverrideMusic))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&NoLoop, sizeof(NoLoop))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Fade)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bfbc00 (RemoteServer), 0x06b64780 (RemoteClient)
unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SpaceMusic, sizeof(SpaceMusic))) return MarshalError;
    if (!stream.Get(&DangerMusic, sizeof(DangerMusic))) return MarshalError;
    if (!stream.Get(&BattleMusic, sizeof(BattleMusic))) return MarshalError;
    if (!stream.Get(&OverrideMusic, sizeof(OverrideMusic))) return MarshalError;
    if (!stream.Get(&NoLoop, sizeof(NoLoop))) return MarshalError;
    if (!stream.Get(&Fade, sizeof(Fade))) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4d LOADHINT ---
// Retail: 0x06bdbc10 (RemoteServer), 0x06b42f00 (RemoteClient)
CServerLoadHintPacket::~CServerLoadHintPacket()
{
    // The original also cleared Data after the delete, a store the destroyed packet never read.
    if (Data != nullptr) ::operator delete(Data);
}

// SendServerLoadHint's setter; a block already held is not released.
// Retail: 0x06b42f40
void CServerLoadHintPacket::SetData(const unsigned char* data, unsigned int size)
{
    Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    // With the address space exhausted the packet keeps no data.
    if (Data == nullptr)
    {
        Size = 0;
        return;
    }
    std::memcpy(Data, data, size);
    Size = size;
}

// Retail: 0x06bdbca0 (RemoteServer), 0x06b42f90 (RemoteClient)
unsigned int CServerLoadHintPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Size, sizeof(Size))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Kind, sizeof(Kind))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Data, Size)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// The body is checked without moving the cursor (PACKET_DECODE_OVERRUN), and a failed
// allocation returns PACKET_NO_MEMORY. A block already held is overwritten.
// Retail: 0x06bdbdf0
unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Size, sizeof(Size))) return MarshalError;
    if (!stream.Get(&Kind, sizeof(Kind))) return MarshalError;
    if (!RPCWireFits(*this, Size)) MarshalError = PACKET_DECODE_OVERRUN;
    if (MarshalError != 0) return MarshalError;
    Data = static_cast<unsigned char*>(::operator new(Size, std::nothrow));
    if (Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(Data, Size)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4e SETDIRECTIVE ---

// Helpers local to this file.
namespace
{
    // The field-wise copy of PayloadServerSetDirective. Every field by integer moves;
    // the padding after DockApproachCleared and after GotoDisableAvoidance is never written.
    void RPCServerCopyDirectiveFields(void* destination, const void* source)
    {
        unsigned char* dst = static_cast<unsigned char*>(destination);
        const unsigned char* src = static_cast<const unsigned char*>(source);
        constexpr unsigned int DELAY_OFFSET = offsetof(PayloadServerSetDirective, DelaySeconds);
        std::memcpy(dst, src, offsetof(PayloadServerSetDirective, Pad_0x09));
        std::memcpy(dst + DELAY_OFFSET, src + DELAY_OFFSET,
                    offsetof(PayloadServerSetDirective, Pad_0x91) - DELAY_OFFSET);
    }
} // namespace

// DirectiveKind and the padding stay as operator new left them.
// Retail: 0x06be57c0 (RemoteServer), 0x06b4aca0 (RemoteClient)
CServerSetDirectivePacket::CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE)
{
    Directive.Field_0x04 = 0;
    Directive.DockApproachCleared = 0;
    Directive.DelaySeconds = 0.0f;
    Directive.DockObjectID = 0;
    Directive.DockSecondaryObjectID = 0;
    Directive.DockPortIndex = -1;
    Directive.ProxTargetID = 0;
    Directive.ProxNearDist = 0.0f;
    Directive.ProxFarDist = 0.0f;
    Directive.FollowTargetID = 0;
    Directive.FollowDistance = 0.0f;
    Directive.FollowOffset = {0.0f, 0.0f, 0.0f};
    Directive.FollowEngageRange = 0.0f;
    Directive.GotoMode = GOTO_KIND_NONE;
    Directive.GotoDestination = {0.0f, 0.0f, 0.0f};
    Directive.GotoTargetID = 0;
    Directive.SplineP1 = {0.0f, 0.0f, 0.0f};
    Directive.SplineP2 = {0.0f, 0.0f, 0.0f};
    Directive.SplineP0 = {0.0f, 0.0f, 0.0f};
    Directive.SplineP3 = {0.0f, 0.0f, 0.0f};
    Directive.GotoRange = 0.0f;
    Directive.GotoSpeed = 0.0f;
    Directive.GotoFlyThrough = 0;
    Directive.Field_0x8d = 0;
    Directive.GotoCruise = 0;
    Directive.GotoNoCruise = 0;
    Directive.GotoDisableAvoidance = 0;
}

// The sender's copy (source -> Directive).
void CServerSetDirectivePacket::SetDirective(const PayloadServerSetDirective& source)
{
    RPCServerCopyDirectiveFields(&Directive, &source);
}

// One reservation of the record's size, then a direct field copy.
// Retail: 0x06bdbf60 (RemoteServer), 0x06b43270 (RemoteClient)
unsigned int CServerSetDirectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Reserve(sizeof(Directive), PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    unsigned char* cached = MarshalBuffer();
    RPCServerCopyDirectiveFields(cached, &Directive);
    SetMarshalBuffer(cached + sizeof(Directive));
    return stream.FinishEncodeSuccess(outLength);
}

// One reservation of the record's size and the field copy, the same in both DLLs.
// Retail: 0x06bdc1c0 (RemoteServer), 0x06b434d0 (RemoteClient)
unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Reserve(sizeof(Directive), PACKET_DECODE_OVERRUN)) return MarshalError;
    RPCServerCopyDirectiveFields(&Directive, MarshalBuffer());
    stream.CommitReadPointer(sizeof(Directive));
    return stream.Finish(outLength, false);
}

// --- 0x52 PLAYERLIST ---

// PlayerID is cleared, then Name is freed when set and the pointer cleared.
// Retail: 0x06bf9f40 (RemoteServer), 0x06b466a0 (RemoteClient)
CServerPlayerListPacket::~CServerPlayerListPacket()
{
    // The original also zeroed PlayerID and cleared Name after the free, stores the destroyed
    // packet never read.
    if (Name != nullptr) std::free(Name);
}

// The setter all three senders call. With the address space exhausted _wcsdup gives null and
// the packet keeps no name, which the encoder sends as a count of 0.
// Retail: 0x06b466f0
void CServerPlayerListPacket::SetEntry(const wchar_t* name, unsigned int playerID)
{
    PlayerID = playerID;
    if (Name != nullptr)
    {
        std::free(Name);
        Name = nullptr;
    }
    if (name != nullptr)
    {
        Name = _wcsdup(name);
    }
}

// The same in both DLLs: Kind, PlayerID, the byte AlreadyPresent, then the character count
// as one byte -- the low byte of wcslen + 1 (it wraps for 255+ characters), 0 for a null
// Name -- and, when it is not 0, count * 2 bytes from Name.
// Retail: 0x06bf9fb0 (RemoteServer), 0x06b46730 (RemoteClient)
unsigned int CServerPlayerListPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Kind, sizeof(Kind))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PlayerID, sizeof(PlayerID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AlreadyPresent, sizeof(AlreadyPresent))) return PACKET_ENCODE_OVERFLOW;
    unsigned char count = 0;
    if (Name != nullptr)
    {
        count = (unsigned char)(std::wcslen(Name) + 1);
    }
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    if (count != 0)
    {
        if (!stream.PutBlock(Name, (unsigned int)count * sizeof(wchar_t))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// A zero count leaves Name as it was. A Name already held is overwritten, not freed. A failed
// malloc fails the packet.
// Retail: 0x06bfa180 (RemoteServer), 0x06b46900 (RemoteClient)
unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Kind, sizeof(Kind))) return MarshalError;
    if (!stream.Get(&PlayerID, sizeof(PlayerID))) return MarshalError;
    if (!stream.Get(&AlreadyPresent, sizeof(AlreadyPresent))) return MarshalError;
    unsigned char count = 0;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    if (count != 0)
    {
        const unsigned int bytes = (unsigned int)count * sizeof(wchar_t);
        // The room is tested without moving the cursor before the malloc.
        if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        Name = static_cast<wchar_t*>(std::malloc(bytes));
        if (Name == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Name, bytes)) return MarshalError;
        // SendServerPlayerListAdd in freelancer.exe runs wcslen on the name, so a name whose
        // last character is not 0 fails.
        if (Name[count - 1] != L'\0')
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x48 SETCOLLISIONGROUPS ---

// SendServerSetCollisionGroups's setter: the list's operator=.
// Retail: 0x06b3a360
void CServerSetCollisionGroupsPacket::SetGroups(const std::list<CollisionGroupDesc>& source)
{
    Groups = source;
}

// The payload helper's nonzero return is returned as is.
// Retail: 0x06bf8d00 (RemoteServer), 0x06b62b20 (RemoteClient)
unsigned int CServerSetCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// The payload helper's nonzero return is returned as is.
// Retail: 0x06bf8dd0 (RemoteServer), 0x06b62bf0 (RemoteClient)
unsigned int CServerSetCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x4f SENDCOMM ---

// Helpers local to this file.
namespace
{
    // The one-byte quantizer of Duration: float * float 0.1f * double 255.0, truncated, low
    // byte. Its inverse: the byte zero-extended * double 2/51.
    const float RPC_SERVER_SEND_COMM_TENTH = 0.1f;
    const double RPC_SERVER_SEND_COMM_SCALE_255 = 255.0;
    const double RPC_SERVER_SEND_COMM_EXPAND = 2.0 / 51.0;

    // Both products stay in extended precision (at a 24-bit precision control the first is
    // rounded by the multiply itself).
    unsigned char RPCServerSendCommQuantize(const float* value)
    {
        return (unsigned char)(__int64)(
            (double)(*value) * RPC_SERVER_SEND_COMM_TENTH * RPC_SERVER_SEND_COMM_SCALE_255);
    }

    void RPCServerSendCommExpand(unsigned char encoded, float* value)
    {
        const int widened = (int)encoded;
        *value = static_cast<float>(widened * RPC_SERVER_SEND_COMM_EXPAND);
    }
} // namespace

// Retail: 0x06be7910 (RemoteServer), 0x06b4cd10 (RemoteClient)
CServerSendCommPacket::CServerSendCommPacket()
    : CDAPacket(FLPACKET_SERVER_SENDCOMM), TextIDs(nullptr), ReceiverIsOwnShip(1)
{
    Body.PartIDs[COSTUME_HEAD] = 0;
    Body.PartIDs[COSTUME_BODY] = 0;
    Body.PartIDs[COSTUME_LEFT_HAND] = 0;
    Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
    Body.AccessoryCount = 0;
}

// Retail: 0x06be7970 (RemoteServer), 0x06b4cd70 (RemoteClient)
CServerSendCommPacket::~CServerSendCommPacket()
{
    // The original also cleared TextIDs after the delete, a store the destroyed packet never
    // read.
    if (TextIDs != nullptr) ::operator delete(TextIDs);
}

// The costume omits both hands. The accessory loop is bounded by the
// signed count alone, re-read each pass: counts above 8 read on past AccessoryIDs into the
// fields that follow and, from 15 on, past the packet. The TextIDs loop
// is bounded by the signed byte. The quantized byte is computed before its reservation.
// Retail: 0x06bf9370 (RemoteServer), 0x06b63190 (RemoteClient)
unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SenderID, sizeof(SenderID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReceiverID, sizeof(ReceiverID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&VoiceID, sizeof(VoiceID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReceiverIsOwnShip, sizeof(ReceiverIsOwnShip))) return PACKET_ENCODE_OVERFLOW;
    if (ReceiverIsOwnShip != 0)
    {
        if (!stream.Put(&Body.PartIDs[COSTUME_HEAD], sizeof(Body.PartIDs[COSTUME_HEAD]))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&Body.PartIDs[COSTUME_BODY], sizeof(Body.PartIDs[COSTUME_BODY]))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char countByte = (unsigned char)Body.AccessoryCount;
        if (!stream.Put(&countByte, sizeof(countByte))) return PACKET_ENCODE_OVERFLOW;
        const unsigned int* ids = &Body.AccessoryIDs[0];
        for (int index = 0; index < (int)Body.AccessoryCount; ++index)
        {
            if (!stream.Put(&ids[index], sizeof(ids[index]))) return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (!stream.Put(&CaptionIDs, sizeof(CaptionIDs))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextCount, sizeof(TextCount))) return PACKET_ENCODE_OVERFLOW;
    for (int index = 0; index < (int)TextCount; ++index)
    {
        if (!stream.Put(&TextIDs[index], sizeof(TextIDs[index]))) return PACKET_ENCODE_OVERFLOW;
    }
    const unsigned short lowWord = (unsigned short)PermutationIDs;
    if (!stream.Put(&lowWord, sizeof(lowWord))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char quantized = RPCServerSendCommQuantize(&Duration);
    if (!stream.Put(&quantized, sizeof(quantized))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// With the costume byte set: part ids 2 and 3 zeroed, and the accessory loop bounded by
// AccessoryCount re-read each pass; counts 9..255 fail. A held TextIDs array is replaced by
// new((signed) count * 4); that size is checked without moving the cursor, and a failed new
// returns PACKET_NO_MEMORY. The last byte is expanded into Duration.
// Retail: 0x06bf9690 (RemoteServer), 0x06b634b0 (RemoteClient)
unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SenderID, sizeof(SenderID))) return MarshalError;
    if (!stream.Get(&ReceiverID, sizeof(ReceiverID))) return MarshalError;
    if (!stream.Get(&VoiceID, sizeof(VoiceID))) return MarshalError;
    if (!stream.Get(&ReceiverIsOwnShip, sizeof(ReceiverIsOwnShip))) return MarshalError;
    if (ReceiverIsOwnShip != 0)
    {
        if (!stream.Get(&Body.PartIDs[COSTUME_HEAD], sizeof(Body.PartIDs[COSTUME_HEAD]))) return MarshalError;
        if (!stream.Get(&Body.PartIDs[COSTUME_BODY], sizeof(Body.PartIDs[COSTUME_BODY]))) return MarshalError;
        Body.PartIDs[COSTUME_LEFT_HAND] = 0;
        Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
        unsigned char countByte = 0;
        if (!stream.Get(&countByte, sizeof(countByte))) return MarshalError;
        // A count above the eight slots fails.
        if (countByte > COSTUME_ACCESSORY_CAPACITY)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Body.AccessoryCount = countByte;
        unsigned int* ids = &Body.AccessoryIDs[0];
        for (int index = 0; index < (int)Body.AccessoryCount; ++index)
        {
            if (!stream.Get(&ids[index], sizeof(ids[index]))) return MarshalError;
        }
    }
    else
    {
        Body.PartIDs[COSTUME_HEAD] = 0;
        Body.PartIDs[COSTUME_BODY] = 0;
        Body.PartIDs[COSTUME_LEFT_HAND] = 0;
        Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
        Body.AccessoryCount = 0;
    }
    if (!stream.Get(&CaptionIDs, sizeof(CaptionIDs))) return MarshalError;
    if (!stream.Get(&TextCount, sizeof(TextCount))) return MarshalError;
    // The game copies the ids into a record of sixteen (ClientSendComm in freelancer.exe)
    // with no bound. Here a count above sixteen fails; a negative count fails the room test
    // below.
    if (TextCount > RPC_COMM_TEXT_ID_SLOTS)
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    const unsigned int textIDBytes = (unsigned int)(int)TextCount * sizeof(*TextIDs);
    // The size is checked without moving the cursor, and a failed allocation returns
    // PACKET_NO_MEMORY.
    if (!RPCWireFits(*this, textIDBytes)) MarshalError = PACKET_DECODE_OVERRUN;
    if (MarshalError != 0) return MarshalError;
    if (TextIDs != nullptr) ::operator delete(TextIDs);
    TextIDs = static_cast<unsigned int*>(::operator new(textIDBytes, std::nothrow));
    if (TextIDs == nullptr) return PACKET_NO_MEMORY;
    for (int index = 0; index < (int)TextCount; ++index)
    {
        if (!stream.Get(&TextIDs[index], sizeof(TextIDs[index]))) return MarshalError;
    }
    unsigned short lowWord = 0;
    if (!stream.Get(&lowWord, sizeof(lowWord))) return MarshalError;
    PermutationIDs = lowWord;
    unsigned char quantized = 0;
    if (!stream.Get(&quantized, sizeof(quantized))) return MarshalError;
    RPCServerSendCommExpand(quantized, &Duration);
    return stream.Finish(outLength, false);
}

// --- 0x54 MISCOBJUPDATE ---

// Retail: 0x06be7cd0 (RemoteServer), 0x06b4d0b0 (RemoteClient)
CServerMiscObjUpdatePacket::CServerMiscObjUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE), Flags(0), PlayerID(0), ObjectID(0), Rank(0),
      SystemID(0), GroupID(0), MissionID(0), MissionSetBy(0), Field_0x50(0),
      Affiliation(NO_AFFILIATION), IDCount(0) {}

// Retail: 0x06b45830
void CServerMiscObjUpdatePacket::SetObjectID(unsigned int value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_OBJECT_ID;
    ObjectID = value;
}

// Retail: 0x06b45840
void CServerMiscObjUpdatePacket::SetPlayerID(unsigned int value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_PLAYER_ID;
    PlayerID = value;
}

// Retail: 0x06b45850
void CServerMiscObjUpdatePacket::SetAffiliation(unsigned int value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_AFFILIATION;
    Affiliation = value;
}

// Retail: 0x06b45860
void CServerMiscObjUpdatePacket::SetGroupID(unsigned int value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_GROUP_ID;
    GroupID = value;
}

// Retail: 0x06b45870
void CServerMiscObjUpdatePacket::SetMission(unsigned int missionID, unsigned int missionSetBy)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_MISSION;
    MissionID = missionID;
    MissionSetBy = missionSetBy;
}

// The text flag selects the message of the day, even for an empty string.
// Retail: 0x06b45890
void CServerMiscObjUpdatePacket::SetText(const std::wstring& source)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_TEXT;
    Text.assign(source);
}

// Retail: 0x06b45a40
void CServerMiscObjUpdatePacket::SetSystemID(unsigned int value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_SYSTEM_ID;
    SystemID = value;
}

// Retail: 0x06b45a50
void CServerMiscObjUpdatePacket::SetRank(unsigned short value)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_RANK;
    Rank = value;
}

// IDCount keeps the low byte of the size.
// Retail: 0x06b45a60
void CServerMiscObjUpdatePacket::AddID(unsigned int id)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_IDS;
    IDs.push_back(id);
    IDCount = (unsigned char)IDs.size();
}

// The same in both DLLs. The text length is the low word of the string's length, and that
// many characters are copied (the reservation is made for 0 as well); the id loop walks the
// vector, not IDCount.
// Retail: 0x06bfa8e0 (RemoteServer), 0x06b45aa0 (RemoteClient)
unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Flags, sizeof(Flags))) return PACKET_ENCODE_OVERFLOW;
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0)
    {
        if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
    {
        if (!stream.Put(&PlayerID, sizeof(PlayerID))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
    {
        if (!stream.Put(&GroupID, sizeof(GroupID))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
    {
        if (!stream.Put(&MissionID, sizeof(MissionID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&MissionSetBy, sizeof(MissionSetBy))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
    {
        const unsigned short length = (unsigned short)Text.size();
        if (!stream.Put(&length, sizeof(length))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(Text.c_str(), (unsigned int)length * sizeof(wchar_t)))
            return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
    {
        if (!stream.Put(&Affiliation, sizeof(Affiliation))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
    {
        if (!stream.Put(&Rank, sizeof(Rank))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
    {
        if (!stream.Put(&SystemID, sizeof(SystemID))) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
    {
        if (!stream.Put(&IDCount, sizeof(IDCount))) return PACKET_ENCODE_OVERFLOW;
        for (std::vector<unsigned int>::const_iterator it = IDs.begin(); it != IDs.end(); ++it)
        {
            if (!stream.Put(&*it, sizeof(*it))) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// The same order as Encode. The text goes through a malloc'd buffer of length + 1
// characters and is assigned up to the first null. The length (characters counted as bytes,
// not as wide characters) is checked without moving the cursor, a failed malloc returns PACKET_NO_MEMORY, and
// the buffer is freed when the characters overrun the block. The ids are appended (the
// vector is not cleared first); IDCount, re-read each pass, bounds the loop.
// Retail: 0x06bfac80 (RemoteServer), 0x06b45e40 (RemoteClient)
unsigned int CServerMiscObjUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Flags, sizeof(Flags))) return MarshalError;
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0)
    {
        if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
    {
        if (!stream.Get(&PlayerID, sizeof(PlayerID))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
    {
        if (!stream.Get(&GroupID, sizeof(GroupID))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
    {
        if (!stream.Get(&MissionID, sizeof(MissionID))) return MarshalError;
        if (!stream.Get(&MissionSetBy, sizeof(MissionSetBy))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
    {
        unsigned short length = 0;
        if (!stream.Get(&length, sizeof(length))) return MarshalError;
        // The characters are counted as bytes in this test (the read of the wide characters
        // below fails on its own).
        if (!RPCWireFits(*this, length)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        wchar_t* chars = static_cast<wchar_t*>(
            std::malloc((unsigned int)length * sizeof(wchar_t) + sizeof(wchar_t)));
        if (chars == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(chars, (unsigned int)length * sizeof(wchar_t)))
        {
            std::free(chars);
            return MarshalError;
        }
        chars[length] = 0;
        Text.assign(chars, std::wcslen(chars));
        std::free(chars);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
    {
        if (!stream.Get(&Affiliation, sizeof(Affiliation))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
    {
        if (!stream.Get(&Rank, sizeof(Rank))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
    {
        if (!stream.Get(&SystemID, sizeof(SystemID))) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
    {
        if (!stream.Get(&IDCount, sizeof(IDCount))) return MarshalError;
        for (unsigned int index = 0; index < (unsigned int)IDCount; ++index)
        {
            unsigned int id = 0;
            if (!stream.Get(&id, sizeof(id))) return MarshalError;
            IDs.push_back(id);
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x42 CREATESOLAR ---

// Affiliation and Attitude are left uninitialized.
// Retail: 0x06be7410 (RemoteServer), 0x06b4c810 (RemoteClient)
CServerCreateSolarPacket::CServerCreateSolarPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESOLAR), Destructible(0), MarkedBy(0), NameASize(0), NameA(nullptr),
      NameBSize(0), NameB(nullptr) {}

// NameB then NameA, neither cleared.
// Retail: 0x06be7520 (RemoteServer), 0x06b4c920 (RemoteClient)
CServerCreateSolarPacket::~CServerCreateSolarPacket()
{
    if (NameB != nullptr) ::operator delete(NameB);
    if (NameA != nullptr) ::operator delete(NameA);
}

// The block helper's return is discarded; its sticky error stops the first byte. The
// Attitude byte is quantized after Affiliation is written and before its own reservation.
// Retail: 0x06bf8820 (RemoteServer), 0x06b62640 (RemoteClient)
unsigned int CServerCreateSolarPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeCreateObject(stream, Object);
    if (!stream.Put(&Destructible, sizeof(Destructible))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&MarkedBy, sizeof(MarkedBy))) return PACKET_ENCODE_OVERFLOW;
    if (!SinglePlayer())
    {
        if (!stream.Put(&Affiliation, sizeof(Affiliation))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char quantized = RPCServerQuantize127(&Attitude);
        if (!stream.Put(&quantized, sizeof(quantized))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameASize, sizeof(NameASize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameA, NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameBSize, sizeof(NameBSize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameB, NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// The block helper's return is discarded. Outside single player the failure of a name block
// is returned.
// Retail: 0x06bf8ae0 (RemoteServer), 0x06b62900 (RemoteClient)
unsigned int CServerCreateSolarPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    DecodeCreateObject(stream, Object);
    if (!stream.Get(&Destructible, sizeof(Destructible))) return MarshalError;
    if (!stream.Get(&MarkedBy, sizeof(MarkedBy))) return MarshalError;
    if (!SinglePlayer())
    {
        if (!stream.Get(&Affiliation, sizeof(Affiliation))) return MarshalError;
        unsigned char quantized = 0;
        if (!stream.Get(&quantized, sizeof(quantized))) return MarshalError;
        RPCServerExpand127(quantized, &Attitude);
        unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, NameASize, NameA);
        if (result != 0) return result;
        result = RPCWireDecodeOwnedBlock(*this, stream, NameBSize, NameB);
        if (result != 0) return result;
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x40..0x5b =====
