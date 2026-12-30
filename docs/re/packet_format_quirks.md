# Packet compatibility with Freelancer 1.1

This page lists the packets with fields that are not sent, that are cut, or that the encoder and the
decoder treat differently. It is for contributors who change a packet
class or a codec and for authors of tools that read the packets.

Clients and servers of Freelancer 1.1 and of the decomp must agree on every byte, so the decomp
keeps this encoding. The codecs are in `src/Network/RemoteCommon`, and the header of each packet
class lists its fields. [Network hardening](../network_hardening.md) lists the packets that are
refused.

Channel 1 is `FLPACKET_COMMON_*` (both directions), channel 2 `FLPACKET_SERVER_*` (server to
client) and channel 3 `FLPACKET_CLIENT_*` (client to server).

The codecs also have a form for single player, named in some entries below. Single player passes
[pointers to packets](server.md#in-single-player), so these bytes are not sent in the game.

## 1. All packets

- **One packet per message.** The server reads only the first packet of a client message correctly,
  because it does not move its read position behind the packet. A client must send each packet in a
  message of its own. The client reads any number of packets from one server message.
- **Unknown packet types.** The client skips the two bytes of the header and reads on. The server
  disconnects the client.
- **Cut counts.** These counts are cut to the given width, but all entries are sent. A longer list
  makes the rest of the message unreadable.

| Packet | Count | Width |
|---|---|---|
| Equipment lists (SETEQUIPMENT, SETCARGO, REQEQUIPMENT, REQCARGO, REMOTEOBJECTCARGOUPDATE), TRACTOROBJECTS, DAMAGEOBJECT | Items, objects, damage entries | 16 bits |
| CHARACTERINFO | Characters, items of one character | 8 bits |
| CREATELOOT, MISCOBJUPDATE | Loot items, player IDs | 8 bits |
| FIREWEAPON | Launchers | 8 bits |
| PLAYERLIST | Characters of the name, with the terminator | 8 bits |
| CREATESHIP, CREATESOLAR | Characters of the display name, bytes of a hardpoint name | 8 bits |

The decomp's server sends at most 255 items of a character in CHARACTERINFO, the mounted ones first.
If the selected character has more, a SETEQUIPMENT with the complete list follows when it enters its
base or space ([GA-233](../retail_bugs_fixed.md#ga-233)).

### Undefined bytes

Freelancer 1.1 sends what the memory held before in these fields, so do not read a meaning into them.
The decomp sends 0, except where the table says otherwise.

| Packet | Bytes |
|---|---|
| SETREPUTATION | The affiliation after a change of reputation; the attitude after a character is selected. |
| CHARACTERINFO | `SaveFailureCount` in the answer to a refused CREATENEWCHAR. |
| LOADHINT | The accessory IDs behind the count of the costume. |
| SPOBJUPDATE | The throttle. The decomp sends the throttle of the ship. |
| REQUEST_BEST_PATH | Bytes `0x09` to `0x0b` of the player's request. |
| SETDIRECTIVE | Padding, bytes `0x09` to `0x0b` and `0x91` to `0x93` of the record. Undefined in the decomp too. |

## 2. Channel 1, both directions

### `0x02` FIREWEAPON

- Each component of the target position has its own width: small, medium or a full float. The z
  component has no medium width.
- For exactly one launcher a flag replaces the count. For 257 launchers the count is missing as
  well, but the flag is not set.

### `0x12` PLAYER_TRADE

- The packet ends with the ID of the other player, except for `PLAYER_TRADE_TERMINATE_TRADE`. The
  encoder on the client and the decoder on the server do not count these four bytes in the length,
  except for the three requests (initiate, request, stop request).
- The decoder skips the player ID of `PLAYER_TRADE_ACCEPT_TRADE` and gives 0.
- An action with several bits has only the header and the action byte.

### `0x1b` POP_UP_DIALOG

Freelancer 1.1 sends the correct length of the text, but as many bytes of the text as the title has.
Its receiver reads the text by its own length, so only a title and a text of the same length arrive
intact. The decomp sends the whole text ([GA-043](../retail_bugs_fixed.md#ga-043)), which the
original receiver reads correctly. The bytes are the same when both have the same length.

## 3. Channel 2, server to client

### `0x04` CREATESHIP and `0x42` CREATESOLAR

- The left and right hand of a costume are not sent. For CREATESHIP the angular velocity is not sent
  either.
- Only the low byte of the ID of a collision group is sent.
- A hardpoint in the fixed list of `ServerChannelCodecs.cpp` is sent as a code, any other as text.
  Both sides need the same list.
- The loadout ID and the damage list are not sent in multiplayer.

### `0x05` DAMAGEOBJECT

The owner of the object that caused the damage is not sent.

### `0x08` CHARSELECTVERIFIED

The field at `+0x04` is not sent.

### `0x28` CREATELOOT

- Velocity and orientation are not sent in multiplayer.
- In single player the client takes the loot object of the server and does not read the
  orientation.

### `0x29` SETREPUTATION

Multiplayer sends the flags, the target, the affiliation when it is set, and the attitude. Names and
relations are part of the single player form only.

### `0x2b` SETGROUPFEELINGS (GA-045)

The encoder writes no number of relations, but the decoder reads one with 16 bits. No server sends
this packet.

### `0x2c` CREATEMINE and `0x37` CREATEGUIDED

The player who owns the object is not sent. For CREATEMINE the orientation and both velocities are
not sent in multiplayer.

### `0x32` REQUESTSPACESCRIPT (GA-217)

The packet has only the object and the name of the script. The client uses position 0 and camera
mode 1.

### `0x4f` SENDCOMM

- The duration is one byte: the value times 0.1, times 255, without the fraction. The order of the
  multiplications decides the byte. The decoder multiplies by 2/51.
- The left and right hand of the costume are not sent.

### `0x54` MISCOBJUPDATE

The text ends at its first 0 character, and its length is cut to 16 bits.

## 4. Channel 3, client to server

| Packet | Behaviour |
|---|---|
| `0x05` REQUESTCHARINFO | The `bool` of the call is not sent. |
| `0x0a` GFREQUESTSHIPINFO, `0x22` DBGCREATESHIP | No client sends them. |
| `0x27` TRADERESPONSE (GA-042) | The encoder sends the value of a pointer instead of the data, but the decoder reads the data. No client sends this packet. |
| `0x31` REQUEST_EVENT, `0x32` REQUEST_CANCEL | The type and the last argument are cut to one byte. |
