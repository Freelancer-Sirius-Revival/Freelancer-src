// The three channel registration functions for the 162 packet classes in PacketClasses.h.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#include "Transport.h"
#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE, the default of three word fields

#include <cstdlib>
#include <new>
#include <ostream>

#include "PacketClasses.h"

// THE HIERARCHY:
//   * CRPCRefObject, the refcounted root;
//   * CDAPacket, with its encode, decode and a no-op dump;
//   * CRPCCreateObjectPacket, an abstract create-object class whose destructor part is
//     inlined into CREATESHIP's and CREATESOLAR's;
//   * CRPCEquipListPacket, the equipment-list class under five classes whose own
//     destructor only resets the vtable pointer and goes on to it;
//   * the 162 concrete classes, C<Channel><Name>Packet.
//
// FACTORIES. All 162 have the same body: clear *outPacket, operator new, return 5 on
// failure, construct, store, return 0.
// RPCPacketFactory<T> (RPC/Packet.h) is that body.
//
// CONSTRUCTORS store the fields listed per class and nothing else; operator new does not
// zero. The base stores (a 1, the packet id and three zeroes) are CRPCRefObject's and
// CDAPacket's. A byte that holds no value (the empty allocator object of an MSVCP60
// container, for one) is stored as 0; nothing ever reads it.
//
// DESTRUCTORS end with the implicit call to ~CDAPacket. A class without one shares the common
// scalar destructor.
//
// ENCODE / DECODE are CDAPacket's own in every class. DUMP is the class's own, with its
// body in PacketDump.cpp; 150 classes keep the no-op dump.

// Types and helpers local to this file.
namespace
{
    // What the three registrators return.
    constexpr int REGISTER_OK = 0;
    constexpr int REGISTER_NULL_FACTORY = 4;

    // One packet type: its id, the name DumpStats prints (the enumerator's spelling) and its
    // factory.
    struct PacketRegistration
    {
        FLPacket ID;
        const char* Name;
        PacketFactoryFn Factory;
    };

#define RPC_PACKET(id, PacketType) { id, #id, &RPCPacketFactory<PacketType> }

    // Channel 1, FLPACKET_COMMON_*.
    const PacketRegistration COMMON_PACKETS[] = {
        RPC_PACKET(FLPACKET_COMMON_FIREWEAPON, CCommonFireWeaponPacket),
        RPC_PACKET(FLPACKET_COMMON_UPDATEOBJECT, CCommonUpdateObjectPacket),
        RPC_PACKET(FLPACKET_COMMON_CHATMSG, CCommonChatMsgPacket),
        RPC_PACKET(FLPACKET_COMMON_ACTIVATEEQUIP, CCommonActivateEquipPacket),
        RPC_PACKET(FLPACKET_COMMON_SETTARGET, CCommonSetTargetPacket),
        RPC_PACKET(FLPACKET_COMMON_ACTIVATECRUISE, CCommonActivateCruisePacket),
        RPC_PACKET(FLPACKET_COMMON_ACTIVATETHRUSTERS, CCommonActivateThrustersPacket),
        RPC_PACKET(FLPACKET_COMMON_GOTRADELANE, CCommonGoTradeLanePacket),
        RPC_PACKET(FLPACKET_COMMON_STOPTRADELANE, CCommonStopTradeLanePacket),
        RPC_PACKET(FLPACKET_COMMON_SET_WEAPON_GROUP, CCommonSetWeaponGroupPacket),
        RPC_PACKET(FLPACKET_COMMON_PLAYER_TRADE, CCommonPlayerTradePacket),
        RPC_PACKET(FLPACKET_COMMON_SET_VISITED_STATE, CCommonSetVisitedStatePacket),
        RPC_PACKET(FLPACKET_COMMON_JETTISONCARGO, CCommonJettisonCargoPacket),
        RPC_PACKET(FLPACKET_COMMON_REQUEST_BEST_PATH, CCommonRequestBestPathPacket),
        RPC_PACKET(FLPACKET_COMMON_REQUEST_PLAYER_STATS, CCommonRequestPlayerStatsPacket),
        RPC_PACKET(FLPACKET_COMMON_POP_UP_DIALOG, CCommonPopUpDialogPacket),
        RPC_PACKET(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, CCommonRequestGroupPositionsPacket),
        RPC_PACKET(FLPACKET_COMMON_SET_MISSION_LOG, CCommonSetMissionLogPacket),
        RPC_PACKET(FLPACKET_COMMON_REQUEST_RANK_LEVEL, CCommonRequestRankLevelPacket),
        RPC_PACKET(FLPACKET_COMMON_SET_INTERFACE_STATE, CCommonSetInterfaceStatePacket),
        RPC_PACKET(FLPACKET_COMMON_TRACTOROBJECTS, CCommonTractorObjectsPacket),
    };

