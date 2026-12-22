// The Dump functions of the packet types that have one; the others print nothing.
//
// Retail: rpclocal.dll, the dump slots of the packet classes.

#include "ContainersInternal.h"
#include "PacketClassesInternal.h"

#include <ostream>
#include <cstring>

// Names and character ids are printed as addresses.

// Constants local to this file.
namespace
{
    const char* const RPC_DUMP_EOL = "\n";
} // namespace

// Retail: 0x06da8240
void CServerConnectResponsePacket::Dump(std::ostream& out) const
{
    out << "   Client ID: ";
    out << Wire.ClientID;
    out << RPC_DUMP_EOL;
}

// The result is printed as a character, not as a number.
// Retail: 0x06da84a0
void CServerLoginResponsePacket::Dump(std::ostream& out) const
{
    const unsigned char result = Wire.Value;
    out << "   Result   : ";
    out << result;
    out << RPC_DUMP_EOL;
}

// Prints nothing without characters.
// Retail: 0x06d93310
void CDAPCharacterInfo::Dump(std::ostream& out) const
{
    const unsigned int count = (unsigned int)Wire.Records.size();
    if (count == 0)
    {
        return;
    }
    out << "   Num Characters : ";
    out << count;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06daaee0
void CServerLaunchPacket::Dump(std::ostream& out) const
{
    out << "   X: ";
    out << Wire.Position.x;
    out << RPC_DUMP_EOL;
    out << "   Y: ";
    out << Wire.Position.y;
    out << RPC_DUMP_EOL;
    out << "   Z: ";
    out << Wire.Position.z;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06dac020
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const
{
    out << "   RepInstance: ";
    out << Wire.VibeHandle;
    out << " time: ";
    out << Wire.ServerTime;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06d92860
void CServerSetReputationPacket::Dump(std::ostream& out) const
{
    out << "   Target     : ";
    out << Wire.VibeHandle;
    out << RPC_DUMP_EOL;
    out << "   Affiliation: ";
    out << Wire.Affiliation;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06dac2b0
void CServerRepairObjectPacket::Dump(std::ostream& out) const
{
    out << "   Object ID  : ";
    out << Wire.ObjectID;
    out << RPC_DUMP_EOL;
    out << "   Equip ID   : ";
    out << Wire.EquipID;
    out << RPC_DUMP_EOL;
    out << "   Points     : ";
    out << (int)Wire.Points;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06daff50
void CClientLoginPacket::Dump(std::ostream& out) const
{
    const void* account = static_cast<const void*>(Wire.AccountName);
    out << "   Account: ";
    out << account;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06daf370
void CClientRequestLaunchPacket::Dump(std::ostream& out) const
{
    out << "   Object ID: ";
    out << Wire.Value;
    out << RPC_DUMP_EOL;
}

// Retail: 0x06dafab0
void CRPCCharacterIDPacket::Dump(std::ostream& out) const
{
    const void* character = static_cast<const void*>(&CharID);
    out << "   Character: ";
    out << character;                                         // the address
    out << RPC_DUMP_EOL;
}

// Retail: 0x06daf760
void CClientCreateNewCharacterPacket::Dump(std::ostream& out) const
{
    out << "   Name: ";
    out << static_cast<const void*>(Wire.Name);               // the address
    out << "   Fac: ";
    out << Wire.FactionID;
    out << "   Base: ";
    out << Wire.BaseID;
    out << "   Pkg: ";
    out << Wire.PackageID;
    out << "   Pilot: ";
    out << Wire.PilotID;
    out << RPC_DUMP_EOL;
}
