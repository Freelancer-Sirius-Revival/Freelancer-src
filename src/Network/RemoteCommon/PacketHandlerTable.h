// Tables that name the function for each received packet. RemoteServer and RemoteClient have one
// for each channel.

#pragma once

#include "RPC/Packet.h"

#include <type_traits>

// The packet class that a handler takes as its first parameter.
template<typename HandlerType>
struct HandledPacket;

template<typename PacketType, typename... Receivers>
struct HandledPacket<void (*)(const PacketType&, Receivers...)>
{
    using Type = PacketType;
};

// Calls handler with the packet as its own class.
template<auto handler, typename... Receivers>
void HandlePacketAs(const CDAPacket* packet, Receivers... receivers)
{
    using PacketType = typename HandledPacket<std::decay_t<decltype(handler)>>::Type;
    handler(*static_cast<const PacketType*>(packet), receivers...);
}

template<typename... Receivers>
struct PacketHandler
{
    FLPacket ID;
    void (*Handle)(const CDAPacket* packet, Receivers... receivers);
};

// A packet without a handler is ignored.
template<unsigned int count, typename... Receivers>
void DispatchPacket(const PacketHandler<Receivers...> (&handlers)[count], const CDAPacket* packet,
                    Receivers... receivers)
{
    const unsigned int opcode = packet->GetOpcode();
    for (const PacketHandler<Receivers...>& handler : handlers)
    {
        if (FLPacketOpcode(handler.ID) == opcode)
        {
            handler.Handle(packet, receivers...);
            return;
        }
    }
}
