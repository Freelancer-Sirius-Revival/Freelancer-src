// CServerFilter::Match: whether a server passes every enabled filter criterion. Declared in
// ServerFilter.h.
//
// Retail: freelancer.exe, class ServerFilter.

#include "ServerFilter.h"

#include "Core/Globals.h"
#include "Network/LoginMgr.h"

// Retail: 0x005628e0
CServerFilter::CServerFilter()
    : FilterPing(false)
    , FilterKnown(false)
    , FilterVersion(false)
    , FilterAllowNewPlayers(false)
    , FilterPassword(false)
    , FilterLan(false)
    , PingMin(0)
    , PingMax(1000)
    , KnownLogin(true)
    , VersionMin(g_ClientGlobals.PackedVersion)
    , VersionMax(g_ClientGlobals.PackedVersion)
    , AllowNewPlayers(true)
    , Password(false)
    , Lan(true)
{
}

// Retail: 0x00562930
CServerFilter& CServerFilter::operator=(CServerFilter const& other)
{
    FilterPing = other.FilterPing;
    FilterKnown = other.FilterKnown;
    FilterVersion = other.FilterVersion;
    FilterAllowNewPlayers = other.FilterAllowNewPlayers;
    FilterPassword = other.FilterPassword;
    FilterLan = other.FilterLan;
    PingMin = other.PingMin;
    PingMax = other.PingMax;
    KnownLogin = other.KnownLogin;
    VersionMin = other.VersionMin;
    VersionMax = other.VersionMax;
    AllowNewPlayers = other.AllowNewPlayers;
    Password = other.Password;
    Lan = other.Lan;
    return *this;
}

// Both ranges include their endpoints. Negative ping codes compare as large unsigned values.
// Retail: 0x00562990
bool CServerFilter::Match(ServerInfo const& server) const
{
    if (FilterPing)
    {
        unsigned const ping = (unsigned)server.Ping;
        if (ping > PingMax || ping < PingMin)
            return false;
    }
    if (FilterKnown)
    {
        bool const known = g_LoginMgr.IsKnownLogin(server);
        if (known != KnownLogin)
            return false;
    }
    if (FilterVersion)
    {
        if (server.Version > VersionMax || server.Version < VersionMin)
            return false;
    }
    if (FilterAllowNewPlayers && server.AllowNewPlayers != AllowNewPlayers)
        return false;
    if (FilterPassword && server.Password != Password)
        return false;
    if (FilterLan && server.Lan != Lan)
        return false;
    return true;
}
