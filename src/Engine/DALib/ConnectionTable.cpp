// The limits on connections that have not logged in yet: CConnectionTable, CLogBudget and
// ConnectionAddressKey (ConnectionTable.h).
//
// Decomp-only: no retail counterpart.

#include "ConnectionTable.h"

#include <cstdio>

// Constants and helpers local to this file.
namespace
{
    // Login timeouts count toward a block for this many milliseconds.
    const unsigned long TIMEOUT_WINDOW = 60000;
    const unsigned long LOG_SECOND = 1000;
    // A difference on the wrapping clock above half its range means now lies before then.
    const unsigned long MAX_ELAPSED = 0x7fffffffUL;
    // An IPv6 address has eight 16-bit words; its /64 prefix is the first four.
    const size_t IPV6_WORDS = 8;
    const size_t IPV6_PREFIX_WORDS = 4;
    // The sixth word of an IPv4-mapped IPv6 address (::ffff:a.b.c.d).
    const unsigned long IPV4_MAPPED_WORD = 0xffff;

    // Milliseconds from then to now on the wrapping clock; 0 when now lies before then.
    unsigned long Elapsed(unsigned long now, unsigned long then)
    {
        const unsigned long elapsed = now - then;
        return elapsed > MAX_ELAPSED ? 0 : elapsed;
    }

    unsigned long Milliseconds(int seconds)
    {
        return (unsigned long)seconds * 1000UL;
    }

    // The pieces of text between the separators; a text without one is one piece.
    std::vector<std::string> Split(const std::string& text, char separator)
    {
        std::vector<std::string> pieces;
        size_t start = 0;
        for (;;)
        {
            const size_t end = text.find(separator, start);
            if (end == std::string::npos)
            {
                pieces.push_back(text.substr(start));
                return pieces;
            }
            pieces.push_back(text.substr(start, end - start));
            start = end + 1;
        }
    }

    // The value of a hexadecimal digit; -1 for another character.
    int HexDigit(char character)
    {
        if (character >= '0' && character <= '9')
            return character - '0';
        if (character >= 'a' && character <= 'f')
            return character - 'a' + 10;
        if (character >= 'A' && character <= 'F')
            return character - 'A' + 10;
        return -1;
    }

    // Reads a dotted IPv4 address (four decimal numbers of one to three digits, each at most
    // 255) into value, the first number in the top byte.
    bool ParseIpv4(const std::string& text, unsigned long& value)
    {
        const std::vector<std::string> numbers = Split(text, '.');
        if (numbers.size() != 4)
            return false;
        value = 0;
        for (const std::string& number : numbers)
        {
            if (number.empty() || number.size() > 3)
                return false;
            unsigned long part = 0;
            for (const char character : number)
            {
                if (character < '0' || character > '9')
                    return false;
                part = part * 10 + (unsigned long)(character - '0');
            }
            if (part > 255)
                return false;
            value = (value << 8) | part;
        }
        return true;
    }

    // Appends the 16-bit words of one side of an IPv6 address (groups of one to four hex digits
    // between colons) to words; an empty side has none. With ipv4Last the last group may be a
    // dotted IPv4 address, which gives two words.
    bool ParseGroups(const std::string& side, bool ipv4Last, std::vector<unsigned long>& words)
    {
        if (side.empty())
            return true;
        const std::vector<std::string> groups = Split(side, ':');
        for (size_t index = 0; index < groups.size(); ++index)
        {
            const std::string& group = groups[index];
            if (ipv4Last && index + 1 == groups.size() && group.find('.') != std::string::npos)
            {
                unsigned long ipv4 = 0;
                if (!ParseIpv4(group, ipv4))
                    return false;
                words.push_back(ipv4 >> 16);
                words.push_back(ipv4 & 0xffff);
                continue;
            }
            if (group.empty() || group.size() > 4)
                return false;
            unsigned long word = 0;
            for (const char character : group)
            {
                const int digit = HexDigit(character);
                if (digit < 0)
                    return false;
                word = word * 16 + (unsigned long)digit;
            }
            words.push_back(word);
        }
        return true;
    }

    // Reads an IPv6 address without a zone into its eight 16-bit words. "::" stands for one or
    // more zero words and appears once at most.
    bool ParseIpv6(const std::string& text, unsigned long (&words)[IPV6_WORDS])
    {
        std::vector<unsigned long> head;
        std::vector<unsigned long> tail;
        const size_t gap = text.find("::");
        if (gap == std::string::npos)
        {
            if (!ParseGroups(text, true, head) || head.size() != IPV6_WORDS)
                return false;
        }
        else
        {
            const std::string before = text.substr(0, gap);
            const std::string after = text.substr(gap + 2);
            if (after.find("::") != std::string::npos)
                return false;
            // "::" stands for at least one zero word.
            if (!ParseGroups(before, false, head) || !ParseGroups(after, true, tail) ||
                head.size() + tail.size() > IPV6_WORDS - 1)
                return false;
        }

        for (size_t index = 0; index < IPV6_WORDS; ++index)
            words[index] = 0;
        for (size_t index = 0; index < head.size(); ++index)
            words[index] = head[index];
        for (size_t index = 0; index < tail.size(); ++index)
            words[IPV6_WORDS - tail.size() + index] = tail[index];
        return true;
    }
} // namespace

