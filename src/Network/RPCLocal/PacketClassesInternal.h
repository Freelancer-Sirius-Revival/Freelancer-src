// The 162 packet classes and their bases. PacketRegistry.cpp registers them; the Dump functions
// are in PacketDump.cpp. The packets never leave the process, so none has an Encode or a Decode
// of its own.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#pragma once

#include "TransportInternal.h"
#include "ContainersInternal.h"
#include "PayloadChannel1RecordsInternal.h"
#include "PayloadChannel2RecordsInternal.h"
#include "PayloadChannel3RecordsInternal.h"
#include "Common/CmnMisc.h"
#include "Common/DirectiveOps.h"
#include "Common/PubTypes.h"

#include <cfloat>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <ostream>

// The base of CREATESHIP and CREATESOLAR. Both payloads start with an RPCCreateObjectWire.
class CRPCCreateObjectPacket : public CDAPacket
{
protected:
    explicit CRPCCreateObjectPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    ~CRPCCreateObjectPacket() override = 0;
};

inline CRPCCreateObjectPacket::~CRPCCreateObjectPacket()
{
}

// The base of the two packets with a CharacterID.
class CRPCCharacterIDPacket : public CDAPacket
{
protected:
    explicit CRPCCharacterIDPacket(unsigned int packetID) : CDAPacket(packetID) {}
public:
    void Dump(std::ostream& out) const override;
    ::CharacterID CharID;
};

// The classes that have only an id and a payload, or own one block, are aliases of the following
// templates.

template<FLPacket ID>
class CLocalNoPayloadPacket : public CDAPacket
{
public:
    CLocalNoPayloadPacket() : CDAPacket(ID) {}
};

template<FLPacket ID>
inline void Fill(CLocalNoPayloadPacket<ID>& /*packet*/)
{
}

// The payload starts with zeroes or its own defaults.
template<FLPacket ID, typename PayloadType>
class CLocalPacket : public CDAPacket
{
public:
    CLocalPacket() : CDAPacket(ID) {}
    PayloadType Wire{};
};

// The packets of channel 1 with one byte block. OwnsBuffer says whether the packet frees it.
template<FLPacket ID>
class CLocalBufferPacket : public CDAPacket
{
public:
    CLocalBufferPacket() : CDAPacket(ID) {}
    ~CLocalBufferPacket() override
    {
        if (Wire.OwnsBuffer && Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadCommonBuffer Wire{};
};

// The packets with a block that they always own. BlobType is PayloadServerBlob or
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

// Channel 1.

// FireWeaponInfo's constructor sets the target position to FLT_MAX.
using CCommonFireWeaponPacket = CLocalPacket<FLPACKET_COMMON_FIREWEAPON, FireWeaponInfo>;

class CCommonUpdateObjectPacket : public CDAPacket
{
public:
    CCommonUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT)
    {
        Wire.Orientation.w = 1.0f;
    }
    CommonUpdateObjectInfo Wire{};
};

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

constexpr unsigned int NO_TRADE_EQUIPMENT = 0xffffffff;

class CCommonPlayerTradePacket : public CDAPacket
{
public:
    CCommonPlayerTradePacket() : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE)
    {
        Wire.EquipArchID = NO_TRADE_EQUIPMENT;
    }
    PayloadCommonPlayerTrade Wire{};
};

using CCommonSetVisitedStatePacket = CLocalBufferPacket<FLPACKET_COMMON_SET_VISITED_STATE>;

using CCommonJettisonCargoPacket = CLocalPacket<FLPACKET_COMMON_JETTISONCARGO, PayloadCommonJettisonCargo>;

using CCommonRequestBestPathPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_BEST_PATH>;

using CCommonRequestPlayerStatsPacket = CLocalBufferPacket<FLPACKET_COMMON_REQUEST_PLAYER_STATS>;

