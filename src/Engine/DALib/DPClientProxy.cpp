// CDPClientProxy (Net.h), the server's side of one client connection: queues outgoing messages,
// sends them packed into blocks, and measures the bytes that wait. CDPServer owns the proxies.
//
// Retail: DALib.dll, class CDPClientProxy.

#include "DALib/Net.h"
#include "DPNetCodec.h"

// Constants local to this file.
namespace
{
    const unsigned long BATCH_SIZE = 0x400;
    const unsigned long COMPRESSED_BATCH_SIZE = 0x800;
    constexpr DWORD QUEUE_HISTORY_INTERVAL_MS = 1000;
    constexpr double LINK_SATURATION_PER_BYTE = 0.0005;
} // namespace

// Retail: 0x065c36b0
CDPClientProxy::CDPClientProxy()
{
    m_LastActivityTime = timeGetTime();
    m_LastHistoryUpdateTime = m_LastActivityTime;
}

// Retail: 0x065c3710
CDPClientProxy::~CDPClientProxy()
{
    // The messages that were never sent.
    while (CDPMessage* const msg = m_SendQueue.GetNextMsg())
    {
        free(msg->Data);
        delete msg;
    }
}

// Retail: 0x065c3a00
bool CDPClientProxy::Send(void const* data, unsigned long size)
{
    CDPMessage* const message = new CDPMessage();
    message->SenderID = m_PlayerID;
    message->Size = size;
    unsigned char* const copy = (unsigned char*)(malloc(size));
    memcpy(copy, data, size);
    message->Data = copy;

    m_SendQueue.Lock();
    m_QueuedCount++;
    m_QueuedBytes += (int)size;
    m_SendQueue.Add(message);
    m_SendQueue.Unlock();

    SendMsgs();
    return true;
}

// Types and helpers local to this file.
namespace
{
    struct SendBlock
    {
        unsigned char* Data;
        unsigned long Size;
    };

    // Uses the deflated form in output when that is not larger.
    void DeflateBlock(DPNetCodec& codec, SendBlock& block, unsigned char* output, unsigned long capacity)
    {
        if (codec.Compress(block.Data, block.Size, output, capacity) &&
            codec.GetLastCompressedSize() <= block.Size)
        {
            block.Data = output;
            block.Size = codec.GetLastCompressedSize();
        }
    }
} // namespace

// Packs whole messages into blocks of up to BATCH_SIZE bytes; a longer message is a block of its
// own. Nothing marks a deflated block: the client tries to inflate every one
// (CDPClient::DispatchMsgs). After a failed send nothing more is sent; later messages stay in the
// queue.
// Retail: 0x065c3730
bool CDPClientProxy::SendMsgs()
{
    static DPNetCodec codec;

    if (!m_Connected)
        return false;

    m_SendQueue.Lock();
    if (m_SendQueue.PeekNextMsg() == nullptr)
    {
        m_SendQueue.Unlock();
        return true;
    }
    m_LastActivityTime = timeGetTime();

    unsigned long batchSize = 0;
    unsigned char batch[BATCH_SIZE];
    unsigned char compressedBatch[COMPRESSED_BATCH_SIZE];

    while (m_Connected)
    {
        CDPMessage* const msg = m_SendQueue.PeekNextMsg();
        if (msg == nullptr)
            break;

        if (msg->Size + batchSize <= BATCH_SIZE)
        {
            memcpy(batch + batchSize, msg->Data, msg->Size);
            batchSize += msg->Size;
            m_QueuedBytes -= (int)msg->Size;
            m_QueuedCount--;
        }
        else if (batchSize != 0)
        {
            // The message stays in the queue for the next round, when the batch is empty.
            SendBlock block = {batch, batchSize};
            DeflateBlock(codec, block, compressedBatch, sizeof(compressedBatch));
            m_Connected = m_Owner->SendTo(this, block.Data, block.Size);
            batchSize = 0;
            continue;
        }
        else
        {
            m_QueuedBytes -= (int)msg->Size;
            m_QueuedCount--;

            SendBlock block = {msg->Data, msg->Size};
            unsigned char* compressedMsg = nullptr;
            // A longer message would not fit into the client's buffer after inflating.
            if (msg->Size < DPNetCodec::MAX_DECOMPRESSED_SIZE)
            {
                // zlib needs up to 0.1% + 12 bytes more than the input.
                const unsigned long compressedMsgCapacity = msg->Size * 101 / 100 + 13;
                compressedMsg = (unsigned char*)(malloc(compressedMsgCapacity));

                // An empty send before the message; the next send sets m_Connected again.
                m_Connected = m_Owner->SendTo(this, batch, 0);

                if (compressedMsg != nullptr)
                    DeflateBlock(codec, block, compressedMsg, compressedMsgCapacity);
            }
            m_Connected = m_Owner->SendTo(this, block.Data, block.Size);
            free(compressedMsg);
        }

        // Removed also when the send failed.
        m_SendQueue.GetNextMsg();
        free(msg->Data);
        delete msg;
    }

    if (m_Connected && batchSize != 0)
    {
        SendBlock block = {batch, batchSize};
        DeflateBlock(codec, block, compressedBatch, sizeof(compressedBatch));
        m_Connected = m_Owner->SendTo(this, block.Data, block.Size);
    }
    m_SendQueue.Unlock();
    return true;
}

// Retail: 0x065c3ac0
bool CDPClientProxy::Disconnect()
{
    m_Owner->DisconnectClient(m_PlayerID);
    return true;
}

// Retail: 0x065c3ad0
bool CDPClientProxy::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Owner == nullptr)
        return false;
    return m_Owner->GetConnectionStats(this, info);
}

// Retail: 0x065c3b00
double CDPClientProxy::GetLinkSaturation() const
{
    return m_LinkSaturation;
}

// Retail: 0x065c3b10
void CDPClientProxy::UpdateQueueHistory()
{
    const DWORD now = timeGetTime();
    if (now - m_LastHistoryUpdateTime <= QUEUE_HISTORY_INTERVAL_MS)
        return;
    m_LastHistoryUpdateTime = now;

    const unsigned int serverSideBytes = m_Owner != nullptr ? m_Owner->GetSendQBytes(this) : 0;
    const unsigned int currentBytes = serverSideBytes + (unsigned int)m_QueuedBytes;

    m_QueueHistory[2] = m_QueueHistory[1];
    m_QueueHistory[1] = m_QueueHistory[0];
    m_QueueHistory[0] = currentBytes;

    const unsigned long sum = m_QueueHistory[0] + m_QueueHistory[1] + m_QueueHistory[2];
    m_LinkSaturation = (double)(sum / _countof(m_QueueHistory)) * LINK_SATURATION_PER_BYTE;
}

// Retail: 0x065c3b80
unsigned int CDPClientProxy::GetSendQSize() const
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQSize(this) : 0;
    return serverSide + (unsigned int)m_QueuedCount;
}

// Retail: 0x065c3ba0
unsigned int CDPClientProxy::GetSendQBytes() const
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQBytes(this) : 0;
    return serverSide + (unsigned int)m_QueuedBytes;
}

void CDPClientProxy::GetAddress(wchar_t* address, unsigned int capacity)
{
    if (address == nullptr || capacity == 0)
        return;
    address[0] = L'\0';
    if (m_Owner != nullptr)
        m_Owner->GetClientAddress(this, address, capacity);
}

std::string CDPClientProxy::GetLogAddress() const
{
    return m_Owner != nullptr ? m_Owner->GetClientLogAddress(this) : "(unknown)";
}
