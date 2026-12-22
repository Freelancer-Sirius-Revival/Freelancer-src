// The RPC packet base and the packet-type registry, shared by rpclocal.dll, RemoteClient.dll and
// RemoteServer.dll.
//
// Each of them compiles its own copy: PacketBase.cpp (RemoteCommon) for the common part, and
// RPCLocal/Transport.cpp or RemoteCommon/PacketFactory.cpp for the factory constructor, Encode,
// Decode and DumpStats.
//
// Retail: rpclocal.dll, RemoteClient.dll and RemoteServer.dll.

#pragma once

#include <iosfwd>
#include <map>
#include <string>

class CDAPacket;
class RPCWireStream;
struct RPCServerCreateObjectFields;

// The registered packet ids: channel << 16 | opcode. The two names with the id 0x10001 are the
// same packet.
enum FLPacket : unsigned int
{
    // Channel 1: both directions.
    CYCLOPSMESSAGE_COMMON_UPDATEOBJECT      = 0x10001,
    FLPACKET_COMMON_UPDATEOBJECT            = 0x10001,
    FLPACKET_COMMON_FIREWEAPON              = 0x10002,
    FLPACKET_COMMON_SETTARGET               = 0x10004,
    FLPACKET_COMMON_CHATMSG                 = 0x10005,
    FLPACKET_COMMON_ACTIVATEEQUIP           = 0x10008,
    FLPACKET_COMMON_ACTIVATECRUISE          = 0x1000e,
    FLPACKET_COMMON_GOTRADELANE             = 0x1000f,
    FLPACKET_COMMON_STOPTRADELANE           = 0x10010,
    FLPACKET_COMMON_SET_WEAPON_GROUP        = 0x10011,
    FLPACKET_COMMON_PLAYER_TRADE            = 0x10012,
    FLPACKET_COMMON_SET_VISITED_STATE       = 0x10013,
    FLPACKET_COMMON_JETTISONCARGO           = 0x10014,
    FLPACKET_COMMON_ACTIVATETHRUSTERS       = 0x10015,
    FLPACKET_COMMON_REQUEST_BEST_PATH       = 0x10016,
    FLPACKET_COMMON_REQUEST_GROUP_POSITIONS = 0x10017,
    FLPACKET_COMMON_REQUEST_PLAYER_STATS    = 0x10018,
    FLPACKET_COMMON_SET_MISSION_LOG         = 0x10019,
    FLPACKET_COMMON_REQUEST_RANK_LEVEL      = 0x1001a,
    FLPACKET_COMMON_POP_UP_DIALOG           = 0x1001b,
    FLPACKET_COMMON_SET_INTERFACE_STATE     = 0x1001c,
    FLPACKET_COMMON_TRACTOROBJECTS          = 0x1001d,

