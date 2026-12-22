// Packet registration for the three channels in the remote DLLs (rpclocal has its own
// PacketRegistry.cpp).
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

class CPacketFactory;

// Each returns 0, or 4 for a null packetFactory.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory);
int RPCRegisterServerPackets(CPacketFactory* packetFactory);
int RPCRegisterClientPackets(CPacketFactory* packetFactory);
