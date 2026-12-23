// The wire codecs of the server packet types 0x40..0x5b, compiled into both remote DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs40To5B.h"
#include "Common/DirectiveOps.h"
#include "Common/PubTypes.h"
#include <cstddef>
#include <cwchar>
#include <string>

// Retail: 0x06be7350
CServerBurnFusePacket::CServerBurnFusePacket()
    : CDAPacket(FLPACKET_SERVER_BURNFUSE), SourceID(0), ObjectID(0), FuseID(0), SubObjID(SUBOBJ_ID_NONE),
      AtT(0.0f), Lifetime(-1.0f), Lit(0) {}

// Retail: 0x06bf8420 (RemoteServer), 0x06b62240 (RemoteClient)
unsigned int CServerBurnFusePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(SourceID);
    stream.Put(ObjectID);
    stream.Put(FuseID);
    stream.Put(SubObjID);
    stream.Put(AtT);
    stream.Put(Lifetime);
    stream.Put(Lit);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf8620 (RemoteServer), 0x06b62440 (RemoteClient)
unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(SourceID);
    stream.Get(ObjectID);
    stream.Get(FuseID);
    stream.Get(SubObjID);
    stream.Get(AtT);
    stream.Get(Lifetime);
    stream.Get(Lit);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf2a20 (RemoteServer), 0x06b5a540 (RemoteClient)
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(RequestType);
    stream.Put(Response);
    stream.Put(DockPort);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf2b90 (RemoteServer), 0x06b5a6b0 (RemoteClient)
unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(RequestType);
    stream.Get(Response);
    stream.Get(DockPort);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf44e0 (RemoteServer), 0x06b5fc90 (RemoteClient)
unsigned int CServerSetMissionMessagePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Type);
    stream.Put(TextSize);
    stream.PutBytes(TextData.get(), TextSize);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf4630 (RemoteServer), 0x06b5fde0 (RemoteClient)
unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Type);
    RPCWireDecodeOwnedBlock(stream, TextSize, TextData);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf3690 (RemoteServer), 0x06b5ee40 (RemoteClient)
unsigned int CServerMarkObjPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(MarkType);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf37b0 (RemoteServer), 0x06b5ef60 (RemoteClient)
unsigned int CServerMarkObjPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(MarkType);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf38c0 (RemoteServer), 0x06b5f070 (RemoteClient)
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(NotifType);
    stream.Put(Enable);
    stream.Put(Param);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf3a10 (RemoteServer), 0x06b5f1c0 (RemoteClient)
unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(NotifType);
    stream.Get(Enable);
    stream.Get(Param);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf90c0 (RemoteServer), 0x06b62ee0 (RemoteClient)
unsigned int CServerSetGuidedTargetPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(GuidedID);
    stream.Put(TargetID);
    stream.Put(TargetSubObjID);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf9210 (RemoteServer), 0x06b63030 (RemoteClient)
unsigned int CServerSetGuidedTargetPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(GuidedID);
    stream.Get(TargetID);
    stream.Get(TargetSubObjID);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be61e0
CServerSetCameraPacket::CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Retail: 0x06bf4000 (RemoteServer), 0x06b5f7b0 (RemoteClient)
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Position);
    stream.Put(Orientation);
    stream.Put(Fov);
    stream.Put(Aspect);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf41e0 (RemoteServer), 0x06b5f990 (RemoteClient)
unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Position);
    stream.Get(Orientation);
    stream.Get(Fov);
    stream.Get(Aspect);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf9a00 (RemoteServer), 0x06b63850 (RemoteClient)
unsigned int CServerUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(EquipID);
    stream.Put(Count);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf9b50 (RemoteServer), 0x06b639a0 (RemoteClient)
unsigned int CServerUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(EquipID);
    stream.Get(Count);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be7c30
CServerFormationUpdatePacket::CServerFormationUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE), LeaderID(0)
{
    Offset = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06bfa330 (RemoteServer), 0x06b63d60 (RemoteClient)
unsigned int CServerFormationUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(LeaderID);
    stream.Put(Offset);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bfa480 (RemoteServer), 0x06b63eb0 (RemoteClient)
unsigned int CServerFormationUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(LeaderID);
    stream.Get(Offset);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be7da0
CServerObjectCargoUpdatePacket::CServerObjectCargoUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE), ObjectID(0), ArchID(0), EquipID(0), Count(1), Status(1.0f),
      Mission(0) {}

// Retail: 0x06bfb4c0 (RemoteServer), 0x06b64040 (RemoteClient)
unsigned int CServerObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(ArchID);
    stream.Put(EquipID);
    stream.Put(Count);
    stream.Put(Status);
    stream.Put(Mission);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bfb690 (RemoteServer), 0x06b64210 (RemoteClient)
unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(ArchID);
    stream.Get(EquipID);
    stream.Get(Count);
    stream.Get(Status);
    stream.Get(Mission);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bfba30 (RemoteServer), 0x06b645b0 (RemoteClient)
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(SpaceMusic);
    stream.Put(DangerMusic);
    stream.Put(BattleMusic);
    stream.Put(OverrideMusic);
    stream.Put(NoLoop);
    stream.Put(Fade);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bfbc00 (RemoteServer), 0x06b64780 (RemoteClient)
unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(SpaceMusic);
    stream.Get(DangerMusic);
    stream.Get(BattleMusic);
    stream.Get(OverrideMusic);
    stream.Get(NoLoop);
    stream.Get(Fade);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06b42f40
void CServerLoadHintPacket::SetData(const unsigned char* data, unsigned int size)
{
    Size = RPCWireCopyBlock(Data, data, size) ? size : 0;
}

// Retail: 0x06bdbca0 (RemoteServer), 0x06b42f90 (RemoteClient)
unsigned int CServerLoadHintPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Size);
    stream.Put(Kind);
    stream.PutBytes(Data.get(), Size);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdbdf0
unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Size);
    stream.Get(Kind);
    RPCWireDecodeBlock(stream, Size, Data);
    return stream.FinishDecode(outLength);
}

// Helpers local to this file.
namespace
{
    // Copies the fields without the padding.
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

// DirectiveKind and the padding stay uninitialised.
// Retail: 0x06be57c0 (RemoteServer), 0x06b4aca0 (RemoteClient)
CServerSetDirectivePacket::CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE)
{
    Directive.UnusedZero = 0;
    Directive.DockApproachCleared = 0;
    Directive.DelaySeconds = 0.0f;
    Directive.DockObjectID = 0;
    Directive.DockSecondaryObjectID = 0;
    Directive.DockPortIndex = pub::AI::NO_DOCK_PORT;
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
    Directive.GotoUnusedFlag = 0;
    Directive.GotoCruise = 0;
    Directive.GotoNoCruise = 0;
    Directive.GotoDisableAvoidance = 0;
}

void CServerSetDirectivePacket::SetDirective(const PayloadServerSetDirective& source)
{
    RPCServerCopyDirectiveFields(&Directive, &source);
}

// The whole record counts in the length, although the padding bytes are not written.
// Retail: 0x06bdbf60 (RemoteServer), 0x06b43270 (RemoteClient)
unsigned int CServerSetDirectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (stream.Reserve(sizeof(Directive), PACKET_ENCODE_OVERFLOW))
    {
        RPCServerCopyDirectiveFields(MarshalBuffer(), &Directive);
        stream.Skip(sizeof(Directive));
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdc1c0 (RemoteServer), 0x06b434d0 (RemoteClient)
unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    if (stream.Reserve(sizeof(Directive), PACKET_DECODE_OVERRUN))
    {
        RPCServerCopyDirectiveFields(&Directive, MarshalBuffer());
        stream.Skip(sizeof(Directive));
    }
    return stream.FinishDecode(outLength);
}

// A null name is sent as a count of 0.
// Retail: 0x06b466f0
void CServerPlayerListPacket::SetEntry(const wchar_t* name, unsigned int playerID)
{
    PlayerID = playerID;
    Name.clear();
    if (name != nullptr)
    {
        Name.assign(name, name + std::wcslen(name) + 1);
    }
}

// Wire: Kind, PlayerID, byte AlreadyPresent, a byte count of characters with the terminator (0
// without a name; it wraps for a name of 255 or more), then the characters.
// Retail: 0x06bf9fb0 (RemoteServer), 0x06b46730 (RemoteClient)
unsigned int CServerPlayerListPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Kind);
    stream.Put(PlayerID);
    stream.Put(AlreadyPresent);
    unsigned char count = 0;
    if (!Name.empty())
    {
        count = (unsigned char)(std::wcslen(Name.data()) + 1);
    }
    stream.Put(count);
    stream.PutBytes(Name.data(), count * sizeof(wchar_t));
    return stream.FinishEncode(outLength);
}