class CCommonPopUpDialogPacket : public CDAPacket
{
public:
    CCommonPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {}
    ~CCommonPopUpDialogPacket() override
    {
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

// Channel 2.

class CServerConnectResponsePacket : public CDAPacket
{
public:
    CServerConnectResponsePacket() : CDAPacket(FLPACKET_SERVER_CONNECTRESPONSE) {}
    void Dump(std::ostream& out) const override;
    PayloadServerConnectResponse Wire{};
};

class CServerLoginResponsePacket : public CDAPacket
{
public:
    CServerLoginResponsePacket() : CDAPacket(FLPACKET_SERVER_LOGINRESPONSE) {}
    void Dump(std::ostream& out) const override;
    PayloadServerByte Wire{};
};

class CDAPDamageSpaceObj : public CDAPacket
{
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT)
    {
    }
    PayloadServerDamageObject Wire{};
};

using CServerDestroyObjectPacket = CLocalPacket<FLPACKET_SERVER_DESTROYOBJECT, PayloadServerDestroyObject>;

class CServerCreateShipPacket : public CRPCCreateObjectPacket
{
public:
    CServerCreateShipPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESHIP) {}
    ~CServerCreateShipPacket() override
    {
        if (Wire.DisplayName != nullptr)
        {
            ::operator delete(Wire.DisplayName);
        }
        if (Wire.NameBBuffer != nullptr)
        {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr)
        {
            ::operator delete(Wire.NameABuffer);
        }
    }
    PayloadServerCreateShip Wire{};
};

using CServerRequestReturnedPacket = CLocalPacket<FLPACKET_SERVER_REQUEST_RETURNED, PayloadServerRequestReturned>;

class CDAPCharacterInfo : public CDAPacket
{
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {}
    void Dump(std::ostream& out) const override;
    PayloadServerCharacterInfo Wire{};
};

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

class CServerSystemSwitchInPacket : public CDAPacket
{
public:
    CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN)
    {
        Wire.Orientation.w = 1.0f;
    }
    PayloadServerSystemSwitchIn Wire{};
};

class CServerSetShipArchPacket : public CDAPacket
{
public:
    CServerSetShipArchPacket() : CDAPacket(FLPACKET_SERVER_SETSHIPARCH) {}
    PayloadServerDword Wire{};
};

using CServerSetEquipmentPacket = CLocalPacket<FLPACKET_SERVER_SETEQUIPMENT, RPCEquipWireList>;

using CServerSetCargoPacket = CLocalPacket<FLPACKET_SERVER_SETCARGO, RPCEquipWireList>;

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

using CServerCreateLootPacket = CLocalPacket<FLPACKET_SERVER_CREATELOOT, PayloadServerCreateLoot>;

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
        Wire.Affiliation = NO_AFFILIATION;
    }
    ~CServerSetReputationPacket() override
    {
        if (Wire.DisplayName != nullptr)
        {
            ::operator delete(Wire.DisplayName);
        }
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

class CServerSetGroupFeelingsPacket : public CDAPacket
{
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {}
    ~CServerSetGroupFeelingsPacket() override
    {
        if (Wire.Name != nullptr)
        {
            ::operator delete(Wire.Name);
        }
    }
    PayloadServerSetGroupFeelings Wire{};
};

class CServerCreateMinePacket : public CDAPacket
{
public:
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE)
    {
        Wire.Orientation.w = 1.0f;
    }
    ServerCreateProjectileInfo Wire{};
};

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

class CServerLoadHintPacket : public CDAPacket
{
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT) {}
    ~CServerLoadHintPacket() override
    {
        if (Wire.Buffer != nullptr)
        {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerLoadHint Wire{};
};

class CServerSetDirectivePacket : public CDAPacket
{
public:
    // The defaults of the fields that the sender does not set.
    CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE)
    {
        Wire.DockPortIndex = pub::AI::NO_DOCK_PORT;
        Wire.GotoMode = GOTO_KIND_NONE;
    }
    PayloadServerSetDirective Wire{};
};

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

constexpr unsigned int UNSET_REMOVE_ITEM_COUNT = 0xffffffff;
constexpr unsigned int UNSET_REMOVE_ITEM_RESULT = 0xffffffff;