std::string ConnectionAddressKey(const std::string& address)
{
    if (address.find(':') == std::string::npos)
        return address;

    // A zone (fe80::1%4) names the server's interface, so it stays with the prefix: the same
    // prefix on two links counts as two addresses.
    const size_t percent = address.find('%');
    const std::string text = address.substr(0, percent);
    const std::string zone = percent == std::string::npos ? std::string() : address.substr(percent + 1);
    if (percent != std::string::npos && (zone.empty() || zone.find_first_not_of("0123456789") != std::string::npos))
        return address;

    unsigned long words[IPV6_WORDS];
    if (!ParseIpv6(text, words))
        return address;

    char buffer[32];
    const bool mapped = words[0] == 0 && words[1] == 0 && words[2] == 0 && words[3] == 0 && words[4] == 0 &&
                        words[5] == IPV4_MAPPED_WORD;
    if (mapped)
    {
        snprintf(buffer, sizeof(buffer), "%lu.%lu.%lu.%lu", words[6] >> 8, words[6] & 0xff, words[7] >> 8,
                 words[7] & 0xff);
        return buffer;
    }

    // The prefix in its short form: the groups up to the last one that is not zero, then "::".
    size_t groups = IPV6_PREFIX_WORDS;
    while (groups > 0 && words[groups - 1] == 0)
        --groups;
    std::string key;
    for (size_t index = 0; index < groups; ++index)
    {
        if (index > 0)
            key += ':';
        snprintf(buffer, sizeof(buffer), "%lx", words[index]);
        key += buffer;
    }
    key += "::";
    if (percent != std::string::npos)
        key += "%" + zone;
    key += "/64";
    return key;
}

void CConnectionTable::SetSettings(const CConnectionSettings& settings)
{
    m_Settings = settings;
}

void CConnectionTable::Clear()
{
    m_Connections.clear();
    m_Addresses.clear();
    m_Events.clear();
}

// Per-address limits turn away the newcomer. At the global pending limit, make room for it among
// the existing connections.
CConnectionTable::Verdict CConnectionTable::Connect(void* connection, const std::string& address,
                                                    unsigned long now)
{
    const AddressMap::iterator record = m_Addresses.find(address);
    if (record != m_Addresses.end() && CheckBlock(record, now))
        return REFUSE_BLOCKED;

    int addressPending = 0;
    int addressConnections = 0;
    int allPending = 0;
    for (ConnectionMap::const_iterator it = m_Connections.begin(); it != m_Connections.end(); ++it)
    {
        const CConnection& other = it->second;
        if (other.IsPending())
            ++allPending;
        if (other.m_Address != address)
            continue;
        ++addressConnections;
        if (other.IsPending())
            ++addressPending;
    }

    if (m_Settings.m_MaxPendingPerAddress > 0 && addressPending >= m_Settings.m_MaxPendingPerAddress)
        return REFUSE_PENDING_PER_ADDRESS;
    if (m_Settings.m_MaxConnectionsPerAddress > 0 && addressConnections >= m_Settings.m_MaxConnectionsPerAddress)
        return REFUSE_CONNECTIONS_PER_ADDRESS;
    if (m_Settings.m_MaxPending > 0 && allPending >= m_Settings.m_MaxPending)
        MakeRoom(now);

    CConnection& added = m_Connections[connection];
    added = CConnection();
    added.m_Address = address;
    added.m_ConnectTime = now;
    return ACCEPT;
}

// The address with the most pending connections gives up its oldest one. Only a created
// connection can be closed, so the addresses that have one are compared; among addresses with
// equally many, the oldest connection goes. Without a created pending connection nothing is
// closed.
void CConnectionTable::MakeRoom(unsigned long now)
{
    std::map<std::string, int> pendingByAddress;
    for (ConnectionMap::const_iterator it = m_Connections.begin(); it != m_Connections.end(); ++it)
    {
        if (it->second.IsPending())
            ++pendingByAddress[it->second.m_Address];
    }

    ConnectionMap::iterator victim = m_Connections.end();
    int victimPending = 0;
    for (ConnectionMap::iterator it = m_Connections.begin(); it != m_Connections.end(); ++it)
    {
        const CConnection& candidate = it->second;
        if (!candidate.IsPending() || !candidate.m_Created)
            continue;
        const int pending = pendingByAddress[candidate.m_Address];
        const bool first = victim == m_Connections.end();
        if (first || pending > victimPending ||
            (pending == victimPending &&
             Elapsed(now, candidate.m_ConnectTime) > Elapsed(now, victim->second.m_ConnectTime)))
        {
            victim = it;
            victimPending = pending;
        }
    }
    if (victim == m_Connections.end())
        return;

    victim->second.m_Closing = true;
    CEvent event = {EVENT_CLOSE_PENDING_LIMIT, victim->first, victim->second.m_Address, 0};
    m_Events.push_back(event);
}