// A count of 0 leaves Name unchanged.
// Retail: 0x06bfa180 (RemoteServer), 0x06b46900 (RemoteClient)
unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Kind);
    stream.Get(PlayerID);
    stream.Get(AlreadyPresent);
    const unsigned char count = stream.Read<unsigned char>();
    if (count != 0)
    {
        RPCWireDecodeArray(stream, count, Name);
        // The receiver runs wcslen on the name, so a name whose last character is not 0 is
        // refused.
        if (!stream.Failed() && Name.back() != L'\0')
            stream.Fail(PACKET_DECODE_OVERRUN);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06b3a360
void CServerSetCollisionGroupsPacket::SetGroups(const std::list<CollisionGroupDesc>& source)
{
    Groups = source;
}

// Retail: 0x06bf8d00 (RemoteServer), 0x06b62b20 (RemoteClient)
unsigned int CServerSetCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    RPCWireEncodeCollisionGroups(stream, Groups);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf8dd0 (RemoteServer), 0x06b62bf0 (RemoteClient)
unsigned int CServerSetCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    RPCWireDecodeCollisionGroups(stream, Groups);
    return stream.FinishDecode(outLength);
}

// Helpers local to this file.
namespace
{
    // Duration is one byte: times 0.1 and 255, truncated; back times 2/51.
    const float RPC_SERVER_SEND_COMM_TENTH = 0.1f;
    const double RPC_SERVER_SEND_COMM_SCALE_255 = 255.0;
    const double RPC_SERVER_SEND_COMM_EXPAND = 2.0 / 51.0;

    // The order of the multiplications decides the byte in the packet.
    unsigned char RPCServerSendCommQuantize(float value)
    {
        return (unsigned char)(__int64)(
            (double)value * RPC_SERVER_SEND_COMM_TENTH * RPC_SERVER_SEND_COMM_SCALE_255);
    }

    float RPCServerSendCommExpand(unsigned char encoded)
    {
        return (float)(encoded * RPC_SERVER_SEND_COMM_EXPAND);
    }
} // namespace

// Retail: 0x06be7910 (RemoteServer), 0x06b4cd10 (RemoteClient)
CServerSendCommPacket::CServerSendCommPacket()
    : CDAPacket(FLPACKET_SERVER_SENDCOMM), ReceiverIsOwnShip(1)
{
    Body.PartIDs[COSTUME_HEAD] = 0;
    Body.PartIDs[COSTUME_BODY] = 0;
    Body.PartIDs[COSTUME_LEFT_HAND] = 0;
    Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
    Body.AccessoryCount = 0;
}

// The hands of the costume are not sent. Body.AccessoryCount must be at most
// COSTUME_ACCESSORY_CAPACITY; Encode does not test it.
// Retail: 0x06bf9370 (RemoteServer), 0x06b63190 (RemoteClient)
unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(SenderID);
    stream.Put(ReceiverID);
    stream.Put(VoiceID);
    stream.Put(ReceiverIsOwnShip);
    if (ReceiverIsOwnShip != 0)
    {
        stream.Put(Body.PartIDs[COSTUME_HEAD]);
        stream.Put(Body.PartIDs[COSTUME_BODY]);
        stream.Put((unsigned char)Body.AccessoryCount);
        for (int index = 0; index < (int)Body.AccessoryCount; ++index)
            stream.Put(Body.AccessoryIDs[index]);
    }
    stream.Put(CaptionIDs);
    const signed char textCount = (signed char)TextIDs.size();
    stream.Put(textCount);
    for (int index = 0; index < (int)textCount; ++index)
    {
        stream.Put(TextIDs[index]);
    }
    stream.Put((unsigned short)PermutationIDs);
    stream.Put(RPCServerSendCommQuantize(Duration));
    return stream.FinishEncode(outLength);
}

// The hands of the costume become 0.
// Retail: 0x06bf9690 (RemoteServer), 0x06b634b0 (RemoteClient)
unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(SenderID);
    stream.Get(ReceiverID);
    stream.Get(VoiceID);
    stream.Get(ReceiverIsOwnShip);
    if (ReceiverIsOwnShip != 0)
    {
        stream.Get(Body.PartIDs[COSTUME_HEAD]);
        stream.Get(Body.PartIDs[COSTUME_BODY]);
        Body.PartIDs[COSTUME_LEFT_HAND] = 0;
        Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
        const unsigned char countByte = stream.Read<unsigned char>();
        // A count above the eight accessory slots is refused.
        if (countByte > COSTUME_ACCESSORY_CAPACITY)
        {
            stream.Fail(PACKET_DECODE_OVERRUN);
            return stream.FinishDecode(outLength);
        }
        Body.AccessoryCount = countByte;
        for (unsigned int index = 0; index < Body.AccessoryCount; ++index)
            stream.Get(Body.AccessoryIDs[index]);
    }
    else
    {
        Body.PartIDs[COSTUME_HEAD] = 0;
        Body.PartIDs[COSTUME_BODY] = 0;
        Body.PartIDs[COSTUME_LEFT_HAND] = 0;
        Body.PartIDs[COSTUME_RIGHT_HAND] = 0;
        Body.AccessoryCount = 0;
    }
    stream.Get(CaptionIDs);
    const signed char textCount = stream.Read<signed char>();
    // The game copies the ids into a record of sixteen, so a larger count is refused. A negative
    // count fails the test for the room below.
    if (textCount > RPC_COMM_TEXT_ID_SLOTS)
        stream.Fail(PACKET_DECODE_OVERRUN);
    RPCWireDecodeArray(stream, (unsigned int)(int)textCount, TextIDs);
    PermutationIDs = stream.Read<unsigned short>();
    Duration = RPCServerSendCommExpand(stream.Read<unsigned char>());
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be7cd0 (RemoteServer), 0x06b4d0b0 (RemoteClient)
CServerMiscObjUpdatePacket::CServerMiscObjUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE), Flags(0), PlayerID(0), ObjectID(0), Rank(0),
      SystemID(0), GroupID(0), MissionID(0), MissionSetBy(0),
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