    // Channel 2: server to client.
    FLPACKET_SERVER_CONNECTRESPONSE              = 0x20001,
    FLPACKET_SERVER_LOGINRESPONSE                = 0x20002,
    FLPACKET_SERVER_CHARACTERINFO                = 0x20003,
    FLPACKET_SERVER_CREATESHIP                   = 0x20004,
    FLPACKET_SERVER_DAMAGEOBJECT                 = 0x20005,
    FLPACKET_SERVER_DESTROYOBJECT                = 0x20006,
    FLPACKET_SERVER_LAUNCH                       = 0x20007,
    FLPACKET_SERVER_CHARSELECTVERIFIED           = 0x20008,
    FLPACKET_SERVER_ACTIVATEOBJECT               = 0x2000a,
    FLPACKET_SERVER_LAND                         = 0x2000b,
    FLPACKET_SERVER_SETSTARTROOM                 = 0x2000d,
    FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST  = 0x2000e,
    FLPACKET_SERVER_GFCOMPLETECHARLIST           = 0x2000f,
    FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST= 0x20010,
    FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST = 0x20011,
    FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST  = 0x20013,
    FLPACKET_SERVER_GFDESTROYNEWSBROADCAST       = 0x20014,
    FLPACKET_SERVER_GFDESTROYCHARACTER           = 0x20015,
    FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER     = 0x20016,
    FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR      = 0x20017,
    FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT       = 0x20019,
    FLPACKET_SERVER_GFSCRIPTBEHAVIOR             = 0x2001a,
    FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER      = 0x2001d,
    FLPACKET_SERVER_GFUPDATENEWSBROADCAST        = 0x2001e,
    FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT        = 0x2001f,
    FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE    = 0x20020,
    FLPACKET_SERVER_SYSTEM_SWITCH_OUT            = 0x20021,
    FLPACKET_SERVER_SYSTEM_SWITCH_IN             = 0x20022,
    FLPACKET_SERVER_SETSHIPARCH                  = 0x20023,
    FLPACKET_SERVER_SETEQUIPMENT                 = 0x20024,
    FLPACKET_SERVER_SETCARGO                     = 0x20025,
    FLPACKET_SERVER_GFUPDATECHAR                 = 0x20026,
    FLPACKET_SERVER_REQUESTCREATESHIPRESP        = 0x20027,
    FLPACKET_SERVER_CREATELOOT                   = 0x20028,
    FLPACKET_SERVER_SETREPUTATION                = 0x20029,
    FLPACKET_SERVER_ADJUSTATTITUDE               = 0x2002a,
    FLPACKET_SERVER_SETGROUPFEELINGS             = 0x2002b,
    FLPACKET_SERVER_CREATEMINE                   = 0x2002c,
    FLPACKET_SERVER_CREATECOUNTER                = 0x2002d,
    FLPACKET_SERVER_SETADDITEM                   = 0x2002e,
    FLPACKET_SERVER_SETREMOVEITEM                = 0x2002f,
    FLPACKET_SERVER_SETCASH                      = 0x20030,
    FLPACKET_SERVER_EXPLODEASTEROIDMINE          = 0x20031,
    FLPACKET_SERVER_REQUESTSPACESCRIPT           = 0x20032,
    FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE     = 0x20033,
    FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE      = 0x20034,
    FLPACKET_SERVER_SETMISSIONOBJECTIVES         = 0x20035,
    FLPACKET_SERVER_CREATEGUIDED                 = 0x20037,
    FLPACKET_SERVER_ITEMTRACTORED                = 0x20038,
    FLPACKET_SERVER_SCANNOTIFY                   = 0x20039,
    FLPACKET_SERVER_REPAIROBJECT                 = 0x2003c,
    FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE      = 0x2003d,
    FLPACKET_SERVER_SETNUMKILLS                  = 0x2003e,
    FLPACKET_SERVER_SETMISSIONSUCCESSES          = 0x2003f,
    FLPACKET_SERVER_SETMISSIONFAILURES           = 0x20040,
    FLPACKET_SERVER_BURNFUSE                     = 0x20041,
    FLPACKET_SERVER_CREATESOLAR                  = 0x20042,
    FLPACKET_SERVER_SET_STORY_CUE                = 0x20043,
    FLPACKET_SERVER_REQUEST_RETURNED             = 0x20044,
    FLPACKET_SERVER_SET_MISSION_MESSAGE          = 0x20045,
    FLPACKET_SERVER_MARKOBJ                      = 0x20046,
    FLPACKET_SERVER_CFGINTERFACENOTIFICATION     = 0x20047,
    FLPACKET_SERVER_SETCOLLISIONGROUPS           = 0x20048,
    FLPACKET_SERVER_SETHULLSTATUS                = 0x20049,
    FLPACKET_SERVER_SETGUIDEDTARGET              = 0x2004a,
    FLPACKET_SERVER_SET_CAMERA                   = 0x2004b,
    FLPACKET_SERVER_REVERT_CAMERA                = 0x2004c,
    FLPACKET_SERVER_LOADHINT                     = 0x2004d,
    FLPACKET_SERVER_SETDIRECTIVE                 = 0x2004e,
    FLPACKET_SERVER_SENDCOMM                     = 0x2004f,
    FLPACKET_SERVER_USE_ITEM                     = 0x20051,
    FLPACKET_SERVER_PLAYERLIST                   = 0x20052,
    FLPACKET_SERVER_FORMATION_UPDATE             = 0x20053,
    FLPACKET_SERVER_MISCOBJUPDATE                = 0x20054,
    FLPACKET_SERVER_OBJECTCARGOUPDATE            = 0x20055,
    FLPACKET_SERVER_SENDNNMESSAGE                = 0x20056,
    FLPACKET_SERVER_SET_MUSIC                    = 0x20057,
    FLPACKET_SERVER_CANCEL_MUSIC                 = 0x20058,
    FLPACKET_SERVER_PLAY_SOUND_EFFECT            = 0x20059,
    FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY      = 0x2005a,
    FLPACKET_SERVER_MISSIONSAVEA                 = 0x2005b,

