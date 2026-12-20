// The 162 packet classes and their four shared bases. PacketRegistry.cpp registers them.
// All inherit Encode and Decode from CDAPacket. Containers.cpp implements the list helpers
// and PacketDump.cpp defines the Dump overrides.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#pragma once

#include "Transport.h"
#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"
#include "Common/PubTypes.h"

#include <cfloat>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <ostream>

// The base of the five classes that carry one equipment handle pointer.
class CRPCEquipListPacket : public CDAPacket
{
protected:
    explicit CRPCEquipListPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    ~CRPCEquipListPacket() override
    {
        RPCEquipWireHandle* handle = EquipHandle;
        if (handle != nullptr)
        {
            handle->Destroy();
            ::operator delete(handle);
        }
    }
    // Allocates the handle when there is none, then deep-copies source into it
    // (Containers.cpp). False when the handle cannot be allocated or the copy is incomplete
    // (memory exhausted).
    bool AssignEquipHandle(const RPCEquipWireHandle* source);
    // The inverse, a deep copy into dest; no handle, no copy. False when the copy is
    // incomplete (memory exhausted).
    bool ExtractEquipHandle(RPCEquipWireHandle* dest) const;

    // The heap-allocated handle the list hangs off.
    RPCEquipWireHandle* EquipHandle = nullptr;
};

// The abstract base of CServerCreateShipPacket and CServerCreateSolarPacket. The
// create-object header is held as the first member of each derived payload,
// RPCCreateObjectWire (Containers.h); that type's
// constructor and destructor do this class's work: the head stores, the Common.dll list and
// DamageList constructors, and on the way out the DamageList, the list, the handle and the
// id block. Destruction order: derived body, then the payload member (header last), then
// CDAPacket.
class CRPCCreateObjectPacket : public CDAPacket
{
protected:
    explicit CRPCCreateObjectPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    ~CRPCCreateObjectPacket() override = 0;
};

// Empty: the create-object members belong to RPCCreateObjectWire and are gone by the time this
// body runs.
inline CRPCCreateObjectPacket::~CRPCCreateObjectPacket()
{
}

// The base of the two collision-group classes, CServerSetCollisionGroupsPacket and
// CClientRequestCollisionGroupsPacket; it holds their shared destructor. The derived
// constructors build the list.
class CRPCCollisionGroupPacket : public CDAPacket
{
protected:
    explicit CRPCCollisionGroupPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    ~CRPCCollisionGroupPacket() override
    {
        RPCPacketDestroyEmbeddedList(&Wire);
    }
    // Assigns source to the payload list (std::list::operator=). Called by the two senders,
    // SendServerSetCollisionGroups and IServerImpl::ReqCollisionGroups. Defined in
    // Containers.cpp. False when a node cannot be allocated (memory exhausted).
    bool AssignGroups(const std::list<CollisionGroupDesc>& source);
    // The std::list header itself.
    RPCCollisionGroupList Wire{};
};

// The base of the two classes that carry a CharacterID, CClientSelectCharacterPacket and
// CClientDestroyCharacterPacket; it holds their shared Dump.
class CRPCCharacterIDPacket : public CDAPacket
{
protected:
    explicit CRPCCharacterIDPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    void Dump(std::ostream& out) const override;
    ::CharacterID CharID;
};

// ===========================================================================
// The uniform packet classes. The classes below that have only an id and a payload, or own
// one block, are aliases of these templates; the others are written out.
// ===========================================================================

// A packet with no payload.
template<FLPacket ID>
class CLocalNoPayloadPacket : public CDAPacket
{
public:
    CLocalNoPayloadPacket() : CDAPacket(ID) {}
};

// The fill function of a packet with no payload (the senders' Fill, PayloadChannel2.h and
// PayloadChannel3.h): nothing to write.
template<FLPacket ID>
inline bool Fill(CLocalNoPayloadPacket<ID>& /*packet*/)
{
    return true;
}

// A packet whose payload starts value-initialised; the sender fills it.
template<FLPacket ID, typename PayloadType>
class CLocalPacket : public CDAPacket
{
public:
    CLocalPacket() : CDAPacket(ID) {}
    PayloadType Wire{};
};

