// CServerFilter: the multiplayer server browser's filter. A server passes when every enabled
// criterion matches. CPageServerSelect keeps one and hands it to CLoginMgr::GetFilteredServers
// and to the CServerFilterDialog.
//
// Retail: freelancer.exe, class ServerFilter.

#pragma once

// Every criterion has an enable flag and a value.

struct ServerInfo;

class CServerFilter  // retail: ServerFilter
{
public:
    CServerFilter();

    // Copies every criterion.
    CServerFilter& operator=(CServerFilter const& other);

    // False as soon as one enabled criterion fails. The ping and
    // version ranges compare unsigned.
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
