// The bookkeeping behind the limits on connections that have not logged in yet
// (CConnectionSettings): which connections are pending, from which address and since when, and
// which addresses are blocked. The table is told of every connect, player creation, login,
// close and of the time; it answers whether a connect is accepted and names the connections to
// close. It has no knowledge of DirectPlay or of a clock: the caller names each connection by a
// handle that is unique while the connection is open, and gives every time in milliseconds of
// one 32-bit clock that wraps (timeGetTime).
//
// CLogBudget keeps the log of these events to 20 lines a second. ConnectionAddressKey gives the
// address a connect counts under.
//
// CDPServer drives both (DPServer.cpp). Decomp-only: no retail counterpart.

#pragma once

#include "DALib/ConnectionSettings.h"

#include <map>
#include <string>
#include <vector>

// The address the limits count a connect under, from the remote IP address as text. An IPv6
// address counts by its /64 prefix ("2001:db8:1:2::/64"; with a zone "fe80::%4/64"); an
// IPv4-mapped IPv6 address (::ffff:a.b.c.d) counts as its IPv4 address ("a.b.c.d"). An IPv4
// address, and text that does not read as an IP address, count whole.
std::string ConnectionAddressKey(const std::string& address);

class CConnectionTable
{
public:
    // The answer to a connect.
    enum Verdict
    {
        ACCEPT,
        REFUSE_BLOCKED,
        REFUSE_PENDING_PER_ADDRESS,
        REFUSE_CONNECTIONS_PER_ADDRESS,
    };

    enum EventKind
    {
        // Close m_Connection: it did not log in within the login time.
        EVENT_CLOSE_LOGIN_TIME,
        // Close m_Connection: it makes room at the limit of pending connections.
        EVENT_CLOSE_PENDING_LIMIT,
        // m_Address is blocked after m_Count connections that ran out of login time.
        EVENT_BLOCKED,
        // The block of m_Address has ended.
        EVENT_UNBLOCKED,
    };

    class CEvent
    {
    public:
        EventKind m_Kind;
        // The connection to close; null for EVENT_BLOCKED and EVENT_UNBLOCKED.
        void* m_Connection;
        std::string m_Address;
        int m_Count;
    };

    void SetSettings(const CConnectionSettings& settings);
    // Forgets every connection, address and event.
    void Clear();

    // A connect from address; an accepted connection is pending from now on. At the limit of
    // pending connections the connection that makes room is named by an event.
    Verdict Connect(void* connection, const std::string& address, unsigned long now);
    // DirectPlay has created the connection's player: its login time starts. Only a created
    // connection can be closed.
    void Created(void* connection, unsigned long now);
    // The server has accepted the connection's login: it is no longer pending.
    void LoggedIn(void* connection);
    // The connection is gone; an event that names it is dropped.
    void Closed(void* connection);
    // Closes the connections whose login time has run out and ends the blocks that are over.
    void Tick(unsigned long now);
    // Appends the events since the last call to events.
    void TakeEvents(std::vector<CEvent>& events);

private:
    class CConnection
    {
    public:
        std::string m_Address;
        unsigned long m_ConnectTime = 0;
        unsigned long m_CreateTime = 0;
        bool m_Created = false;
        bool m_LoggedIn = false;
        // Named by a close event; the connection is waiting for Closed.
        bool m_Closing = false;

        bool IsPending() const
        {
            return !m_LoggedIn && !m_Closing;
        }
    };

    // An address with connections closed by the login time in the last 60 seconds, or a block.
    class CAddress
    {
    public:
        std::vector<unsigned long> m_Timeouts;
        bool m_Blocked = false;
        unsigned long m_BlockStart = 0;
    };

    typedef std::map<void*, CConnection> ConnectionMap;
    typedef std::map<std::string, CAddress> AddressMap;

    void MakeRoom(unsigned long now);
    void CountTimeout(const std::string& address, unsigned long now);
    // Ends the block of the address when it is over; true when the address is still blocked.
    bool CheckBlock(AddressMap::iterator address, unsigned long now);
    void ForgetOldTimeouts(CAddress& address, unsigned long now) const;

    CConnectionSettings m_Settings;
    ConnectionMap m_Connections;
    AddressMap m_Addresses;
    std::vector<CEvent> m_Events;
};

// At most LINES_PER_SECOND log lines in each second; the lines over the budget are counted and
// reported once their second has ended.
class CLogBudget
{
public:
    static const unsigned int LINES_PER_SECOND = 20;

    // True when a line may be written at time now; otherwise the line is counted.
    bool Take(unsigned long now);
    // The lines counted in the seconds that have ended by now, once; 0 when there are none.
    unsigned long TakeRefused(unsigned long now);
    void Clear();

private:
    void Advance(unsigned long now);

    bool m_Started = false;
    unsigned long m_SecondStart = 0;
    unsigned int m_Lines = 0;
    // Lines counted in the current second, and in the seconds that have ended.
    unsigned long m_Refused = 0;
    unsigned long m_RefusedEnded = 0;
};