// The buffer family of channel 1. OwnsBuffer says whether the packet frees Buffer; the
// senders choose through the ownership tags of PayloadChannel1.h.
template<FLPacket ID>
class CLocalBufferPacket : public CDAPacket
{
public:
    CLocalBufferPacket() : CDAPacket(ID) {}
    ~CLocalBufferPacket() override
    {
        if (Wire.OwnsBuffer != 0 && Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire{};
};

// A channel 2 blob; the packet always owns the block. BlobType is PayloadServerBlob or
// PayloadServerBlobReversed.
template<FLPacket ID, typename BlobType>
class CLocalBlobPacket : public CDAPacket
{
public:
    CLocalBlobPacket() : CDAPacket(ID) {}
    ~CLocalBlobPacket() override
    {
        if (Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
        }
    }
    BlobType Wire{};
};

// ===========================================================================
// Channel 1 -- the classes registered by RPCRegisterCommonPackets, in its registration order.
// ===========================================================================

// FLPACKET_COMMON_FIREWEAPON -- id 0x10002. FireWeaponInfo's constructor sets the target
// position to FLT_MAX.
using CCommonFireWeaponPacket = CLocalPacket<FLPACKET_COMMON_FIREWEAPON, FireWeaponInfo>;

// FLPACKET_COMMON_UPDATEOBJECT -- id 0x10001.
class CCommonUpdateObjectPacket : public CDAPacket
{
public:
    CCommonUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT)
    {
        Wire.Orientation.w = 1.0f;
    }
    CommonUpdateObjectInfo Wire{};
};

// FLPACKET_COMMON_CHATMSG -- id 0x10005.
class CCommonChatMsgPacket : public CDAPacket
{
public:
    CCommonChatMsgPacket() : CDAPacket(FLPACKET_COMMON_CHATMSG) {}
    ~CCommonChatMsgPacket() override
    {
        if (Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadCommonChatMsg Wire{};
};

using CCommonActivateEquipPacket = CLocalPacket<FLPACKET_COMMON_ACTIVATEEQUIP, PayloadCommonActivateEquip>;

using CCommonSetTargetPacket = CLocalPacket<FLPACKET_COMMON_SETTARGET, SetTargetInfo>;

using CCommonActivateCruisePacket = CLocalPacket<FLPACKET_COMMON_ACTIVATECRUISE, PayloadCommonActivateCruise>;

using CCommonActivateThrustersPacket = CLocalPacket<FLPACKET_COMMON_ACTIVATETHRUSTERS, PayloadCommonActivateThrusters>;

using CCommonGoTradeLanePacket = CLocalPacket<FLPACKET_COMMON_GOTRADELANE, PayloadCommonGoTradelane>;

using CCommonStopTradeLanePacket = CLocalPacket<FLPACKET_COMMON_STOPTRADELANE, PayloadCommonStopTradelane>;

using CCommonSetWeaponGroupPacket = CLocalBufferPacket<FLPACKET_COMMON_SET_WEAPON_GROUP>;

// FLPACKET_COMMON_PLAYER_TRADE -- id 0x10012.
class CCommonPlayerTradePacket : public CDAPacket
{
public:
    CCommonPlayerTradePacket() : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE)
    {
        Wire.EquipArchID = 0xffffffff;
    }
    PayloadCommonPlayerTrade Wire{};
};

using CCommonSetVisitedStatePacket = CLocalBufferPacket<FLPACKET_COMMON_SET_VISITED_STATE>;

using CCommonJettisonCargoPacket = CLocalPacket<FLPACKET_COMMON_JETTISONCARGO, PayloadCommonJettisonCargo>;

using CCommonRequestBestPathPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_BEST_PATH>;

using CCommonRequestPlayerStatsPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_PLAYER_STATS>;

// FLPACKET_COMMON_POP_UP_DIALOG -- id 0x1001b.
class CCommonPopUpDialogPacket : public CDAPacket
{
public:
    CCommonPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {}
    ~CCommonPopUpDialogPacket() override
    {
        // TextData is freed before TitleData.
        if (Wire.TextData != nullptr)
        {
            ::operator delete(Wire.TextData);
        }
        if (Wire.TitleData != nullptr)
        {
            ::operator delete(Wire.TitleData);
        }
    }
    PayloadCommonPopUpDialog Wire{};
};

using CCommonRequestGroupPositionsPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_GROUP_POSITIONS>;

using CCommonSetMissionLogPacket = CLocalBufferPacket<FLPACKET_COMMON_SET_MISSION_LOG>;

using CCommonRequestRankLevelPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_RANK_LEVEL>;

using CCommonSetInterfaceStatePacket = CLocalBufferPacket<FLPACKET_COMMON_SET_INTERFACE_STATE>;

using CCommonTractorObjectsPacket = CLocalPacket<FLPACKET_COMMON_TRACTOROBJECTS, TractorObjectsInfo>;

// ===========================================================================
// Channel 2 -- the classes registered by RPCRegisterServerPackets, in its registration order.
// ===========================================================================

// FLPACKET_SERVER_CONNECTRESPONSE -- id 0x20001.
class CServerConnectResponsePacket : public CDAPacket
{
public:
    CServerConnectResponsePacket() : CDAPacket(FLPACKET_SERVER_CONNECTRESPONSE) {}
    void Dump(std::ostream& out) const override;
    PayloadServerConnectResponse Wire{};
};

// FLPACKET_SERVER_LOGINRESPONSE -- id 0x20002.
class CServerLoginResponsePacket : public CDAPacket
{
public:
    CServerLoginResponsePacket() : CDAPacket(FLPACKET_SERVER_LOGINRESPONSE) {}
    void Dump(std::ostream& out) const override;
    PayloadServerByte Wire{};
};

// FLPACKET_SERVER_DAMAGEOBJECT -- id 0x20005.
class CDAPDamageSpaceObj : public CDAPacket
{
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT)
    {
    }
    ~CDAPDamageSpaceObj() override
    {
        // The payload holds Common.dll's DamageList itself, whose destructor runs after this
        // body.
    }
    PayloadServerDamageObject Wire{};
};

using CServerDestroyObjectPacket = CLocalPacket<FLPACKET_SERVER_DESTROYOBJECT, PayloadServerDestroyObject>;

// FLPACKET_SERVER_CREATESHIP -- id 0x20004.
class CServerCreateShipPacket : public CRPCCreateObjectPacket
{
public:
    // Wire.Header is built by RPCCreateObjectWire's constructor (the head, then its
    // std::list<CollisionGroupDesc> and its DamageList); the tail starts zero.
    CServerCreateShipPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESHIP) {}
    ~CServerCreateShipPacket() override
    {
        if (Wire.DisplayName != nullptr)
        {
            ::operator delete(Wire.DisplayName);
            Wire.DisplayName = nullptr;
        }
        if (Wire.NameBBuffer != nullptr)
        {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr)
        {
            ::operator delete(Wire.NameABuffer);
        }
        // Wire.Header's destructor and ~CDAPacket follow.
    }
    PayloadServerCreateShip Wire{};
};

