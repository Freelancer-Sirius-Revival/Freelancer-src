// CServerFilter, the filter of the server list.
//
// Retail: freelancer.exe, class ServerFilter.

#pragma once

// A criterion counts only when its Filter... flag is set.

struct ServerInfo;

class CServerFilter  // retail: ServerFilter
{
public:
    CServerFilter();

    CServerFilter& operator=(CServerFilter const& other);

    virtual bool Match(ServerInfo const& server) const;


    bool FilterPing;
    bool FilterKnown;
    bool FilterVersion;
    bool FilterAllowNewPlayers;
    bool FilterPassword;
    bool FilterLan;
    unsigned PingMin;
    unsigned PingMax;
    bool KnownLogin;
    unsigned VersionMin;
    unsigned VersionMax;
    bool AllowNewPlayers;
    bool Password;
    bool Lan;
};
