// The rules for connections that have not logged in yet, and the signing of the session, as
// CDPServer::SetConnectionSettings takes them. A connection is pending from DirectPlay's connect
// indication until the server accepts its login. A limit of 0 is off; without the call every
// limit is off and the session is unsigned.
//
// RemoteClient.dll fills it from the [Connections] keys of decomp_extended.ini.
//
// Decomp-only: no retail counterpart.

#pragma once

class ConnectionSettings
{
public:
    // Seconds a pending connection has from the server's answer to its connect (DirectPlay has
    // created the player) to an accepted login; it is closed after that.
    int LoginSeconds = 0;
    // Pending connections of one address; a further connect from the address is refused.
    int MaxPendingPerAddress = 0;
    // Connections of one address, pending or logged in; a further connect is refused.
    int MaxConnectionsPerAddress = 0;
    // Pending connections of all addresses. A connect at the limit is accepted, and the oldest
    // pending connection of the address with the most pending connections is closed.
    int MaxPending = 0;
    // Connections of one address closed by LoginSeconds within 60 seconds that block the
    // address.
    int BlockAfterTimeouts = 0;
    // Seconds the connects of a blocked address are refused.
    int BlockSeconds = 0;
    // DirectPlay's fast-signed session (DPNSESSION_FAST_SIGNED).
    bool SignedSession = false;
};