class CServerSetRemoveItemPacket : public CDAPacket
{
public:
    CServerSetRemoveItemPacket() : CDAPacket(FLPACKET_SERVER_SETREMOVEITEM)
    {
        Wire.Count = UNSET_REMOVE_ITEM_COUNT;
        Wire.RemoveResult = UNSET_REMOVE_ITEM_RESULT;
    }
    PayloadServerSetRemoveItem Wire{};
};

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

class CServerRequestSpaceScriptPacket : public CDAPacket
{
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT)
    {
        Wire.CameraModeWire = SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM;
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

class CServerSetMissionObjectivesPacket : public CDAPacket
{
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {}
    ~CServerSetMissionObjectivesPacket() override
    {
        for (const RPCMissionObjectiveRecord& record : Wire.Objectives)
        {
            ::operator delete(record.TextBuffer);
        }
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

constexpr float DEFAULT_FUSE_LIFETIME = -1.0f;

class CServerBurnFusePacket : public CDAPacket
{
public:
    CServerBurnFusePacket() : CDAPacket(FLPACKET_SERVER_BURNFUSE)
    {
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.Lifetime = DEFAULT_FUSE_LIFETIME;
    }
    ServerBurnFuseInfo Wire{};
};

class CServerCreateSolarPacket : public CRPCCreateObjectPacket
{
public:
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
    }
    PayloadServerCreateSolar Wire{};
};

using CServerSetCollisionGroupsPacket = CLocalPacket<FLPACKET_SERVER_SETCOLLISIONGROUPS, std::list<CollisionGroupDesc>>;

using CServerSetHullStatusPacket = CLocalPacket<FLPACKET_SERVER_SETHULLSTATUS, PayloadServerSetHullStatus>;

using CServerSetGuidedTargetPacket = CLocalPacket<FLPACKET_SERVER_SETGUIDEDTARGET, PayloadServerSetGuidedTarget>;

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
    }
    PayloadServerSendComm Wire{};
};

using CServerUseItemPacket = CLocalPacket<FLPACKET_SERVER_USE_ITEM, PayloadServerUseItem>;

using CServerScanNotifyPacket = CLocalPacket<FLPACKET_SERVER_SCANNOTIFY, PayloadServerDwordPair>;

class CServerPlayerListPacket : public CDAPacket
{
public:
    CServerPlayerListPacket() : CDAPacket(FLPACKET_SERVER_PLAYERLIST)
    {
        Wire.Kind = PLAYER_LIST_KIND_NONE;
    }
    ~CServerPlayerListPacket() override
    {
        if (Wire.Name != nullptr)
        {
            ::free(Wire.Name);          // made with _wcsdup
        }
    }
    PayloadServerPlayerList Wire{};
};

using CServerRemoteObjectCargoUpdatePacket = CLocalPacket<FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, PayloadServerRemoteObjectCargoUpdate>;

class CServerMiscObjUpdatePacket : public CDAPacket
{
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE)
    {
        Wire.Affiliation = NO_AFFILIATION;
    }
    PayloadServerMiscObjUpdate Wire{};
};

using CServerFormationUpdatePacket = CLocalPacket<FLPACKET_SERVER_FORMATION_UPDATE, PayloadServerFormationUpdate>;

class CServerObjectCargoUpdatePacket : public CDAPacket
{
public:
    CServerObjectCargoUpdatePacket() : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE)
    {
        Wire.Count = 1;
        Wire.Status = 1.0f;
    }
    PayloadServerObjectCargoUpdate Wire{};
};

class CServerSendNNMessagePacket : public CDAPacket
{
public:
    CServerSendNNMessagePacket() : CDAPacket(FLPACKET_SERVER_SENDNNMESSAGE) {}
    PayloadServerDword Wire{};
};

using CServerSetMusicPacket = CLocalPacket<FLPACKET_SERVER_SET_MUSIC, PayloadServerSetMusic>;

using CServerCancelMusicPacket = CLocalNoPayloadPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

using CServerPlaySoundEffectPacket = CLocalPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, PayloadServerDword>;

// Channel 3.

using CClientRequestChangeCashPacket = CLocalPacket<FLPACKET_CLIENT_REQCHANGECASH, PayloadClientDword>;

using CClientRequestSetCashPacket = CLocalPacket<FLPACKET_CLIENT_REQSETCASH, PayloadClientDword>;