using CServerRequestReturnedPacket = CLocalPacket<FLPACKET_SERVER_REQUEST_RETURNED, PayloadServerRequestReturned>;

// FLPACKET_SERVER_CHARACTERINFO -- id 0x20003.
class CDAPCharacterInfo : public CDAPacket
{
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO)
    {
        RPCPacketBuildListSentinel(&Wire.Records, sizeof(RPCCharacterInfoWireNode));
    }
    ~CDAPCharacterInfo() override
    {
        // Every record first (two id blocks, the collision list, the equipment handle, the
        // two strings, the record), then the nodes and the sentinel.
        Wire.Records.Release();
    }
    void Dump(std::ostream& out) const override;
    PayloadServerCharacterInfo Wire{};
};

// FLPACKET_SERVER_LAUNCH -- id 0x20007.
class CServerLaunchPacket : public CDAPacket
{
public:
    CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH)
    {
        Wire.Orientation.w = 1.0f;
    }
    void Dump(std::ostream& out) const override;
    ServerLaunchInfo Wire{};
};

// FLPACKET_SERVER_CHARSELECTVERIFIED -- id 0x20008.
class CServerCharSelectVerifiedPacket : public CDAPacket
{
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {}
    void Dump(std::ostream& out) const override;
    ServerCharSelectVerifiedInfo Wire{};
};

using CServerActivateObjectPacket = CLocalPacket<FLPACKET_SERVER_ACTIVATEOBJECT, PayloadServerActivateObject>;

using CServerLandPacket = CLocalPacket<FLPACKET_SERVER_LAND, ServerLandInfo>;

using CServerGFCompleteNewsBroadcastListPacket = CLocalPacket<FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, PayloadServerDword>;

using CServerGFCompleteMissionComputerListPacket = CLocalPacket<FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, PayloadServerDword>;

using CServerGFCompleteCharListPacket = CLocalPacket<FLPACKET_SERVER_GFCOMPLETECHARLIST, PayloadServerDword>;

using CServerGFCompleteScriptBehaviorListPacket = CLocalPacket<FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, PayloadServerDword>;

using CServerGFCompleteAmbientScriptListPacket = CLocalPacket<FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, PayloadServerDword>;

using CServerSystemSwitchOutPacket = CLocalPacket<FLPACKET_SERVER_SYSTEM_SWITCH_OUT, ServerSystemSwitchOutInfo>;

// FLPACKET_SERVER_SYSTEM_SWITCH_IN -- id 0x20022.
class CServerSystemSwitchInPacket : public CDAPacket
{
public:
    CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN)
    {
        Wire.Orientation.w = 1.0f;
    }
    PayloadServerSystemSwitchIn Wire{};
};

// FLPACKET_SERVER_SETSHIPARCH -- id 0x20023.
class CServerSetShipArchPacket : public CDAPacket
{
public:
    CServerSetShipArchPacket() : CDAPacket(FLPACKET_SERVER_SETSHIPARCH) {}
    PayloadServerDword Wire{};
};

// FLPACKET_SERVER_SETEQUIPMENT -- id 0x20024.
class CServerSetEquipmentPacket : public CRPCEquipListPacket
{
public:
    CServerSetEquipmentPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETEQUIPMENT) {}
    ~CServerSetEquipmentPacket() override
    {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_SERVER_SETCARGO -- id 0x20025.
class CServerSetCargoPacket : public CRPCEquipListPacket
{
public:
    CServerSetCargoPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETCARGO) {}
    ~CServerSetCargoPacket() override
    {
        // ~CRPCEquipListPacket frees the handle.
    }
};

using CServerRequestCreateShipRespPacket = CLocalPacket<FLPACKET_SERVER_REQUESTCREATESHIPRESP, PayloadServerRequestCreateShipResp>;

using CServerSetStartRoomPacket = CLocalPacket<FLPACKET_SERVER_SETSTARTROOM, PayloadServerDwordPair>;

using CServerGFDestroyCharacterPacket = CLocalPacket<FLPACKET_SERVER_GFDESTROYCHARACTER, PayloadServerDwordPair>;

using CServerGFDestroyNewsBroadcastPacket = CLocalPacket<FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, PayloadServerDwordPair>;

using CServerGFDestroyMissionComputerPacket = CLocalPacket<FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, PayloadServerDwordPair>;

using CServerGFDestroyScriptBehaviorPacket = CLocalPacket<FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, PayloadServerDwordPair>;

using CServerGFDestroyAmbientScriptPacket = CLocalPacket<FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, PayloadServerDwordPair>;

using CServerGFScriptBehaviorPacket = CLocalBlobPacket<FLPACKET_SERVER_GFSCRIPTBEHAVIOR, PayloadServerBlob>;

using CServerGFUpdateAmbientScriptPacket = CLocalBlobPacket<FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, PayloadServerBlobReversed>;

using CServerMissionSaveAPacket = CLocalPacket<FLPACKET_SERVER_MISSIONSAVEA, PayloadServerDword>;

using CServerGFUpdateMissionComputerPacket = CLocalBlobPacket<FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, PayloadServerBlob>;

using CServerGFUpdateNewsBroadcastPacket = CLocalBlobPacket<FLPACKET_SERVER_GFUPDATENEWSBROADCAST, PayloadServerBlob>;

using CServerGFMissionVendorAcceptancePacket = CLocalBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, PayloadServerBlob>;

using CServerGFMissionVendorWhyEmptyPacket = CLocalPacket<FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, PayloadServerByte>;

