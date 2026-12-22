// The limits on connections that have not logged in yet (ConnectionSettings): which connections
// are pending, from which address and since when, and which addresses are blocked. The table
// answers whether a connect is accepted and names the connections to close. A connection is named
// by a handle that is unique while it is open. Every time is in milliseconds of one 32-bit clock
// that wraps (timeGetTime). Decomp-only: no retail counterpart.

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

class ConnectionTable
{
public:
    enum Verdict
    {
        ACCEPT,
        REFUSE_BLOCKED,
        REFUSE_PENDING_PER_ADDRESS,
        REFUSE_CONNECTIONS_PER_ADDRESS,
    };

    enum EventKind
    {
        // Close Connection: it did not log in within the login time.
        EVENT_CLOSE_LOGIN_TIME,
        // Close Connection: it makes room at the limit of pending connections.
        EVENT_CLOSE_PENDING_LIMIT,
        // Address is blocked after Count connections that ran out of login time.
        EVENT_BLOCKED,
        // The block of Address has ended.
        EVENT_UNBLOCKED,
    };

    class Event
    {
    public:
        EventKind Kind;
        // The connection to close; null for EVENT_BLOCKED and EVENT_UNBLOCKED.
        void* Connection;
        std::string Address;
        int Count;
    };

    void SetSettings(const ConnectionSettings& settings);
    // Forgets every connection, address and event.
    void Clear();

    // A connect from address; an accepted connection is pending from now on. At the limit of
    // pending connections the connection that makes room is named by an event.
    Verdict Connect(void* connection, const std::string& address, unsigned long now);
    // The connection's player exists: its login time starts, and it can be closed from now on.
    void Created(void* connection, unsigned long now);
    void LoggedIn(void* connection);
    // The connection is gone; an event that names it is dropped.
    void Closed(void* connection);
    // Queues an event for each connection over its login time and ends the blocks that are over.
    void Tick(unsigned long now);
    // Appends the events since the last call to events.
    void TakeEvents(std::vector<Event>& events);

private:
    class ConnectionRecord
    {
    public:
        std::string Address;
        unsigned long ConnectTime = 0;
        unsigned long CreateTime = 0;
        bool Created = false;
        bool LoggedIn = false;
        // A close event names it; Closed follows.
        bool Closing = false;

        bool IsPending() const
        {
            return !LoggedIn && !Closing;
        }
    };

    // An address with connections closed by the login time in the last 60 seconds, or a block.
    class AddressRecord
    {
    public:
        std::vector<unsigned long> Timeouts;
        bool Blocked = false;
        unsigned long BlockStart = 0;
    };

    typedef std::map<void*, ConnectionRecord> ConnectionMap;
    typedef std::map<std::string, AddressRecord> AddressMap;

    void MakeRoom(unsigned long now);
    void CountTimeout(const std::string& address, unsigned long now);
    // Ends the block of the address when it is over; true while it is still blocked.
    bool CheckBlock(AddressMap::iterator address, unsigned long now);
    void ForgetOldTimeouts(AddressRecord& address, unsigned long now) const;

    ConnectionSettings m_Settings;
    ConnectionMap m_Connections;
    AddressMap m_Addresses;
    std::vector<Event> m_Events;
};

// At most LINES_PER_SECOND log lines in each second; the lines over the budget are counted and
// reported once their second has ended.
class LogBudget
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