// An empty text is sent too.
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

// Only the low byte of the size.
// Retail: 0x06b45a60
void CServerMiscObjUpdatePacket::AddID(unsigned int id)
{
    Flags |= MISC_OBJ_UPDATE_FLAG_IDS;
    IDs.push_back(id);
    IDCount = (unsigned char)IDs.size();
}

// The text length is cut to 16 bits. All ids go out, not IDCount of them.
// Retail: 0x06bfa8e0 (RemoteServer), 0x06b45aa0 (RemoteClient)
unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Flags);
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0)
    {
        stream.Put(ObjectID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
    {
        stream.Put(PlayerID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
    {
        stream.Put(GroupID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
    {
        stream.Put(MissionID);
        stream.Put(MissionSetBy);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
    {
        const unsigned short length = (unsigned short)Text.size();
        stream.Put(length);
        stream.PutBytes(Text.c_str(), (unsigned int)length * sizeof(wchar_t));
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
    {
        stream.Put(Affiliation);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
    {
        stream.Put(Rank);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
    {
        stream.Put(SystemID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
    {
        stream.Put(IDCount);
        for (unsigned int id : IDs)
        {
            stream.Put(id);
        }
    }
    return stream.FinishEncode(outLength);
}

// Adds to IDs.
// Retail: 0x06bfac80 (RemoteServer), 0x06b45e40 (RemoteClient)
unsigned int CServerMiscObjUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Flags);
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0)
    {
        stream.Get(ObjectID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0)
    {
        stream.Get(PlayerID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0)
    {
        stream.Get(GroupID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0)
    {
        stream.Get(MissionID);
        stream.Get(MissionSetBy);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0)
    {
        const unsigned short length = stream.Read<unsigned short>();
        std::wstring text(length, L'\0');
        stream.GetBytes(text.data(), length * sizeof(wchar_t));
        // The text ends at its first 0.
        Text = text.c_str();
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0)
    {
        stream.Get(Affiliation);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0)
    {
        stream.Get(Rank);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0)
    {
        stream.Get(SystemID);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0)
    {
        stream.Get(IDCount);
        for (unsigned int index = 0; index < IDCount && !stream.Failed(); ++index)
        {
            IDs.push_back(stream.Read<unsigned int>());
        }
    }
    return stream.FinishDecode(outLength);
}

// Affiliation and Attitude stay uninitialised.
// Retail: 0x06be7410 (RemoteServer), 0x06b4c810 (RemoteClient)
CServerCreateSolarPacket::CServerCreateSolarPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESOLAR), Destructible(0), MarkedBy(0), NameASize(0),
      NameBSize(0) {}

// Retail: 0x06bf8820 (RemoteServer), 0x06b62640 (RemoteClient)
unsigned int CServerCreateSolarPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeCreateObject(stream, Object);
    stream.Put(Destructible);
    stream.Put(MarkedBy);
    if (!SinglePlayer())
    {
        stream.Put(Affiliation);
        RPCWirePutUnit(stream, Attitude);
        stream.Put(NameASize);
        stream.PutBytes(NameA.get(), NameASize);
        stream.Put(NameBSize);
        stream.PutBytes(NameB.get(), NameBSize);
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf8ae0 (RemoteServer), 0x06b62900 (RemoteClient)
unsigned int CServerCreateSolarPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    DecodeCreateObject(stream, Object);
    stream.Get(Destructible);
    stream.Get(MarkedBy);
    if (!SinglePlayer())
    {
        stream.Get(Affiliation);
        RPCWireGetUnit(stream, Attitude);
        RPCWireDecodeOwnedBlock(stream, NameASize, NameA);
        RPCWireDecodeOwnedBlock(stream, NameBSize, NameB);
    }
    return stream.FinishDecode(outLength);
}