using CServerGFUpdateCharPacket = CLocalBlobPacket<FLPACKET_SERVER_GFUPDATECHAR, PayloadServerBlob>;

// FLPACKET_SERVER_CREATELOOT -- id 0x20028.
class CServerCreateLootPacket : public CDAPacket
{
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT)
    {
        RPCPacketBuildListSentinel(&Wire.Items, sizeof(RPCLootWireNode));
    }
    ~CServerCreateLootPacket() override
    {
        RPCPacketDestroyEmbeddedList(&Wire.Items);
    }

    // The Wire.Items list; bodies in Containers.cpp.
    // The constructor's share, for a list not built yet: dummy node pointing at itself,
    // size 0.
    void InitLootList();
    // Appends one node at the tail holding a copy of record, then increments the size. False
    // when the list has no dummy or the node cannot be allocated (memory exhausted).
    bool PushBackLoot(const RPCLootWireRecord& record);
    PayloadServerCreateLoot Wire{};
};

// FLPACKET_SERVER_SETREPUTATION -- id 0x20029.
class CServerSetReputationPacket : public CDAPacket
{
public:
    CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION)
    {
        Wire.MaskNames = SET_REPUTATION_MASK_NAMES;
        Wire.MaskAffiliation = SET_REPUTATION_MASK_AFFILIATION;
        Wire.MaskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;
        Wire.MaskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;
        Wire.MaskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;
        RPCPacketBuildListSentinel(&Wire.Relations, sizeof(RPCRelationNode));
        Wire.Affiliation = NO_AFFILIATION;
    }
    // Each relation is a separate allocation. The list helper frees only the nodes.
    ~CServerSetReputationPacket() override
    {
        // Frees every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            if (node->Value != nullptr)
            {
                ::operator delete(node->Value);
            }
        }
        if (Wire.DisplayName != nullptr)
        {
            ::operator delete(Wire.DisplayName);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);
        if (Wire.NameBBuffer != nullptr)
        {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr)
        {
            ::operator delete(Wire.NameABuffer);
        }
    }
    void Dump(std::ostream& out) const override;
    PayloadServerSetReputation Wire{};
};

using CServerAdjustAttitudePacket = CLocalPacket<FLPACKET_SERVER_ADJUSTATTITUDE, PayloadServerAdjustAttitude>;

// FLPACKET_SERVER_SETGROUPFEELINGS -- id 0x2002b.
class CServerSetGroupFeelingsPacket : public CDAPacket
{
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS)
    {
        RPCPacketBuildListSentinel(&Wire.Relations, sizeof(RPCRelationNode));
    }
    // Releases the relation values before freeing the name and list nodes.
    ~CServerSetGroupFeelingsPacket() override
    {
        // Frees every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            if (node->Value != nullptr)
            {
                ::operator delete(node->Value);
            }
        }
        if (Wire.Name != nullptr)
        {
            ::operator delete(Wire.Name);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);
    }
    PayloadServerSetGroupFeelings Wire{};
};

// FLPACKET_SERVER_CREATEMINE -- id 0x2002c.
class CServerCreateMinePacket : public CDAPacket
{
public:
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE)
    {
        Wire.Orientation.w = 1.0f;
    }
    ServerCreateProjectileInfo Wire{};
};

// FLPACKET_SERVER_CREATECOUNTER -- id 0x2002d.
class CServerCreateCounterPacket : public CDAPacket
{
public:
    CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER)
    {
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.Orientation.w = 1.0f;
    }
    ServerCreateProjectileInfo Wire{};
};

using CServerExplodeAsteroidMinePacket = CLocalPacket<FLPACKET_SERVER_EXPLODEASTEROIDMINE, MineExplosion>;

// FLPACKET_SERVER_LOADHINT -- id 0x2004d.
class CServerLoadHintPacket : public CDAPacket
{
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT) {}
    ~CServerLoadHintPacket() override
    {
        if (Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadServerLoadHint Wire{};
};

// FLPACKET_SERVER_SETDIRECTIVE -- id 0x2004e.
class CServerSetDirectivePacket : public CDAPacket
{
public:
    // The sender supplies DirectiveKind. The default dock port is -1 and no goto mode is set.
    CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE)
    {
        Wire.DockPortIndex = -1;
        Wire.GotoMode = GOTO_KIND_NONE;
    }
    PayloadServerSetDirective Wire{};
};

// FLPACKET_SERVER_CREATEGUIDED -- id 0x20037.
class CServerCreateGuidedPacket : public CDAPacket
{
public:
    CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED)
    {
        Wire.Orientation.w = 1.0f;
    }
    ServerCreateGuidedInfo Wire{};
};

using CServerItemTractoredPacket = CLocalPacket<FLPACKET_SERVER_ITEMTRACTORED, PayloadServerItemTractored>;

// FLPACKET_SERVER_SETREMOVEITEM -- id 0x2002f.
class CServerSetRemoveItemPacket : public CDAPacket
{
public:
    CServerSetRemoveItemPacket() : CDAPacket(FLPACKET_SERVER_SETREMOVEITEM)
    {
        Wire.Count = 0xffffffff;
        Wire.RemoveResult = 0xffffffff;
    }
    ~CServerSetRemoveItemPacket() override
    {
        // Nothing to free.
    }
    PayloadServerSetRemoveItem Wire{};
};