    // Channel 2, FLPACKET_SERVER_*.
    const PacketRegistration SERVER_PACKETS[] = {
        RPC_PACKET(FLPACKET_SERVER_CONNECTRESPONSE, CServerConnectResponsePacket),
        RPC_PACKET(FLPACKET_SERVER_LOGINRESPONSE, CServerLoginResponsePacket),
        RPC_PACKET(FLPACKET_SERVER_DAMAGEOBJECT, CDAPDamageSpaceObj),
        RPC_PACKET(FLPACKET_SERVER_DESTROYOBJECT, CServerDestroyObjectPacket),
        RPC_PACKET(FLPACKET_SERVER_CREATESHIP, CServerCreateShipPacket),
        RPC_PACKET(FLPACKET_SERVER_REQUEST_RETURNED, CServerRequestReturnedPacket),
        RPC_PACKET(FLPACKET_SERVER_CHARACTERINFO, CDAPCharacterInfo),
        RPC_PACKET(FLPACKET_SERVER_LAUNCH, CServerLaunchPacket),
        RPC_PACKET(FLPACKET_SERVER_CHARSELECTVERIFIED, CServerCharSelectVerifiedPacket),
        RPC_PACKET(FLPACKET_SERVER_ACTIVATEOBJECT, CServerActivateObjectPacket),
        RPC_PACKET(FLPACKET_SERVER_LAND, CServerLandPacket),
        RPC_PACKET(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, CServerGFCompleteNewsBroadcastListPacket),
        RPC_PACKET(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, CServerGFCompleteMissionComputerListPacket),
        RPC_PACKET(FLPACKET_SERVER_GFCOMPLETECHARLIST, CServerGFCompleteCharListPacket),
        RPC_PACKET(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, CServerGFCompleteScriptBehaviorListPacket),
        RPC_PACKET(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, CServerGFCompleteAmbientScriptListPacket),
        RPC_PACKET(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, CServerSystemSwitchOutPacket),
        RPC_PACKET(FLPACKET_SERVER_SYSTEM_SWITCH_IN, CServerSystemSwitchInPacket),
        RPC_PACKET(FLPACKET_SERVER_SETSHIPARCH, CServerSetShipArchPacket),
        RPC_PACKET(FLPACKET_SERVER_SETEQUIPMENT, CServerSetEquipmentPacket),
        RPC_PACKET(FLPACKET_SERVER_SETCARGO, CServerSetCargoPacket),
        RPC_PACKET(FLPACKET_SERVER_REQUESTCREATESHIPRESP, CServerRequestCreateShipRespPacket),
        RPC_PACKET(FLPACKET_SERVER_SETSTARTROOM, CServerSetStartRoomPacket),
        RPC_PACKET(FLPACKET_SERVER_GFDESTROYCHARACTER, CServerGFDestroyCharacterPacket),
        RPC_PACKET(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, CServerGFDestroyNewsBroadcastPacket),
        RPC_PACKET(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, CServerGFDestroyMissionComputerPacket),
        RPC_PACKET(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, CServerGFDestroyScriptBehaviorPacket),
        RPC_PACKET(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, CServerGFDestroyAmbientScriptPacket),
        RPC_PACKET(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, CServerGFScriptBehaviorPacket),
        RPC_PACKET(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, CServerGFUpdateAmbientScriptPacket),
        RPC_PACKET(FLPACKET_SERVER_MISSIONSAVEA, CServerMissionSaveAPacket),
        RPC_PACKET(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, CServerGFUpdateMissionComputerPacket),
        RPC_PACKET(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, CServerGFUpdateNewsBroadcastPacket),
        RPC_PACKET(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, CServerGFMissionVendorAcceptancePacket),
        RPC_PACKET(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, CServerGFMissionVendorWhyEmptyPacket),
        RPC_PACKET(FLPACKET_SERVER_GFUPDATECHAR, CServerGFUpdateCharPacket),
        RPC_PACKET(FLPACKET_SERVER_CREATELOOT, CServerCreateLootPacket),
        RPC_PACKET(FLPACKET_SERVER_SETREPUTATION, CServerSetReputationPacket),
        RPC_PACKET(FLPACKET_SERVER_ADJUSTATTITUDE, CServerAdjustAttitudePacket),
        RPC_PACKET(FLPACKET_SERVER_SETGROUPFEELINGS, CServerSetGroupFeelingsPacket),
        RPC_PACKET(FLPACKET_SERVER_CREATEMINE, CServerCreateMinePacket),
        RPC_PACKET(FLPACKET_SERVER_CREATECOUNTER, CServerCreateCounterPacket),
        RPC_PACKET(FLPACKET_SERVER_EXPLODEASTEROIDMINE, CServerExplodeAsteroidMinePacket),
        RPC_PACKET(FLPACKET_SERVER_LOADHINT, CServerLoadHintPacket),
        RPC_PACKET(FLPACKET_SERVER_SETDIRECTIVE, CServerSetDirectivePacket),
        RPC_PACKET(FLPACKET_SERVER_CREATEGUIDED, CServerCreateGuidedPacket),
        RPC_PACKET(FLPACKET_SERVER_ITEMTRACTORED, CServerItemTractoredPacket),
        RPC_PACKET(FLPACKET_SERVER_SETREMOVEITEM, CServerSetRemoveItemPacket),
        RPC_PACKET(FLPACKET_SERVER_SETADDITEM, CServerSetAddItemPacket),
        RPC_PACKET(FLPACKET_SERVER_SETCASH, CServerSetCashPacket),
        RPC_PACKET(FLPACKET_SERVER_REQUESTSPACESCRIPT, CServerRequestSpaceScriptPacket),
        RPC_PACKET(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, CServerSetMissionObjectiveStatePacket),
        RPC_PACKET(FLPACKET_SERVER_CFGINTERFACENOTIFICATION, CServerCfgInterfaceNotificationPacket),
        RPC_PACKET(FLPACKET_SERVER_MARKOBJ, CServerMarkObjPacket),
        RPC_PACKET(FLPACKET_SERVER_SETMISSIONOBJECTIVES, CServerSetMissionObjectivesPacket),
        RPC_PACKET(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, CServerReplaceMissionObjectivePacket),
        RPC_PACKET(FLPACKET_SERVER_SET_STORY_CUE, CServerSetStoryCuePacket),
        RPC_PACKET(FLPACKET_SERVER_SET_CAMERA, CServerSetCameraPacket),
        RPC_PACKET(FLPACKET_SERVER_REVERT_CAMERA, CServerRevertCameraPacket),
        RPC_PACKET(FLPACKET_SERVER_SET_MISSION_MESSAGE, CServerSetMissionMessagePacket),
        RPC_PACKET(FLPACKET_SERVER_REPAIROBJECT, CServerRepairObjectPacket),
        RPC_PACKET(FLPACKET_SERVER_SETNUMKILLS, CServerSetNumKillsPacket),
        RPC_PACKET(FLPACKET_SERVER_SETMISSIONSUCCESSES, CServerSetMissionSuccessesPacket),
        RPC_PACKET(FLPACKET_SERVER_SETMISSIONFAILURES, CServerSetMissionFailuresPacket),
        RPC_PACKET(FLPACKET_SERVER_BURNFUSE, CServerBurnFusePacket),
        RPC_PACKET(FLPACKET_SERVER_CREATESOLAR, CServerCreateSolarPacket),
        RPC_PACKET(FLPACKET_SERVER_SETCOLLISIONGROUPS, CServerSetCollisionGroupsPacket),
        RPC_PACKET(FLPACKET_SERVER_SETHULLSTATUS, CServerSetHullStatusPacket),
        RPC_PACKET(FLPACKET_SERVER_SETGUIDEDTARGET, CServerSetGuidedTargetPacket),
        RPC_PACKET(FLPACKET_SERVER_SENDCOMM, CServerSendCommPacket),
        RPC_PACKET(FLPACKET_SERVER_USE_ITEM, CServerUseItemPacket),
        RPC_PACKET(FLPACKET_SERVER_SCANNOTIFY, CServerScanNotifyPacket),
        RPC_PACKET(FLPACKET_SERVER_PLAYERLIST, CServerPlayerListPacket),
        RPC_PACKET(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, CServerRemoteObjectCargoUpdatePacket),
        RPC_PACKET(FLPACKET_SERVER_MISCOBJUPDATE, CServerMiscObjUpdatePacket),
        RPC_PACKET(FLPACKET_SERVER_FORMATION_UPDATE, CServerFormationUpdatePacket),
        RPC_PACKET(FLPACKET_SERVER_OBJECTCARGOUPDATE, CServerObjectCargoUpdatePacket),
        RPC_PACKET(FLPACKET_SERVER_SENDNNMESSAGE, CServerSendNNMessagePacket),
        RPC_PACKET(FLPACKET_SERVER_SET_MUSIC, CServerSetMusicPacket),
        RPC_PACKET(FLPACKET_SERVER_CANCEL_MUSIC, CServerCancelMusicPacket),
        RPC_PACKET(FLPACKET_SERVER_PLAY_SOUND_EFFECT, CServerPlaySoundEffectPacket),
    };

