// The list server's host entries and the server identities they carry: the pair (server signature,
// server id) that the client's list keeps once, and the table that lists an identity only for the
// address that registered it first.
//
// The client keeps the first row of each identity and drops the later ones (CLoginMgr::Read). An
// identity is therefore held by the first address that registers an entry with it: entries with
// the same identity from other addresses are kept and answered but not listed. The hold lasts while
// an entry of the holder with that identity exists and identity_hold_seconds after the last one
// went away; then the identity passes to the address of the oldest remaining entry with it.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include "ServerSettings.h"

#include <map>
#include <set>
#include <string>
#include <vector>

struct HostProperty
{
    std::string Name;
    std::string Value;          // UTF-8, control characters replaced by spaces
};

// What the client compares to drop duplicates: the text between the fifth and the sixth ':' of
// gameOpts, and the number after the sixth as atoi reads it.
struct ServerIdentity
{
    std::string Signature;
    unsigned long ID = 0;

    bool operator<(const ServerIdentity& other) const
    {
        return Signature != other.Signature ? Signature < other.Signature : ID < other.ID;
    }
    bool operator==(const ServerIdentity& other) const { return Signature == other.Signature && ID == other.ID; }
};

struct HostEntry
{
    unsigned long long Serial;  // registration order; first column of its row
    std::string Address;        // IPv4 address of the registering connection
    std::vector<HostProperty> Properties;   // of item 0, the session
    bool Identified;
    ServerIdentity Identity;
    bool Listed;                // false while another address holds the identity
};

// False when the client drops a row with this gameOpts (fewer than six ':' or an id of -1).
bool ServerIdentityOf(const std::string& gameOpts, ServerIdentity* identity);

class IdentityTable
{
public:
    IdentityTable(const ServerSettings& settings, std::map<unsigned long long, HostEntry>* entries);

    // Sets entry.Listed. For an entry that registers or whose identity has changed.
    void Attach(HostEntry& entry, unsigned long connectionNumber);
    // For an entry that goes or whose identity is about to change.
    void Detach(const HostEntry& entry);
    // Once a second: ends the holds that ran out.
    void Tick();

    unsigned long GetWithheldCount() const { return m_Withheld; }
    size_t GetRecordCount() const { return m_Records.size(); }
    unsigned long GetHoldCount() const { return m_Holds; }

private:
    struct Record
    {
        std::string Holder;                     // the holding address
        std::set<unsigned long long> Entries;   // oldest first
        unsigned long HolderEntries;            // those of the holder
        bool Held;                              // the holder has no entry left; the hold runs since
                                                // ReleasedAt
        DWORD ReleasedAt;
    };
    typedef std::map<ServerIdentity, Record>::iterator RecordIterator;

    void SetListed(HostEntry& entry, bool listed);
    void StartHold(RecordIterator record);
    void EndHold(Record& record);
    void Pass(RecordIterator record);
    bool HoldRanOut(const Record& record, DWORD now) const;

    const ServerSettings& m_Settings;
    std::map<unsigned long long, HostEntry>* m_Entries;
    std::map<ServerIdentity, Record> m_Records;
    std::map<std::string, unsigned long> m_AddressHolds;    // running holds per holding address
    unsigned long m_Holds = 0;                              // running holds in total
    unsigned long m_Withheld = 0;                           // entries not listed
};