// FLPACKET_SERVER_SETADDITEM -- id 0x2002e.
class CServerSetAddItemPacket : public CDAPacket
{
public:
    CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {}
    ~CServerSetAddItemPacket() override
    {
        if (Wire.Hardpoint != nullptr)
        {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadServerSetAddItem Wire{};
};

using CServerSetCashPacket = CLocalPacket<FLPACKET_SERVER_SETCASH, PayloadServerDword>;

// FLPACKET_SERVER_REQUESTSPACESCRIPT -- id 0x20032.
class CServerRequestSpaceScriptPacket : public CDAPacket
{
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT)
    {
        Wire.CameraModeWire = 1;
    }
    ~CServerRequestSpaceScriptPacket() override
    {
        if (Wire.Name != nullptr)
        {
            ::operator delete(Wire.Name);
        }
    }
    PayloadServerRequestSpaceScript Wire{};
};

using CServerSetMissionObjectiveStatePacket = CLocalPacket<FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, PayloadServerSetMissionObjectiveState>;

using CServerCfgInterfaceNotificationPacket = CLocalPacket<FLPACKET_SERVER_CFGINTERFACENOTIFICATION, PayloadServerCfgInterfaceNotification>;

using CServerMarkObjPacket = CLocalPacket<FLPACKET_SERVER_MARKOBJ, PayloadServerMarkObj>;

// FLPACKET_SERVER_SETMISSIONOBJECTIVES -- id 0x20035.
class CServerSetMissionObjectivesPacket : public CDAPacket
{
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES)
    {
        RPCPacketBuildListSentinel(&Wire.Objectives, sizeof(RPCMissionObjectiveNode));
    }
    // Each objective owns its text. Free both before removing the list nodes.
    ~CServerSetMissionObjectivesPacket() override
    {
        // Every record, its text block before the record itself.
        RPCMissionObjectiveNode* sentinel = Wire.Objectives.Head;
        for (RPCMissionObjectiveNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            RPCMissionObjectiveRecord* record = node->Value;
            if (record != nullptr)
            {
                if (record->TextBuffer != nullptr)
                {
                    ::operator delete(record->TextBuffer);
                }
                ::operator delete(record);
            }
        }
        RPCPacketDestroyEmbeddedList(&Wire.Objectives);
        if (Wire.TextBBuffer != nullptr)
        {
            ::operator delete(Wire.TextBBuffer);
        }
        if (Wire.TextABuffer != nullptr)
        {
            ::operator delete(Wire.TextABuffer);
        }
    }
    PayloadServerSetMissionObjectives Wire{};
};

// FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- id 0x20034.
class CServerReplaceMissionObjectivePacket : public CDAPacket
{
public:
    CServerReplaceMissionObjectivePacket() : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE) {}
    ~CServerReplaceMissionObjectivePacket() override
    {
        if (Wire.TextBuffer != nullptr)
        {
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerReplaceMissionObjective Wire{};
};

using CServerSetStoryCuePacket = CLocalPacket<FLPACKET_SERVER_SET_STORY_CUE, PayloadServerDword>;

// FLPACKET_SERVER_SET_CAMERA -- id 0x2004b.
class CServerSetCameraPacket : public CDAPacket
{
public:
    CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA)
    {
        Wire.Orient.w = 1.0f;
    }
    PayloadServerSetCamera Wire{};
};

using CServerRevertCameraPacket = CLocalNoPayloadPacket<FLPACKET_SERVER_REVERT_CAMERA>;

// FLPACKET_SERVER_SET_MISSION_MESSAGE -- id 0x20045.
class CServerSetMissionMessagePacket : public CDAPacket
{
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE) {}
    ~CServerSetMissionMessagePacket() override
    {
        if (Wire.TextBuffer != nullptr)
        {
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerSetMissionMessage Wire{};
};

// FLPACKET_SERVER_REPAIROBJECT -- id 0x2003c.
class CServerRepairObjectPacket : public CDAPacket
{
public:
    CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {}
    void Dump(std::ostream& out) const override;
    PayloadServerRepairObject Wire{};
};

using CServerSetNumKillsPacket = CLocalPacket<FLPACKET_SERVER_SETNUMKILLS, PayloadServerDword>;

using CServerSetMissionSuccessesPacket = CLocalPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, PayloadServerDword>;

using CServerSetMissionFailuresPacket = CLocalPacket<FLPACKET_SERVER_SETMISSIONFAILURES, PayloadServerDword>;

// FLPACKET_SERVER_BURNFUSE -- id 0x20041.
class CServerBurnFusePacket : public CDAPacket
{
public:
    CServerBurnFusePacket() : CDAPacket(FLPACKET_SERVER_BURNFUSE)
    {
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.Lifetime = -1.0f;
    }
    ServerBurnFuseInfo Wire{};
};

// FLPACKET_SERVER_CREATESOLAR -- id 0x20042.
class CServerCreateSolarPacket : public CRPCCreateObjectPacket
{
public:
    // Wire.Header is built by RPCCreateObjectWire's constructor (the head, then Common.dll's
    // list and DamageList constructors); the tail starts zero.
    CServerCreateSolarPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESOLAR) {}
    ~CServerCreateSolarPacket() override
    {
        if (Wire.NameBBuffer != nullptr)
        {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr)
        {
            ::operator delete(Wire.NameABuffer);
        }
        // Wire.Header's destructor and ~CDAPacket follow.
    }
    PayloadServerCreateSolar Wire{};
};

// FLPACKET_SERVER_SETCOLLISIONGROUPS -- id 0x20048.
class CServerSetCollisionGroupsPacket : public CRPCCollisionGroupPacket
{
public:
    CServerSetCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS)
    {
        RPCPacketBuildListSentinel(&Wire, sizeof(RPCCollisionGroupNode));
    }
};