    // Channel 3: client to server.
    FLPACKET_CLIENT_LOGIN                        = 0x30001,
    FLPACKET_CLIENT_MUNCOLLISION                 = 0x30003,
    FLPACKET_CLIENT_REQUESTLAUNCH                = 0x30004,
    FLPACKET_CLIENT_REQUESTCHARINFO              = 0x30005,
    FLPACKET_CLIENT_SELECTCHARACTER              = 0x30006,
    FLPACKET_CLIENT_ENTERBASE                    = 0x30007,
    FLPACKET_CLIENT_REQUESTBASEINFO              = 0x30008,
    FLPACKET_CLIENT_REQUESTLOCATIONINFO          = 0x30009,
    FLPACKET_CLIENT_GFREQUESTSHIPINFO            = 0x3000a,
    FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE   = 0x3000b,
    FLPACKET_CLIENT_OBJCOLLISION                 = 0x3000c,
    FLPACKET_CLIENT_EXITBASE                     = 0x3000d,
    FLPACKET_CLIENT_ENTERLOCATION                = 0x3000e,
    FLPACKET_CLIENT_EXITLOCATION                 = 0x3000f,
    FLPACKET_CLIENT_REQUESTCREATESHIP            = 0x30010,
    FLPACKET_CLIENT_GFGOODSELL                   = 0x30011,
    FLPACKET_CLIENT_GFGOODBUY                    = 0x30012,
    FLPACKET_CLIENT_GFSELECTOBJECT               = 0x30013,
    FLPACKET_CLIENT_MISSIONRESPONSE              = 0x30014,
    FLPACKET_CLIENT_REQSHIPARCH                  = 0x30015,
    FLPACKET_CLIENT_REQEQUIPMENT                 = 0x30016,
    FLPACKET_CLIENT_REQCARGO                     = 0x30017,
    FLPACKET_CLIENT_REQADDITEM                   = 0x30018,
    FLPACKET_CLIENT_REQREMOVEITEM                = 0x30019,
    FLPACKET_CLIENT_REQMODIFYITEM                = 0x3001a,
    FLPACKET_CLIENT_REQSETCASH                   = 0x3001b,
    FLPACKET_CLIENT_REQCHANGECASH                = 0x3001c,
    FLPACKET_CLIENT_SAVEGAME                     = 0x3001e,
    FLPACKET_CLIENT_MINEASTEROID                 = 0x30020,
    FLPACKET_CLIENT_DBGCREATESHIP                = 0x30022,
    FLPACKET_CLIENT_DBGLOADSYSTEM                = 0x30023,
    FLPACKET_CLIENT_DOCK                         = 0x30024,
    FLPACKET_CLIENT_DBGDESTROYOBJECT             = 0x30025,
    FLPACKET_CLIENT_TRADERESPONSE                = 0x30027,
    FLPACKET_CLIENT_CARGOSCAN                    = 0x3002b,
    FLPACKET_CLIENT_DBGCONSOLE                   = 0x3002d,
    FLPACKET_CLIENT_DBGFREESYSTEM                = 0x3002e,
    FLPACKET_CLIENT_SETMANEUVER                  = 0x3002f,
    FLPACKET_CLIENT_DBGRELOCATE_SHIP             = 0x30030,
    FLPACKET_CLIENT_REQUEST_EVENT                = 0x30031,
    FLPACKET_CLIENT_REQUEST_CANCEL               = 0x30032,
    FLPACKET_CLIENT_INTERFACEITEMUSED            = 0x30035,
    FLPACKET_CLIENT_REQCOLLISIONGROUPS           = 0x30036,
    FLPACKET_CLIENT_COMMCOMPLETE                 = 0x30037,
    FLPACKET_CLIENT_REQUESTNEWCHARINFO           = 0x30038,
    FLPACKET_CLIENT_CREATENEWCHAR                = 0x30039,
    FLPACKET_CLIENT_DESTROYCHAR                  = 0x3003a,
    FLPACKET_CLIENT_REQHULLSTATUS                = 0x3003b,
    FLPACKET_CLIENT_GFGOODVAPORIZED              = 0x3003c,
    FLPACKET_CLIENT_BADLANDSOBJCOLLISION         = 0x3003d,
    FLPACKET_CLIENT_LAUNCHCOMPLETE               = 0x3003e,
    FLPACKET_CLIENT_HAIL                         = 0x3003f,
    FLPACKET_CLIENT_REQUEST_USE_ITEM             = 0x30040,
    FLPACKET_CLIENT_ABORT_MISSION                = 0x30041,
    FLPACKET_CLIENT_SKIP_AUTOSAVE                = 0x30042,
    FLPACKET_CLIENT_JUMPINCOMPLETE               = 0x30043,
    FLPACKET_CLIENT_REQINVINCIBILITY             = 0x30044,
    FLPACKET_CLIENT_MISSIONSAVEB                 = 0x30045,
    FLPACKET_CLIENT_REQDIFFICULTYSCALE           = 0x30046,
    FLPACKET_CLIENT_RTCDONE                      = 0x30047,
};

