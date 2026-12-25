// The list server's transport: a DirectPlay 8 server of a client/server session with Freelancer's
// application GUID, hosted on the IPv4 adapters only.
//
// DirectPlay's threads run the message handler. It decides on connects at once (the total and
// per-address connection limits) and queues everything else as events for the main thread, which
// takes them with TakeEvents. DirectPlay itself discards a message larger than the message limit
// (DPN_CAPS_EX); where it cannot, the handler reports such a message for closing without copying
// it. The bytes waiting in the queue are limited; a connection whose message does not fit is
// reported for closing. Nothing of the protocol is read here.
//
// Decomp-only: the original game has no list server program.

#pragma once

#include "ServerSettings.h"
#include "SDK/DPlay8Min.h"

#include <map>
#include <set>
#include <string>
#include <vector>

enum TransportEventKind
{
    TRANSPORT_EVENT_CONNECTED,      // Address is the client's IP address as text
    TRANSPORT_EVENT_RECEIVED,       // Data holds one message as received
    TRANSPORT_EVENT_OVERSIZED,      // a message larger than max_message_bytes (Size); not read
    TRANSPORT_EVENT_FLOODED,        // a message was dropped because the queue was full
    TRANSPORT_EVENT_GONE,           // Reason: DPNDESTROYPLAYERREASON_*
};

struct TransportEvent
{
    TransportEventKind Kind;
    DPNID Player;
    std::string Address;
    std::string Data;
    unsigned long Size;
    DWORD Reason;
};

struct TransportCounts
{
    unsigned long Refused;          // connects refused by a limit
    unsigned long Oversized;        // messages above max_message_bytes
    unsigned long Dropped;          // messages dropped because the queue was full
};

// {A690F026-26F0-4E57-ACA0-ECF868E48D21}
extern const GUID FREELANCER_APP_GUID;

class Transport
{
public:
    Transport();
    ~Transport();

    bool Start(const ServerSettings& settings, std::string* error);
    // Every client is removed.
    void Stop();

    // Signalled when events are waiting.
    HANDLE GetWakeEvent() const { return m_Wake; }
    void TakeEvents(std::vector<TransportEvent>* events);

    // One guaranteed message with its NUL; asynchronous, DirectPlay copies the text.
    void Send(DPNID player, const std::string& text);
    // The client's TRANSPORT_EVENT_GONE follows.
    void RemoveClient(DPNID player);
    unsigned long GetSendQueueBytes(DPNID player) const;

    // Once a second: logs the number of refused connects not logged yet.
    void Tick();
    TransportCounts GetCounts();

private:
    // The player context of an accepted connect.
    struct Peer
    {
        std::string Address;
    };

    static HRESULT WINAPI HandleMessage(void* context, DWORD id, void* message);
    HRESULT HandleIndicateConnect(DPNMSG_INDICATE_CONNECT* indicate);
    void HandleReceive(const DPNMSG_RECEIVE* receive);
    void Push(TransportEvent&& event, size_t bytes);
    void Forget(const Peer* peer);
    void NoteRefusal(const std::string& address, const char* limit);
    void ListIPv4Adapters(std::vector<GUID>* adapters, GUID* base);
    void LogListening();

    IDirectPlay8Server* m_Server = nullptr;
    const ServerSettings* m_Settings = nullptr;
    HANDLE m_Wake = nullptr;
    CRITICAL_SECTION m_Lock;

    // Guarded by m_Lock.
    bool m_Accepting = false;
    std::vector<TransportEvent> m_Events;
    size_t m_QueuedBytes = 0;
    unsigned long m_Connections = 0;
    std::map<std::string, unsigned long> m_AddressConnections;
    std::set<DPNID> m_Flooded;              // clients with a dropped message, reported once
    DWORD m_LastRefusalLog = 0;
    unsigned long m_RefusalsNotLogged = 0;
    TransportCounts m_Counts = {};
};