using CServerSetHullStatusPacket = CLocalPacket<FLPACKET_SERVER_SETHULLSTATUS, PayloadServerSetHullStatus>;

using CServerSetGuidedTargetPacket = CLocalPacket<FLPACKET_SERVER_SETGUIDEDTARGET, PayloadServerSetGuidedTarget>;

// FLPACKET_SERVER_SENDCOMM -- id 0x2004f.
class CServerSendCommPacket : public CDAPacket
{
public:
    CServerSendCommPacket() : CDAPacket(FLPACKET_SERVER_SENDCOMM)
    {
        Wire.ReceiverIsOwnShip = 1;
    }
    ~CServerSendCommPacket() override
    {
        if (Wire.TextIDs != nullptr)
        {
            ::operator delete(Wire.TextIDs);
        }
        Wire.TextIDs = nullptr;           // unconditional
    }
    PayloadServerSendComm Wire{};
};

using CServerUseItemPacket = CLocalPacket<FLPACKET_SERVER_USE_ITEM, PayloadServerUseItem>;

using CServerScanNotifyPacket = CLocalPacket<FLPACKET_SERVER_SCANNOTIFY, PayloadServerDwordPair>;

// FLPACKET_SERVER_PLAYERLIST -- id 0x20052.
class CServerPlayerListPacket : public CDAPacket
{
public:
    CServerPlayerListPacket() : CDAPacket(FLPACKET_SERVER_PLAYERLIST)
    {
        Wire.Kind = PLAYER_LIST_KIND_NONE;
    }
    ~CServerPlayerListPacket() override
    {
        // Zeroes Wire.PlayerID and, after the free, Wire.Name.
        Wire.PlayerID = 0;
        if (Wire.Name != nullptr)
        {
            ::free(Wire.Name);          // MSVCRT free, not delete
            Wire.Name = nullptr;
        }
    }
    PayloadServerPlayerList Wire{};
};

// FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE -- id 0x2003d.
class CServerRemoteObjectCargoUpdatePacket : public CRPCEquipListPacket
{
public:
    CServerRemoteObjectCargoUpdatePacket() : CRPCEquipListPacket(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE) {}
    ~CServerRemoteObjectCargoUpdatePacket() override
    {
        // ~CRPCEquipListPacket frees the handle.
    }
    // The rest of PayloadServerRemoteObjectCargoUpdate; its first field is EquipHandle.
    unsigned char Flag = 0;          // always 1 from Server.dll, never read by the receiver
    unsigned int ObjectID = 0;       // the ship whose cargo is synced
};

// FLPACKET_SERVER_MISCOBJUPDATE -- id 0x20054.
class CServerMiscObjUpdatePacket : public CDAPacket
{
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE)
    {
        Wire.Affiliation = NO_AFFILIATION;
    }
    ~CServerMiscObjUpdatePacket() override
    {
        // The vector is freed before the string: both are std members of
        // the payload, destroyed in reverse declaration order.
    }
    PayloadServerMiscObjUpdate Wire{};
};

using CServerFormationUpdatePacket = CLocalPacket<FLPACKET_SERVER_FORMATION_UPDATE, PayloadServerFormationUpdate>;

// FLPACKET_SERVER_OBJECTCARGOUPDATE -- id 0x20055.
class CServerObjectCargoUpdatePacket : public CDAPacket
{
public:
    CServerObjectCargoUpdatePacket() : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE)
    {
        Wire.Count = 1;
        Wire.Status = 1.0f;
    }
    ~CServerObjectCargoUpdatePacket() override
    {
        // Nothing to free.
    }
    PayloadServerObjectCargoUpdate Wire{};
};

// FLPACKET_SERVER_SENDNNMESSAGE -- id 0x20056.
class CServerSendNNMessagePacket : public CDAPacket
{
public:
    CServerSendNNMessagePacket() : CDAPacket(FLPACKET_SERVER_SENDNNMESSAGE) {}
    PayloadServerDword Wire{};
};

using CServerSetMusicPacket = CLocalPacket<FLPACKET_SERVER_SET_MUSIC, PayloadServerSetMusic>;

using CServerCancelMusicPacket = CLocalNoPayloadPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

using CServerPlaySoundEffectPacket = CLocalPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, PayloadServerDword>;

// ===========================================================================
// Channel 3 -- the classes registered by RPCRegisterClientPackets, in its registration order.
// ===========================================================================

using CClientRequestChangeCashPacket = CLocalPacket<FLPACKET_CLIENT_REQCHANGECASH, PayloadClientDword>;

using CClientRequestSetCashPacket = CLocalPacket<FLPACKET_CLIENT_REQSETCASH, PayloadClientDword>;

// FLPACKET_CLIENT_REQREMOVEITEM -- id 0x30019.
class CClientRequestRemoveItemPacket : public CDAPacket
{
public:
    CClientRequestRemoveItemPacket() : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM)
    {
        Wire.Count = 0xffffffff;
    }
    ~CClientRequestRemoveItemPacket() override
    {
        // Nothing to free.
    }
    PayloadClientReqRemoveItem Wire{};
};