// The high word of an FLPacket id.
enum FLPacketChannel : unsigned int
{
    PACKET_CHANNEL_COMMON = 1,
    PACKET_CHANNEL_SERVER = 2,
    PACKET_CHANNEL_CLIENT = 3,
};

// A packet header carries only the low 12 bits of the opcode and 8 bits of the channel
// (RPCWireStream.h).
constexpr unsigned int RPC_PACKET_WORD_MASK = 0xffff;
constexpr int RPC_PACKET_CHANNEL_SHIFT = 16;
constexpr unsigned int RPC_HEADER_OPCODE_MASK = 0xfff;

// The low word of an id.
constexpr unsigned int FLPacketOpcode(FLPacket id) { return (unsigned int)id & RPC_PACKET_WORD_MASK; }

// The flag byte in front of each item in the equipment lists of CREATESHIP and CREATESOLAR.
enum EquipRecordFlag : unsigned char
{
    EQUIP_RECORD_EQUIPPED = 0x01,
    EQUIP_RECORD_MISSION = 0x02,
    EQUIP_RECORD_WIDE_COUNT = 0x04,      // the count is a dword (else a byte)
    EQUIP_RECORD_WIDE_ID = 0x08,         // the id is a word (else a byte)
    EQUIP_RECORD_HARDPOINT_TEXT = 0x10,  // the hardpoint is a text (else a dictionary code)
    EQUIP_RECORD_NO_HARDPOINT = 0x20,
    EQUIP_RECORD_FULL_HEALTH = 0x40,     // the health is 1.0 and is left out
    EQUIP_RECORD_UNIT_COUNT = 0x80,      // the count is 1 and is left out
};