void CConnectionTable::Created(void* connection, unsigned long now)
{
    const ConnectionMap::iterator found = m_Connections.find(connection);
    if (found == m_Connections.end())
        return;
    found->second.m_Created = true;
    found->second.m_CreateTime = now;
}

void CConnectionTable::LoggedIn(void* connection)
{
    const ConnectionMap::iterator found = m_Connections.find(connection);
    if (found == m_Connections.end())
        return;
    found->second.m_LoggedIn = true;
}

void CConnectionTable::Closed(void* connection)
{
    m_Connections.erase(connection);
    for (std::vector<CEvent>::iterator it = m_Events.begin(); it != m_Events.end();)
    {
        if (it->m_Connection == connection)
            it = m_Events.erase(it);
        else
            ++it;
    }
}

// Measure the login deadline from creation. Queue close requests here so the caller can process
// them after the scan.
void CConnectionTable::Tick(unsigned long now)
{
    if (m_Settings.m_LoginSeconds > 0)
    {
        const unsigned long loginTime = Milliseconds(m_Settings.m_LoginSeconds);
        for (ConnectionMap::iterator it = m_Connections.begin(); it != m_Connections.end(); ++it)
        {
            CConnection& connection = it->second;
            if (!connection.IsPending() || !connection.m_Created)
                continue;
            if (Elapsed(now, connection.m_CreateTime) < loginTime)
                continue;
            connection.m_Closing = true;
            CEvent event = {EVENT_CLOSE_LOGIN_TIME, it->first, connection.m_Address, 0};
            m_Events.push_back(event);
            CountTimeout(connection.m_Address, now);
        }
    }

    for (AddressMap::iterator it = m_Addresses.begin(); it != m_Addresses.end();)
    {
        CheckBlock(it, now);
        ForgetOldTimeouts(it->second, now);
        if (!it->second.m_Blocked && it->second.m_Timeouts.empty())
            it = m_Addresses.erase(it);
        else
            ++it;
    }
}

void CConnectionTable::TakeEvents(std::vector<CEvent>& events)
{
    events.insert(events.end(), m_Events.begin(), m_Events.end());
    m_Events.clear();
}

// Count login timeouts within the last minute. Skip addresses already blocked.
void CConnectionTable::CountTimeout(const std::string& address, unsigned long now)
{
    if (m_Settings.m_BlockAfterTimeouts <= 0)
        return;
    CAddress& record = m_Addresses[address];
    if (record.m_Blocked)
        return;

    ForgetOldTimeouts(record, now);
    record.m_Timeouts.push_back(now);
    if ((int)record.m_Timeouts.size() < m_Settings.m_BlockAfterTimeouts)
        return;

    CEvent event = {EVENT_BLOCKED, nullptr, address, (int)record.m_Timeouts.size()};
    m_Events.push_back(event);
    record.m_Blocked = true;
    record.m_BlockStart = now;
    record.m_Timeouts.clear();
}

// Expire the block and queue its notification on the first check after the deadline.
bool CConnectionTable::CheckBlock(AddressMap::iterator address, unsigned long now)
{
    CAddress& record = address->second;
    if (!record.m_Blocked)
        return false;
    if (Elapsed(now, record.m_BlockStart) < Milliseconds(m_Settings.m_BlockSeconds))
        return true;

    record.m_Blocked = false;
    CEvent event = {EVENT_UNBLOCKED, nullptr, address->first, 0};
    m_Events.push_back(event);
    return false;
}

void CConnectionTable::ForgetOldTimeouts(CAddress& address, unsigned long now) const
{
    std::vector<unsigned long>& timeouts = address.m_Timeouts;
    for (std::vector<unsigned long>::iterator it = timeouts.begin(); it != timeouts.end();)
    {
        if (Elapsed(now, *it) >= TIMEOUT_WINDOW)
            it = timeouts.erase(it);
        else
            ++it;
    }
}

bool CLogBudget::Take(unsigned long now)
{
    Advance(now);
    if (m_Lines < LINES_PER_SECOND)
    {
        ++m_Lines;
        return true;
    }
    ++m_Refused;
    return false;
}

unsigned long CLogBudget::TakeRefused(unsigned long now)
{
    Advance(now);
    const unsigned long refused = m_RefusedEnded;
    m_RefusedEnded = 0;
    return refused;
}

void CLogBudget::Clear()
{
    *this = CLogBudget();
}

// Starts a new second when the current one has ended.
void CLogBudget::Advance(unsigned long now)
{
    if (!m_Started)
    {
        m_Started = true;
        m_SecondStart = now;
        return;
    }
    if (Elapsed(now, m_SecondStart) < LOG_SECOND)
        return;
    m_RefusedEnded += m_Refused;
    m_Refused = 0;
    m_Lines = 0;
    m_SecondStart = now;
}