// FLPACKET_CLIENT_REQMODIFYITEM -- id 0x3001a.
class CClientRequestModifyItemPacket : public CDAPacket
{
public:
    CClientRequestModifyItemPacket() : CDAPacket(FLPACKET_CLIENT_REQMODIFYITEM) {}
    ~CClientRequestModifyItemPacket() override
    {
        if (Wire.Hardpoint != nullptr)
        {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqModifyItem Wire{};
};

// FLPACKET_CLIENT_REQCARGO -- id 0x30017.
class CClientRequestCargoPacket : public CRPCEquipListPacket
{
public:
    CClientRequestCargoPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQCARGO) {}
    ~CClientRequestCargoPacket() override
    {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_CLIENT_REQADDITEM -- id 0x30018.
class CClientRequestAddItemPacket : public CDAPacket
{
public:
    CClientRequestAddItemPacket() : CDAPacket(FLPACKET_CLIENT_REQADDITEM) {}
    ~CClientRequestAddItemPacket() override
    {
        if (Wire.Hardpoint != nullptr)
        {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqAddItem Wire{};
};

using CClientRequestShipArchPacket = CLocalPacket<FLPACKET_CLIENT_REQSHIPARCH, PayloadClientDword>;

// FLPACKET_CLIENT_REQEQUIPMENT -- id 0x30016.
class CClientRequestEquipmentPacket : public CRPCEquipListPacket
{
public:
    CClientRequestEquipmentPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQEQUIPMENT) {}
    ~CClientRequestEquipmentPacket() override
    {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_CLIENT_MUNCOLLISION -- id 0x30003.
class CClientMunitionCollisionPacket : public CDAPacket
{
public:
    CClientMunitionCollisionPacket() : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION)
    {
        Wire.SubObjID = SUBOBJ_ID_NONE;
    }
    SPMunitionCollisionInfo Wire{};
};

using CClientBadlandsObjectCollisionPacket = CLocalPacket<FLPACKET_CLIENT_BADLANDSOBJCOLLISION, PayloadClientBadLandsObjCollision>;

using CClientObjectCollisionPacket = CLocalPacket<FLPACKET_CLIENT_OBJCOLLISION, SPObjCollisionInfo>;

using CClientRequestEventPacket = CLocalPacket<FLPACKET_CLIENT_REQUEST_EVENT, PayloadClientRequestEvent>;

using CClientRequestCancelPacket = CLocalPacket<FLPACKET_CLIENT_REQUEST_CANCEL, PayloadClientRequestCancel>;

using CClientCargoScanPacket = CLocalPacket<FLPACKET_CLIENT_CARGOSCAN, PayloadClientScanCargo>;

// FLPACKET_CLIENT_REQUESTLAUNCH -- id 0x30004.
class CClientRequestLaunchPacket : public CDAPacket
{
public:
    CClientRequestLaunchPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLAUNCH) {}
    void Dump(std::ostream& out) const override;
    PayloadClientDword Wire{};
};

using CClientRequestCharInfoPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_REQUESTCHARINFO>;

using CClientSkipAutosavePacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_SKIP_AUTOSAVE>;

// FLPACKET_CLIENT_SELECTCHARACTER -- id 0x30006.
class CClientSelectCharacterPacket : public CRPCCharacterIDPacket
{
public:
    CClientSelectCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_SELECTCHARACTER) {}
};

using CClientCommCompletePacket = CLocalPacket<FLPACKET_CLIENT_COMMCOMPLETE, PayloadClientCommComplete>;

using CClientRequestNewCharInfoPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_REQUESTNEWCHARINFO>;

// FLPACKET_CLIENT_CREATENEWCHAR -- id 0x30039.
class CClientCreateNewCharacterPacket : public CDAPacket
{
public:
    CClientCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {}
    void Dump(std::ostream& out) const override;
    PayloadClientCreateNewChar Wire{};
};

// FLPACKET_CLIENT_DESTROYCHAR -- id 0x3003a.
class CClientDestroyCharacterPacket : public CRPCCharacterIDPacket
{
public:
    CClientDestroyCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_DESTROYCHAR) {}
};

// FLPACKET_CLIENT_LOGIN -- id 0x30001.
class CClientLoginPacket : public CDAPacket
{
public:
    CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}
    void Dump(std::ostream& out) const override;
    PayloadClientLogin Wire{};
};

using CClientEnterBasePacket = CLocalPacket<FLPACKET_CLIENT_ENTERBASE, PayloadClientDword>;

using CClientRequestBaseInfoPacket = CLocalPacket<FLPACKET_CLIENT_REQUESTBASEINFO, PayloadClientInfoRequest>;

using CClientRequestLocationInfoPacket = CLocalPacket<FLPACKET_CLIENT_REQUESTLOCATIONINFO, PayloadClientInfoRequest>;

using CClientGFRequestShipInfoPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_GFREQUESTSHIPINFO>;

using CClientSystemSwitchOutCompletePacket = CLocalPacket<FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, PayloadClientDword>;

using CClientExitBasePacket = CLocalPacket<FLPACKET_CLIENT_EXITBASE, PayloadClientDword>;

using CClientEnterLocationPacket = CLocalPacket<FLPACKET_CLIENT_ENTERLOCATION, PayloadClientDword>;

using CClientExitLocationPacket = CLocalPacket<FLPACKET_CLIENT_EXITLOCATION, PayloadClientDword>;

using CClientRequestCreateShipPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_REQUESTCREATESHIP>;

using CClientInterfaceItemUsedPacket = CLocalPacket<FLPACKET_CLIENT_INTERFACEITEMUSED, PayloadClientDword>;

// FLPACKET_CLIENT_RTCDONE -- id 0x30047.
class CClientRTCDonePacket : public CDAPacket
{
public:
    CClientRTCDonePacket() : CDAPacket(FLPACKET_CLIENT_RTCDONE) {}
    PayloadClientDword Wire{};
};

using CClientAbortMissionPacket = CLocalPacket<FLPACKET_CLIENT_ABORT_MISSION, PayloadClientDword>;

using CClientLaunchCompletePacket = CLocalPacket<FLPACKET_CLIENT_LAUNCHCOMPLETE, PayloadClientLaunchComplete>;

using CClientJumpInCompletePacket = CLocalPacket<FLPACKET_CLIENT_JUMPINCOMPLETE, PayloadClientJumpInComplete>;

using CClientHailPacket = CLocalPacket<FLPACKET_CLIENT_HAIL, PayloadClientHail>;

using CClientGFGoodBuyPacket = CLocalPacket<FLPACKET_CLIENT_GFGOODBUY, PayloadClientGFGoodBuy>;

using CClientGFGoodSellPacket = CLocalPacket<FLPACKET_CLIENT_GFGOODSELL, PayloadClientDwordTriple>;

using CClientGFGoodVaporizedPacket = CLocalPacket<FLPACKET_CLIENT_GFGOODVAPORIZED, PayloadClientDwordTriple>;

using CClientGFSelectObjectPacket = CLocalPacket<FLPACKET_CLIENT_GFSELECTOBJECT, PayloadClientDword>;

// FLPACKET_CLIENT_SAVEGAME -- id 0x3001e.
class CClientSaveGamePacket : public CDAPacket
{
public:
    CClientSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {}
    // Description starts null, so a packet released before the sender stored a description
    // frees nothing.
    ~CClientSaveGamePacket() override
    {
        if (Wire.Description != nullptr)
        {
            ::operator delete(Wire.Description);
        }
    }
    PayloadClientSaveGame Wire{};
};

using CClientMineAsteroidPacket = CLocalPacket<FLPACKET_CLIENT_MINEASTEROID, PayloadClientMineAsteroid>;

using CClientMissionResponsePacket = CLocalPacket<FLPACKET_CLIENT_MISSIONRESPONSE, PayloadClientMissionResponse>;

// FLPACKET_CLIENT_TRADERESPONSE -- id 0x30027.
class CClientTradeResponsePacket : public CDAPacket
{
public:
    CClientTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {}
    ~CClientTradeResponsePacket() override
    {
        ::operator delete(Wire.Buffer);   // no test
        Wire.Buffer = nullptr;
    }
    PayloadClientBlob Wire{};
};

// FLPACKET_CLIENT_DBGCREATESHIP -- id 0x30022.
class CClientDebugCreateShipPacket : public CDAPacket
{
public:
    CClientDebugCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP)
    {
        Wire.Orientation.w = 1.0f;
    }
    ~CClientDebugCreateShipPacket() override
    {
        if (Wire.NameChars != nullptr)
        {
            ::operator delete(Wire.NameChars);
        }
        if (Wire.BlockA != nullptr)
        {
            ::operator delete(Wire.BlockA);
        }
        if (Wire.BlockB != nullptr)
        {
            ::operator delete(Wire.BlockB);
        }
        if (Wire.DwordArray != nullptr)
        {
            ::operator delete(Wire.DwordArray);
        }
    }
    PayloadClientDbgCreateShip Wire{};
};