// The first field of PLAYER_TRADE; sent as a byte.
enum PlayerTradeAction : unsigned int
{
    PLAYER_TRADE_INITIATE_TRADE = 0x01,
    PLAYER_TRADE_TERMINATE_TRADE = 0x02,
    PLAYER_TRADE_SET_TRADE_MONEY = 0x04,
    PLAYER_TRADE_ADD_TRADE_EQUIP = 0x08,
    PLAYER_TRADE_DEL_TRADE_EQUIP = 0x10,
    PLAYER_TRADE_REQUEST_TRADE = 0x20,
    PLAYER_TRADE_ACCEPT_TRADE = 0x40,
    PLAYER_TRADE_STOP_TRADE_REQUEST = 0x80,
};

// The flag byte of FIREWEAPON in multiplayer: one width per target component (small: a byte,
// medium: a word, neither: the raw float), and the bit that leaves out a hardpoint count of one.
// Encode never sets FIRE_WEAPON_Z_MEDIUM.
enum FireWeaponFlag : unsigned char
{
    FIRE_WEAPON_X_SMALL = 0x01,
    FIRE_WEAPON_X_MEDIUM = 0x02,
    FIRE_WEAPON_Y_SMALL = 0x04,
    FIRE_WEAPON_Y_MEDIUM = 0x08,
    FIRE_WEAPON_Z_SMALL = 0x10,
    FIRE_WEAPON_Z_MEDIUM = 0x20,
    FIRE_WEAPON_ONE_HARDPOINT = 0x40,
};

// The flag byte of CREATESHIP. OWNER_PLAYER also decides whether the display name follows or the
// two flattened FmtStrs.
enum CreateShipFlag : unsigned char
{
    CREATE_SHIP_FLAG_USING_TRADELANE = 0x01,
    CREATE_SHIP_FLAG_MARKED_BY = 0x02,
    CREATE_SHIP_FLAG_OWNER_PLAYER = 0x04,
};

// The flag word of MISCOBJUPDATE: one bit per field that follows.
enum MiscObjUpdateFlag : unsigned short
{
    MISC_OBJ_UPDATE_FLAG_GROUP_ID = 0x0001,
    MISC_OBJ_UPDATE_FLAG_MISSION = 0x0002,
    MISC_OBJ_UPDATE_FLAG_PLAYER_ID = 0x0004,
    MISC_OBJ_UPDATE_FLAG_OBJECT_ID = 0x0008,
    MISC_OBJ_UPDATE_FLAG_TEXT = 0x0010,
    MISC_OBJ_UPDATE_FLAG_AFFILIATION = 0x0020,
    MISC_OBJ_UPDATE_FLAG_RANK = 0x0040,
    MISC_OBJ_UPDATE_FLAG_SYSTEM_ID = 0x0080,
    MISC_OBJ_UPDATE_FLAG_IDS = 0x0100,
};

// The flag byte of SETREPUTATION: one bit per part that follows.
enum SetReputationMask : unsigned int
{
    SET_REPUTATION_MASK_AFFILIATION = 0x01,
    SET_REPUTATION_MASK_NAMES = 0x02,
    SET_REPUTATION_MASK_DISPLAY_NAME = 0x04,
    SET_REPUTATION_MASK_RELATIONS_BYTE = 0x08,     // the relation count is a byte
    SET_REPUTATION_MASK_RELATIONS_WORD = 0x10,     // the relation count is a word
};

// The refcounted root of the packets and of the packet factory. A new object has one reference.
class CRPCRefObject
{
public:
    CRPCRefObject() : UsageCount(1) {}
    virtual ~CRPCRefObject();

    // Deletes the object when the last reference goes and returns the new count.
    unsigned int Release();

    unsigned int UsageCount;
};

// The base of every packet. The packet classes are in RemoteCommon and RPCLocal.
class CDAPacket : public CRPCRefObject
{
public:
    explicit CDAPacket(unsigned int packetID);

