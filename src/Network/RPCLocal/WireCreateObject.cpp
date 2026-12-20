// The hardpoint-name dictionary of the channel-2 CREATESHIP and CREATESOLAR packets, and the
// layout checks of their payload tails.
//
// Retail: rpclocal.dll.

#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"
#include "PacketClasses.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>

// Helpers local to this file.
namespace
{
    // ===========================================================================
    // The hardpoint-name dictionary.
    //
    // Only the CREATESHIP/CREATESOLAR wire equipment codec uses it, as a name
    // compressor: a known hardpoint ships as one byte instead of a length byte plus the
    // string. Here the dictionary is built and nothing reads it: local packets are never
    // encoded.
    //
    // The dictionary is a fixed, null-terminated array of names; it is not read from a file
    // and cannot grow. RPCBuildHardpointDictionary runs once from the packet factory's
    // construction, filling s_RPCHardpointMap and s_RPCHardpointCount. Codes start at 1 (the
    // code is the index into this array), so code 0 means "not in the dictionary".
    //
    // There is no HpRunningLight08 or 09.
    // ===========================================================================
    const char* const RPC_HARDPOINT_NAMES[] = {
        nullptr,               // code 0, never a valid hardpoint
        "HpCM01",
        "HpCargo01",
        "HpCargo02",
        "HpContrail01",
        "HpContrail02",
        "HpDockLight01",
        "HpDockLight02",
        "HpDockLight03",
        "HpHeadlight",
        "HpMine01",
        "HpRunningLight01",
        "HpRunningLight02",
        "HpRunningLight03",
        "HpRunningLight04",
        "HpRunningLight05",
        "HpRunningLight06",
        "HpRunningLight07",
        "HpRunningLight10",    // no 08 / 09
        "HpRunningLight11",
        "HpRunningLight12",
        "HpRunningLight13",
        "HpShield01",
        "HpThruster01",
        "HpTurret01",
        "HpTurret02",
        "HpTurret03",
        "HpTurret04",
        "HpTurret05",
        "HpTurret06",
        "HpTurret07",
        "HpTurret08",
        "HpTurret09",
        "HpTurret_U1_01",
        "HpTurret_U1_02",
        "HpTurret_U1_03",
        "HpTurret_U1_04",
        "HpTurret_U1_05",
        "HpTurret_U3_01",
        "HpWeapon01",
        "HpWeapon02",
        "HpWeapon03",
        "HpWeapon04",
        nullptr                // the terminator
    };

    // A CRT-initialised global. Its builder runs from the packet factory's constructor, long
    // after static initialisation.
    std::map<std::string, int> s_RPCHardpointMap;

    // The count RPCBuildHardpointDictionary leaves: 42.
    unsigned int s_RPCHardpointCount = 0;
} // namespace

// Codes start at 1.
// Retail: 0x06da2820
void RPCBuildHardpointDictionary()
{
    s_RPCHardpointCount = 0;
    int code = 1;
    for (const char* const* entry = &RPC_HARDPOINT_NAMES[1]; *entry != nullptr; ++entry)
    {
        s_RPCHardpointMap[std::string(*entry)] = code;
        ++code;
        ++s_RPCHardpointCount;
    }
}
