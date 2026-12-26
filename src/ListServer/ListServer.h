// The list server's protocol: the connections and their handshake, the host entries made from
// HostData, and the server list handed out with Page / PageRes (docs/re/list_server_protocol.md).
// Runs on the main thread only; DirectPlay's threads reach it through the transport's events.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include "KeyExchange.h"
#include "Identity.h"
#include "ServerSettings.h"
#include "Transport.h"
#include "XMLReader.h"

#include <map>
#include <string>
#include <vector>

enum ConnectionState
{
    CONNECTION_NEW,             // waiting for Connect
    CONNECTION_KEY_EXCHANGE,    // ConnectRes sent, waiting for ConInfo
    CONNECTION_READY,           // ConInfoRes sent: HostData and Page are served
    CONNECTION_NOT_SERVED,      // the key exchange failed; closed at the handshake deadline
    CONNECTION_CLOSING,         // removed; waiting for DirectPlay's end of the player
};

struct ClientConnection
{
    DPNID Player;
    unsigned long Number;       // running number for the log
    std::string Address;
    ConnectionState State;
    DWORD Created;              // GetTickCount
    DWORD LastActivity;         // last message served
    unsigned long long Entry;   // serial of its host entry; 0 for none

    // The rate limits: counts since WindowStart.
    DWORD WindowStart;
    unsigned long WindowMessages;
    unsigned long WindowPages;
    bool NoticeLogged;          // a refusal was logged in this window

    // The pass over the list with pages 0, 1, 2, ...
    bool InPass;
    long NextPage;              // the PageNo that continues it
    unsigned long long Cursor;  // serial of the last row sent
    unsigned long RowsSent;

    unsigned long UnknownType;
    unsigned long Malformed;
    unsigned long OutOfOrder;   // served types in the wrong state
    std::string CloseReason;
};

// What a HostData message does to item 0, the session.
struct HostDataLists
{
    bool HasNew = false;
    bool HasMod = false;
    bool Deleted = false;
    std::vector<HostProperty> NewProperties;
    std::vector<HostProperty> ModProperties;
};

class ListServer
{
public:
    ListServer(const ServerSettings& settings, Transport* transport, const KeyExchange* keys);

    void HandleEvent(const TransportEvent& event);
    // Once a second: the deadlines and the end of identity holds.
    void Tick();
    void LogTotals() const;

private:
    void HandleConnected(const TransportEvent& event);
    void HandleReceived(ClientConnection& connection, const std::string& data);
    void HandleGone(const TransportEvent& event);
    void HandleConnect(ClientConnection& connection, const XMLMessage& document);
    void HandleConInfo(ClientConnection& connection, const XMLMessage& document);
    void HandleHostData(ClientConnection& connection, const XMLMessage& document);
    void HandlePage(ClientConnection& connection, const XMLMessage& document);

    void CountMalformed(ClientConnection& connection);
    // The steps of HandleHostData. RegisterEntry returns the HR of HostDataRes.
    bool ReadHostDataLists(const XMLMessage& document, int data, HostDataLists* lists, const char** why) const;
    bool MergeHostData(const HostDataLists& lists, std::vector<HostProperty>* properties, bool* exists, const char** why) const;
    void ChangeEntry(const ClientConnection& connection, HostEntry& entry, const std::vector<HostProperty>& properties);
    HRESULT RegisterEntry(ClientConnection& connection, const std::vector<HostProperty>& properties);
    bool ReadSessionItem(const XMLMessage& document, int list, bool* found, std::vector<HostProperty>* properties, const char** why) const;
    void AppendRow(std::string* out, const HostEntry& entry) const;
    void Notice(ClientConnection& connection, const char* format, ...);
    void Close(ClientConnection& connection, const char* reason);
    void RemoveEntry(ClientConnection& connection, const char* why);

    const ServerSettings& m_Settings;
    Transport* m_Transport;
    const KeyExchange* m_Keys;
    std::map<DPNID, ClientConnection> m_Connections;
    std::map<unsigned long long, HostEntry> m_Entries;     // in registration order
    std::map<std::string, unsigned long> m_AddressEntries;
    IdentityTable m_Identities{m_Settings, &m_Entries};
    unsigned long long m_NextSerial = 1;
    unsigned long m_NextNumber = 1;

    unsigned long m_Accepted = 0;
    unsigned long m_Registered = 0;
    unsigned long m_HostDataRefused = 0;
    unsigned long m_Pages = 0;
    unsigned long m_Unknown = 0;
    unsigned long m_Malformed = 0;
    unsigned long m_OutOfOrder = 0;
};