    ~CDAPacket() override;
    // Writes the header and the payload into *bufferHolder. outLength includes the two header
    // bytes. Returns 0 or an error (PACKET_*).
    virtual unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                                unsigned int* outLength);
    // Reads the payload; the header must have been read already, and outLength does not include
    // it. buffer may come from the network: a wrong size or count gives an error.
    virtual unsigned int Decode(const unsigned char* buffer, unsigned int size,
                                unsigned int* outLength);
    // Most packet types write nothing.
    virtual void Dump(std::ostream& out) const;

    unsigned int GetChannel() const { return PacketID >> RPC_PACKET_CHANNEL_SHIFT; }
    unsigned int GetOpcode() const { return PacketID & RPC_HEADER_OPCODE_MASK; }

    unsigned char* MarshalBuffer() const { return MarshalPtr; }
    void SetMarshalBuffer(unsigned char* buffer) { MarshalPtr = buffer; }

protected:
    // The block of CREATESHIP and CREATESOLAR after the header (ServerChannelCodecs.cpp). Both
    // return 0 or an error (PACKET_*).
    unsigned int EncodeCreateObject(RPCWireStream& stream,
                                    const RPCServerCreateObjectFields& fields);
    unsigned int DecodeCreateObject(RPCWireStream& stream, RPCServerCreateObjectFields& fields);

public:
    // Always null.
    CDAPacket* Field_0x08;
    unsigned int PacketID;
    // The state of a running Encode or Decode. The constructor leaves MarshalLimit and MarshalPtr
    // uninitialised.
    unsigned int MarshalCursor;   // bytes written or read so far
    unsigned int MarshalLimit;    // size of the buffer
    unsigned char* MarshalPtr;    // next byte in the buffer
    unsigned int MarshalError;    // 0, or the first PACKET_* error; it stays set
};

// A failed allocation throws.
typedef int (*PacketFactoryFn)(CDAPacket** outPacket);

const int PACKET_FACTORY_OK = 0;

// The factory of the packet class T.
template<typename T>
inline int RPCPacketFactory(CDAPacket** outPacket)
{
    *outPacket = new T;
    return PACKET_FACTORY_OK;
}
// RegisterType: the id is registered already.
const int PACKET_REGISTER_DUPLICATE = 0x42;
// Allocate: outPacket is null, or the id is not registered.
const int PACKET_ALLOCATE_NULL_OUT = 4;
const int PACKET_ALLOCATE_UNKNOWN_TYPE = 0x19;

// Encode: the buffer is too small. Decode: the packet is too short, or a size or count in it is
// not allowed.
const unsigned int PACKET_ENCODE_OVERFLOW = 0x16;
const unsigned int PACKET_DECODE_OVERRUN = 0x17;
// Decode: no memory for a field of the packet.
// FLPACKET_SERVER_CHARACTERINFO has one byte for the number of a character's items. The server sends
// a longer list after the selection (PlayerData::SendLongEquipmentList).
const unsigned int CHARACTER_INFO_MAX_ITEMS = 255;

const unsigned int PACKET_NO_MEMORY = 5;

struct PacketTypeInfo
{
    PacketFactoryFn Factory;
    std::string Name;
};

// Deleted only through CRPCRefObject::Release.
class CPacketFactory : public CRPCRefObject
{
public:
    CPacketFactory();
    ~CPacketFactory() override;

    // Returns 0 or PACKET_REGISTER_DUPLICATE.
    int RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory);

    // Returns 0, PACKET_ALLOCATE_NULL_OUT or PACKET_ALLOCATE_UNKNOWN_TYPE.
    int Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket);

    // Allocates the packet type with this id. *out is null when that fails.
    template<class PacketType>
    int AllocateAs(FLPacket id, PacketType** out)
    {
        CDAPacket* packet = nullptr;
        const int result = Allocate((unsigned int)id >> RPC_PACKET_CHANNEL_SHIFT, FLPacketOpcode(id), &packet);
        *out = static_cast<PacketType*>(packet);
        return result;
    }

    // Writes the statistics to a CSV file.
    void DumpStats(const char* name) const;

private:
    std::map<unsigned int, PacketTypeInfo*> m_Types;
};

// The factory of a remote DLL, created on the first call. The caller gets no reference.
CPacketFactory* RPCGetRemotePacketFactory();