class CClientRequestRemoveItemPacket : public CDAPacket
{
public:
    CClientRequestRemoveItemPacket() : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM)
    {
        Wire.Count = UNSET_REMOVE_ITEM_COUNT;
    }
    PayloadClientReqRemoveItem Wire{};
};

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

using CClientRequestCargoPacket = CLocalPacket<FLPACKET_CLIENT_REQCARGO, RPCEquipWireList>;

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

using CClientRequestEquipmentPacket = CLocalPacket<FLPACKET_CLIENT_REQEQUIPMENT, RPCEquipWireList>;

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

class CClientRequestLaunchPacket : public CDAPacket
{
public:
    CClientRequestLaunchPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLAUNCH) {}
    void Dump(std::ostream& out) const override;
    PayloadClientDword Wire{};
};

using CClientRequestCharInfoPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_REQUESTCHARINFO>;

using CClientSkipAutosavePacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_SKIP_AUTOSAVE>;

class CClientSelectCharacterPacket : public CRPCCharacterIDPacket
{
public:
    CClientSelectCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_SELECTCHARACTER) {}
};

using CClientCommCompletePacket = CLocalPacket<FLPACKET_CLIENT_COMMCOMPLETE, PayloadClientCommComplete>;

using CClientRequestNewCharInfoPacket = CLocalNoPayloadPacket<FLPACKET_CLIENT_REQUESTNEWCHARINFO>;

class CClientCreateNewCharacterPacket : public CDAPacket
{
public:
    CClientCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {}
    void Dump(std::ostream& out) const override;
    PayloadClientCreateNewChar Wire{};
};

class CClientDestroyCharacterPacket : public CRPCCharacterIDPacket
{
public:
    CClientDestroyCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_DESTROYCHAR) {}
};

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

class CClientSaveGamePacket : public CDAPacket
{
public:
    CClientSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {}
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

class CClientTradeResponsePacket : public CDAPacket
{
public:
    CClientTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {}
    ~CClientTradeResponsePacket() override
    {
        ::operator delete(Wire.Buffer);
    }
    PayloadClientBlob Wire{};
};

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

class CClientDebugFreeSystemPacket : public CDAPacket
{
public:
    CClientDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {}
};

using CClientDockPacket = CLocalPacket<FLPACKET_CLIENT_DOCK, PayloadClientDword>;

using CClientDebugConsolePacket = CLocalPacket<FLPACKET_CLIENT_DBGCONSOLE, PayloadClientDbgConsole>;

using CClientDebugDestroyObjectPacket = CLocalPacket<FLPACKET_CLIENT_DBGDESTROYOBJECT, PayloadClientDbgDestroyObject>;

using CClientDebugRelocateShipPacket = CLocalPacket<FLPACKET_CLIENT_DBGRELOCATE_SHIP, PayloadClientDbgRelocateShip>;

using CClientSetManeuverPacket = CLocalPacket<FLPACKET_CLIENT_SETMANEUVER, PayloadClientDwordTriple>;

using CClientRequestCollisionGroupsPacket = CLocalPacket<FLPACKET_CLIENT_REQCOLLISIONGROUPS, std::list<CollisionGroupDesc>>;

using CClientRequestHullStatusPacket = CLocalPacket<FLPACKET_CLIENT_REQHULLSTATUS, PayloadClientFloat>;

using CClientRequestUseItemPacket = CLocalPacket<FLPACKET_CLIENT_REQUEST_USE_ITEM, PayloadClientUseItem>;

using CClientRequestInvincibilityPacket = CLocalPacket<FLPACKET_CLIENT_REQINVINCIBILITY, PayloadClientInvincibility>;

using CClientMissionSaveBPacket = CLocalPacket<FLPACKET_CLIENT_MISSIONSAVEB, PayloadClientDword>;

class CClientRequestDifficultyScalePacket : public CDAPacket
{
public:
    CClientRequestDifficultyScalePacket() : CDAPacket(FLPACKET_CLIENT_REQDIFFICULTYSCALE)
    {
        Wire.Value = 1.0f;
    }
    PayloadClientFloat Wire{};
};
