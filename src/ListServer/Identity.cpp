// The list server's server identities and the table that holds each one for one address.
//
// Decomp-only: the original game has no list server program.

#include "Identity.h"

#include "Log.h"
#include "Text.h"
#include "Decomp/MsvcrtCompat.h"

#include <iterator>

// Constants local to this file.
namespace
{
    // The ':' of gameOpts before the server signature and before the server id.
    constexpr int SIGNATURE_COLON = 5;
    constexpr int SERVER_ID_COLON = 6;
    // The client drops a row with this server id.
    constexpr unsigned int DROPPED_SERVER_ID = 0xffffffff;
} // namespace

bool ServerIdentityOf(const std::string& gameOpts, ServerIdentity* identity)
{
    // The same reading as CLoginMgr::Read, which cuts the text at its first six ':': ports, max
    // players, password, PvP, new players, then the signature and after the sixth ':' the id
    // (atoi, 32-bit wrap).
    size_t fifth = 0;
    size_t sixth = 0;
    int colons = 0;
    for (size_t index = 0; index < gameOpts.size() && colons < SERVER_ID_COLON; ++index)
    {
        if (gameOpts[index] != ':')
            continue;
        ++colons;
        if (colons == SIGNATURE_COLON)
            fifth = index;
        else if (colons == SERVER_ID_COLON)
            sixth = index;
    }
    if (colons < SERVER_ID_COLON)
        return false;
    const unsigned int id = (unsigned int)MsvcrtAtoi(gameOpts.c_str() + sixth + 1);
    if (id == DROPPED_SERVER_ID)
        return false;
    identity->Signature = gameOpts.substr(fifth + 1, sixth - fifth - 1);
    identity->ID = id;
    return true;
}

IdentityTable::IdentityTable(const ServerSettings& settings, std::map<unsigned long long, HostEntry>* entries)
    : m_Settings(settings), m_Entries(entries)
{
}

void IdentityTable::SetListed(HostEntry& entry, bool listed)
{
    if (entry.Listed == listed)
        return;
    entry.Listed = listed;
    if (listed)
        --m_Withheld;
    else
        ++m_Withheld;
}

bool IdentityTable::HoldRanOut(const Record& record, DWORD now) const
{
    return now - record.ReleasedAt >= m_Settings.IdentityHoldSeconds * 1000;
}

// The holder's last entry with the identity went: the hold starts. When the address or the table
// already has its maximum of holds without an entry, the identity passes at once instead.
void IdentityTable::StartHold(RecordIterator record)
{
    Record& data = record->second;
    const auto found = m_AddressHolds.find(data.Holder);
    const unsigned long addressHolds = found != m_AddressHolds.end() ? found->second : 0;
    if (m_Holds >= m_Settings.MaxEntries || addressHolds >= m_Settings.MaxEntriesPerAddress)
    {
        Pass(record);
        return;
    }
    ++m_AddressHolds[data.Holder];
    ++m_Holds;
    data.Held = true;
    data.ReleasedAt = GetTickCount();
}

void IdentityTable::EndHold(Record& data)
{
    if (!data.Held)
        return;
    data.Held = false;
    const auto found = m_AddressHolds.find(data.Holder);
    if (found != m_AddressHolds.end() && --found->second == 0)
        m_AddressHolds.erase(found);
    --m_Holds;
}

// The identity passes to the address of the oldest entry with it, and that address's entries are
// listed. The record ends when no entry has the identity.
void IdentityTable::Pass(RecordIterator record)
{
    Record& data = record->second;
    EndHold(data);
    if (data.Entries.empty())
    {
        m_Records.erase(record);
        return;
    }
    const std::string previous = data.Holder;
    const HostEntry& oldest = m_Entries->find(*data.Entries.begin())->second;
    data.Holder = oldest.Address;
    data.HolderEntries = 0;
    for (unsigned long long serial : data.Entries)
    {
        HostEntry& entry = m_Entries->find(serial)->second;
        if (entry.Address == data.Holder)
        {
            ++data.HolderEntries;
            SetListed(entry, true);
        }
    }
    LogEvent("server identity %s:%lu passed from %s to %s; entry %llu listed", QuoteForLog(record->first.Signature).c_str(), record->first.ID,
             previous.c_str(), data.Holder.c_str(), oldest.Serial);
}

// An expired hold ends first; Pass can erase the record.
void IdentityTable::Attach(HostEntry& entry, unsigned long connectionNumber)
{
    entry.Listed = true;
    if (m_Settings.IdentityHoldSeconds == 0 || !entry.HasIdentity)
        return;
    RecordIterator record = m_Records.find(entry.Identity);
    if (record != m_Records.end() && record->second.Held && HoldRanOut(record->second, GetTickCount()))
    {
        Pass(record);
        record = m_Records.find(entry.Identity);
    }
    if (record == m_Records.end())
    {
        Record fresh;
        fresh.Holder = entry.Address;
        fresh.HolderEntries = 0;
        fresh.Held = false;
        fresh.ReleasedAt = 0;
        record = m_Records.emplace(entry.Identity, fresh).first;
    }
    Record& data = record->second;
    data.Entries.insert(entry.Serial);
    if (data.Holder == entry.Address)
    {
        ++data.HolderEntries;
        EndHold(data);
        return;
    }
    SetListed(entry, false);
    LogEvent("entry %llu of connection %lu not listed: its server identity is held by %s", entry.Serial, connectionNumber, data.Holder.c_str());
}

// The entry must still exist.
void IdentityTable::Detach(const HostEntry& entry)
{
    if (!entry.Listed)
        --m_Withheld;
    if (m_Settings.IdentityHoldSeconds == 0 || !entry.HasIdentity)
        return;
    const RecordIterator record = m_Records.find(entry.Identity);
    if (record == m_Records.end() || record->second.Entries.erase(entry.Serial) == 0)
        return;
    // HolderEntries counts only the entries of the holder.
    if (entry.Address == record->second.Holder && --record->second.HolderEntries == 0)
        StartHold(record);
}

void IdentityTable::Tick()
{
    if (m_Holds == 0)
        return;
    const DWORD now = GetTickCount();
    for (RecordIterator record = m_Records.begin(); record != m_Records.end();)
    {
        const RecordIterator next = std::next(record);
        if (record->second.Held && HoldRanOut(record->second, now))
            Pass(record);
        record = next;
    }
}