using CClientDebugLoadSystemPacket = CLocalBlobPacket<FLPACKET_CLIENT_DBGLOADSYSTEM, PayloadServerBlobReversed>;

// FLPACKET_CLIENT_DBGFREESYSTEM -- id 0x3002e.
class CClientDebugFreeSystemPacket : public CDAPacket
{
public:
    CClientDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {}
    ~CClientDebugFreeSystemPacket() override
    {
        // Nothing to free.
    }
};

using CClientDockPacket = CLocalPacket<FLPACKET_CLIENT_DOCK, PayloadClientDword>;

using CClientDebugConsolePacket = CLocalPacket<FLPACKET_CLIENT_DBGCONSOLE, PayloadClientDbgConsole>;

using CClientDebugDestroyObjectPacket = CLocalPacket<FLPACKET_CLIENT_DBGDESTROYOBJECT, PayloadClientDbgDestroyObject>;

using CClientDebugRelocateShipPacket = CLocalPacket<FLPACKET_CLIENT_DBGRELOCATE_SHIP, PayloadClientDbgRelocateShip>;

using CClientSetManeuverPacket = CLocalPacket<FLPACKET_CLIENT_SETMANEUVER, PayloadClientDwordTriple>;

// FLPACKET_CLIENT_REQCOLLISIONGROUPS -- id 0x30036.
class CClientRequestCollisionGroupsPacket : public CRPCCollisionGroupPacket
{
public:
    CClientRequestCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS)
    {
        RPCPacketBuildListSentinel(&Wire, sizeof(RPCCollisionGroupNode));
    }
};

using CClientRequestHullStatusPacket = CLocalPacket<FLPACKET_CLIENT_REQHULLSTATUS, PayloadClientFloat>;

using CClientRequestUseItemPacket = CLocalPacket<FLPACKET_CLIENT_REQUEST_USE_ITEM, PayloadClientUseItem>;

using CClientRequestInvincibilityPacket = CLocalPacket<FLPACKET_CLIENT_REQINVINCIBILITY, PayloadClientInvincibility>;

using CClientMissionSaveBPacket = CLocalPacket<FLPACKET_CLIENT_MISSIONSAVEB, PayloadClientDword>;

// FLPACKET_CLIENT_REQDIFFICULTYSCALE -- id 0x30046.
class CClientRequestDifficultyScalePacket : public CDAPacket
{
public:
    CClientRequestDifficultyScalePacket() : CDAPacket(FLPACKET_CLIENT_REQDIFFICULTYSCALE)
    {
        Wire.Field_0x00 = 1.0f;
    }
    PayloadClientFloat Wire{};
};