    // Channel 3, FLPACKET_CLIENT_*.
    const PacketRegistration CLIENT_PACKETS[] = {
        RPC_PACKET(FLPACKET_CLIENT_REQCHANGECASH, CClientRequestChangeCashPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQSETCASH, CClientRequestSetCashPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQREMOVEITEM, CClientRequestRemoveItemPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQMODIFYITEM, CClientRequestModifyItemPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQCARGO, CClientRequestCargoPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQADDITEM, CClientRequestAddItemPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQSHIPARCH, CClientRequestShipArchPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQEQUIPMENT, CClientRequestEquipmentPacket),
        RPC_PACKET(FLPACKET_CLIENT_MUNCOLLISION, CClientMunitionCollisionPacket),
        RPC_PACKET(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, CClientBadlandsObjectCollisionPacket),
        RPC_PACKET(FLPACKET_CLIENT_OBJCOLLISION, CClientObjectCollisionPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUEST_EVENT, CClientRequestEventPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUEST_CANCEL, CClientRequestCancelPacket),
        RPC_PACKET(FLPACKET_CLIENT_CARGOSCAN, CClientCargoScanPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTLAUNCH, CClientRequestLaunchPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTCHARINFO, CClientRequestCharInfoPacket),
        RPC_PACKET(FLPACKET_CLIENT_SKIP_AUTOSAVE, CClientSkipAutosavePacket),
        RPC_PACKET(FLPACKET_CLIENT_SELECTCHARACTER, CClientSelectCharacterPacket),
        RPC_PACKET(FLPACKET_CLIENT_COMMCOMPLETE, CClientCommCompletePacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTNEWCHARINFO, CClientRequestNewCharInfoPacket),
        RPC_PACKET(FLPACKET_CLIENT_CREATENEWCHAR, CClientCreateNewCharacterPacket),
        RPC_PACKET(FLPACKET_CLIENT_DESTROYCHAR, CClientDestroyCharacterPacket),
        RPC_PACKET(FLPACKET_CLIENT_LOGIN, CClientLoginPacket),
        RPC_PACKET(FLPACKET_CLIENT_ENTERBASE, CClientEnterBasePacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTBASEINFO, CClientRequestBaseInfoPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTLOCATIONINFO, CClientRequestLocationInfoPacket),
        RPC_PACKET(FLPACKET_CLIENT_GFREQUESTSHIPINFO, CClientGFRequestShipInfoPacket),
        RPC_PACKET(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, CClientSystemSwitchOutCompletePacket),
        RPC_PACKET(FLPACKET_CLIENT_EXITBASE, CClientExitBasePacket),
        RPC_PACKET(FLPACKET_CLIENT_ENTERLOCATION, CClientEnterLocationPacket),
        RPC_PACKET(FLPACKET_CLIENT_EXITLOCATION, CClientExitLocationPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUESTCREATESHIP, CClientRequestCreateShipPacket),
        RPC_PACKET(FLPACKET_CLIENT_INTERFACEITEMUSED, CClientInterfaceItemUsedPacket),
        RPC_PACKET(FLPACKET_CLIENT_RTCDONE, CClientRTCDonePacket),
        RPC_PACKET(FLPACKET_CLIENT_ABORT_MISSION, CClientAbortMissionPacket),
        RPC_PACKET(FLPACKET_CLIENT_LAUNCHCOMPLETE, CClientLaunchCompletePacket),
        RPC_PACKET(FLPACKET_CLIENT_JUMPINCOMPLETE, CClientJumpInCompletePacket),
        RPC_PACKET(FLPACKET_CLIENT_HAIL, CClientHailPacket),
        RPC_PACKET(FLPACKET_CLIENT_GFGOODBUY, CClientGFGoodBuyPacket),
        RPC_PACKET(FLPACKET_CLIENT_GFGOODSELL, CClientGFGoodSellPacket),
        RPC_PACKET(FLPACKET_CLIENT_GFGOODVAPORIZED, CClientGFGoodVaporizedPacket),
        RPC_PACKET(FLPACKET_CLIENT_GFSELECTOBJECT, CClientGFSelectObjectPacket),
        RPC_PACKET(FLPACKET_CLIENT_SAVEGAME, CClientSaveGamePacket),
        RPC_PACKET(FLPACKET_CLIENT_MINEASTEROID, CClientMineAsteroidPacket),
        RPC_PACKET(FLPACKET_CLIENT_MISSIONRESPONSE, CClientMissionResponsePacket),
        RPC_PACKET(FLPACKET_CLIENT_TRADERESPONSE, CClientTradeResponsePacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGCREATESHIP, CClientDebugCreateShipPacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGLOADSYSTEM, CClientDebugLoadSystemPacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGFREESYSTEM, CClientDebugFreeSystemPacket),
        RPC_PACKET(FLPACKET_CLIENT_DOCK, CClientDockPacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGCONSOLE, CClientDebugConsolePacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGDESTROYOBJECT, CClientDebugDestroyObjectPacket),
        RPC_PACKET(FLPACKET_CLIENT_DBGRELOCATE_SHIP, CClientDebugRelocateShipPacket),
        RPC_PACKET(FLPACKET_CLIENT_SETMANEUVER, CClientSetManeuverPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQCOLLISIONGROUPS, CClientRequestCollisionGroupsPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQHULLSTATUS, CClientRequestHullStatusPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQUEST_USE_ITEM, CClientRequestUseItemPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQINVINCIBILITY, CClientRequestInvincibilityPacket),
        RPC_PACKET(FLPACKET_CLIENT_MISSIONSAVEB, CClientMissionSaveBPacket),
        RPC_PACKET(FLPACKET_CLIENT_REQDIFFICULTYSCALE, CClientRequestDifficultyScalePacket),
    };

#undef RPC_PACKET

    // A null packet factory returns REGISTER_NULL_FACTORY; otherwise every RegisterType result
    // is ignored and REGISTER_OK returned.
    template<unsigned int COUNT>
    int RegisterPackets(CPacketFactory* packetFactory, const PacketRegistration (&packets)[COUNT])
    {
        if (packetFactory == nullptr)
        {
            return REGISTER_NULL_FACTORY;
        }
        for (const PacketRegistration& packet : packets)
        {
            packetFactory->RegisterType(packet.ID, packet.Name, packet.Factory);
        }
        return REGISTER_OK;
    }
} // namespace

// Retail: 0x06d9ace0
int RPCRegisterCommonPackets(CPacketFactory* packetFactory)
{
    return RegisterPackets(packetFactory, COMMON_PACKETS);
}

// Retail: 0x06d9bc80
int RPCRegisterServerPackets(CPacketFactory* packetFactory)
{
    return RegisterPackets(packetFactory, SERVER_PACKETS);
}

// Retail: 0x06d9f100
int RPCRegisterClientPackets(CPacketFactory* packetFactory)
{
    return RegisterPackets(packetFactory, CLIENT_PACKETS);
}
