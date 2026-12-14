# Freelancer list server

Dedicated servers register with `listserver.exe` so players can find them in the Internet
server browser. The service is optional. Its [protocol](re/list_server_protocol.md) works
with the original `gundll.dll` and the rebuilt library in `src\Network\GunDll`.

Build `src\ListServer` and run the console program from `bin\`, `bin_debug\` or `binasan\`.

## Running the list server

```
listserver.exe [-port <udp port>] [-ini <settings file>]
```

Enable DirectPlay under Windows Features > Legacy Components. Allow incoming UDP traffic
on the selected port (default 2300) and configure port forwarding if needed. The list
server does not use UPnP.

The server reads `listserver.ini` beside the executable and uses the defaults below if the
file is missing. An explicit `-ini` path must exist. Command-line `-port` overrides the file.

The console displays the log. Set `log` to save a copy. QuickEdit is disabled while the
server runs because selecting text would pause logging and block the server. Press Ctrl+C
or close the window to end the session and notify clients. After a restart, the list stays
empty until dedicated servers reconnect and register automatically.

| Exit code | Meaning |
|---|---|
| 0 | Clean shutdown |
| 1 | Startup failed. Check DirectPlay, port availability and the local bind address. |
| 2 | Invalid arguments, missing `-ini` file or a path longer than 259 characters |

## Client and server configuration

Both programs read the list server's address from `freelancer.ini`, section `[ListServer]`:

```
[ListServer]
hostname = listserver.example.org
port = 2300
```

Edit `freelancer.ini` beside each executable and enable **Internet accessible** in FLServer.
Use a hostname or IPv4 address. The repository's `bin\freelancer.ini` points to the community
list server.

The list displays the source IP of each registration. A server behind NAT normally appears
under its public IP. If the two servers communicate over a LAN or loopback, Internet players
instead see an unreachable local address, such as `127.0.0.1`. Use the list server's public
address for `hostname` in that case.

## Settings

The server clamps out-of-range numbers in `listserver.ini` to the nearest limit and ignores
nonnumeric values for numeric settings. It logs both cases.

| Section | Key | Default | Range | Meaning |
|---|---|---|---|---|
| `[Server]` | `port` | 2300 | 1..65535 | UDP port of the DirectPlay session |
| `[Server]` | `bind` | empty | | a dotted IPv4 address to listen on; empty: every IPv4 adapter and `127.0.0.1` |
| `[Server]` | `log` | empty | | log file, appended to; relative to the program's folder; empty: console only |
| `[Server]` | `max_log_megabytes` | 64 | 1..4096 | size at which the log file is renamed to `<log>.old` (an earlier `.old` is replaced) and a new file is started |
| `[Server]` | `signed_session` | 1 | 0..1 | 1: DirectPlay's fast-signed session; 0: an unsigned session (see [Session](#session)) |
| `[Limits]` | `max_connections` | 1000 | 1..100000 | maximum simultaneous connections |
| `[Limits]` | `max_connections_per_address` | 16 | 1..100000 | maximum simultaneous connections from one IP address |
| `[Limits]` | `max_entries` | 1000 | 1..100000 | registered servers in total, listed or not; also the most server identities held without an entry |
| `[Limits]` | `max_entries_per_address` | 10 | 1..100000 | registered servers from one IP address; also the most server identities one address holds without an entry |
| `[Limits]` | `identity_hold_seconds` | 900 | 0..86400 | seconds to reserve an identity after its last registration disappears. Set to 0 to disable [identity reservations](#server-identities). |
| `[Limits]` | `handshake_seconds` | 20 | 2..600 | time from the connect to the end of the key exchange |
| `[Limits]` | `idle_seconds` | 120 | 5..86400 | time without a message after which a connection without an entry is closed |
| `[Limits]` | `max_message_bytes` | 8192 | 4096..65000 | size of a received message, its terminating NUL included |
| `[Limits]` | `window_seconds` | 10 | 1..3600 | the period of the two rates below |
| `[Limits]` | `max_messages_per_window` | 100 | 5..1000000 | messages one connection may send per period |
| `[Limits]` | `max_pages_per_window` | 60 | 1..1000000 | page requests of one connection per period that are answered with rows |
| `[Limits]` | `max_properties` | 16 | 6..62 | properties of one entry |
| `[Limits]` | `max_property_chars` | 127 | 16..127 | UTF-16 characters of one property value |
| `[Limits]` | `max_send_queue_bytes` | 65536 | 16384..16777216 | bytes waiting to be sent to one connection |
| `[Limits]` | `max_queued_bytes` | 16777216 | 65536..268435456 | received bytes waiting for the server's main thread, all connections together |
| `[Pages]` | `max_rows_per_page` | 40 | 1..500 | rows of one page |
| `[Pages]` | `max_page_bytes` | 16000 | 8192..60000 | bytes of one page |

**Default listserver.ini**

```
[Server]
port = 2300
bind =
log =
max_log_megabytes = 64
signed_session = 1

[Limits]
max_connections = 1000
max_connections_per_address = 16
max_entries = 1000
max_entries_per_address = 10
identity_hold_seconds = 900
handshake_seconds = 20
idle_seconds = 120
max_message_bytes = 8192
window_seconds = 10
max_messages_per_window = 100
max_pages_per_window = 60
max_properties = 16
max_property_chars = 127
max_send_queue_bytes = 65536
max_queued_bytes = 16777216

[Pages]
max_rows_per_page = 40
max_page_bytes = 16000
```

`max_connections_per_address` must be above the number of game programs that share one public address and use the list at the same time (players behind one router).

## Session

The server hosts a DirectPlay 8 client/server session with Freelancer's application GUID, no password, no DPNSVR registration (`DPNSESSION_NODPNSVR`) and no NAT traversal. It does not answer DirectPlay's enumeration queries (`DPNSESSION_NOENUMS`): the library never enumerates the list server, and each answer would be larger than the query, sent to whatever source address the query names.

With `signed_session = 1` the session is fast-signed (`DPNSESSION_FAST_SIGNED`): DirectPlay answers a connect frame once, with a signed answer, and keeps no state for the sender until the sender returns that signature; every frame of an established link carries a value of that link, so frames with a forged source address are not taken. A peer needs DirectPlay of DirectX 9 or later for this. The DirectPlay of current Windows is such a version, and both the original and the rebuilt `gundll.dll` connect with it. An operator whose clients cannot connect sets `signed_session = 0`: the session is then unsigned, DirectPlay repeats its answer to a connect frame twice at most and keeps state for each source of such a frame until it gives up, and a link can be completed by a sender that never receives the answers.

## Limits and overflow behaviour

Freelancer retries immediately after a failed handshake response. To avoid a rapid retry
loop, the list server leaves invalid handshakes unanswered until the deadline. Rate and size
limits can close a connection earlier, as shown below.

| Limit | Checked | Effect |
|---|---|---|
| `max_connections`, `max_connections_per_address` | when DirectPlay reports the connect | the connect is refused; the library reports `E_ACCESSDENIED` (status 4) and the game connects again |
| `max_message_bytes` | by DirectPlay, as the message arrives | DirectPlay discards the message without assembling it; the connection stays |
| `max_messages_per_window` | per message | the connection is closed |
| a message that is not one NUL-terminated UTF-8 text of one element, or does not follow the reader's rules (below) | per message | the message is counted and not answered |
| unsupported message type | per message | counted, not answered |
| `Connect`, `ConInfo`, `HostData`, `Page` in the wrong state | per message | counted, not answered |
| a key exchange that does not give the key name `CD-KEY` | at `ConInfo` | no answer; the connection is closed at the handshake deadline |
| `handshake_seconds` | once a second | the connection is closed |
| `idle_seconds` | once a second | a connection without an entry is closed |
| `max_entries`, `max_entries_per_address` | at a new entry | the `HostData` is refused (`HostDataRes` with HR `0x80070005`) |
| `max_properties`, `max_property_chars`, a property twice in one item, a `GameOpts` that is not printable ASCII | at `HostData` | the `HostData` is refused as a whole (HR `0x80070057`); the entry stays as it was |
| an entry whose server identity another address holds | at a new entry or an identity change | the entry is kept and answered as any other and not listed (see "Server identities") |
| `max_pages_per_window` | at `Page` | the page is answered without rows, which ends the client's pass |
| `max_send_queue_bytes` | before a page is sent | the connection is closed |
| `max_queued_bytes` | when DirectPlay hands over a message | the message is dropped and the connection closed |

The dedicated server ignores the `HR` result in `HostDataRes`, so it gives no visible indication when registration fails.

The reader of received messages accepts the subset of XML the library writes: one root element at the first byte, double-quoted values with the four entities `&quot;` `&amp;` `&lt;` `&gt;`, empty-element tags, end tags that repeat the start tag's name exactly, whitespace between attributes, around `=`, between child elements and after the root. It refuses everything else, among it comments, declarations, numeric character references, single quotes, a raw `<` in a value, text inside an element, more than four levels of elements, more than 64 elements and more than 63 attributes on one element. It does not recurse.

## List server logging

The server timestamps entries in local time. It logs up to 20 connection, registration or
refusal events per second and reports the number omitted as `N event lines left out`.
Each event line is limited to 400 bytes. Startup, shutdown and error messages are exempt
from the rate limit.

When the log reaches `max_log_megabytes`, the server replaces `<log>.old` with the current
log and starts a new file. The following entries appear during a session.

- start: the settings, the addresses and port DirectPlay listens on;
- `connection N from <address> accepted`; `connection N closed: <reason> (after S s, ... messages ignored)` with the counts of messages of an unknown type, malformed messages and messages out of order;
- `connection N: key exchange failed (<step>); not served`;
- `entry E registered by connection N (<address>): name "...", GameOpts "..."`, the values in double quotes with `"` and `\` written as `\"` and `\\`; `entry E changed by connection N (P properties)`; `entry E removed: <reason>`;
- `entry E of connection N not listed: its server identity is held by <address>`; `server identity "<signature>":<id> passed from <address> to <address>; entry E listed`;
- `connection N: HostData refused: <reason>` and `connection N: limit max_pages_per_window ...`: one such line per connection and rate period in total;
- `connect from <address> refused: limit <name>`, at most one line a second, with the number of refusals not logged since;
- on stopping, the totals of the run.

The log uses the same character substitutions as the server list.

## Protocol implementation

- **Addresses.** The server listens on IPv4 adapters because the game expects dotted IPv4 addresses. Each row uses the registering connection's address as reported by DirectPlay.
- **Key generation.** At startup the server creates a 1024-bit RSA key pair in memory with "Microsoft Base Cryptographic Provider v1.0" and `CRYPT_VERIFYCONTEXT`. The provider imports the client's `SIMPLEBLOB` without a named key container. Each `ConnectRes` includes four fresh bytes from `CryptGenRandom` in `Random`.
- **Key exchange.** The server unwraps the session key from `ConInfo`'s `Random` and decrypts `CdKey`. The expected text is `CD-KEY` followed by NUL. The check confirms the key exchange but does not authenticate the connection. It ignores `AppGuid`, `Locale`, `ProtoVer` and the server's own `Random`.
- **Replies.** `ConInfoRes` sets `Time="0"`. Each response echoes the request's `Cx` in lower-case hexadecimal with a `0x` prefix.
- **Registration.** Item 0 of `HostData` represents the server. `New` sets its properties, `Mod` updates them and `Del` removes the entry. An empty value removes a property. The list server ignores player items and updates for missing entries. It stores all properties within the configured limits and displays four in each row.
- **Lifetime.** Entries remain until DirectPlay closes the connection. A reconnect creates a separate entry because public signatures and IDs cannot establish ownership. [Server identities](#server-identities) explains which entry appears while both connections exist.
- **Text.** Messages must be valid UTF-8. Each property can contain up to `max_property_chars` UTF-16 characters, with a library limit of 127. The server replaces control characters (U+0000..U+001F, U+007F..U+009F), line and paragraph separators (U+2028, U+2029) and bidirectional controls (U+061C, U+200E, U+200F, U+202A..U+202E, U+2066..U+2069) with spaces. `GameOpts` requires printable ASCII because the client converts it using the C locale. Outgoing values use the protocol's four escape entities.
- **Rows.** Each row has six attributes, including empty values for missing properties. Column 0 gives the entry number. The client reads columns 1 to 5 in this order, as in `<Row A="E" A="GName" A="GameDesc" A="GameV" A="GameOpts" A="address" />`.
- **Pages.** Entries appear in registration order, oldest first, subject to
  [identity reservations](#server-identities). Each page respects `max_rows_per_page` and
  `max_page_bytes`. Page 0 starts a pass. Request the next consecutive page to continue
  after the last row. Other page numbers return no rows.
  - Each continuously listed entry appears exactly once. Removed or hidden entries disappear
    from subsequent pages. Newly visible entries appear if their position is still ahead of
    the current row. New registrations go to the end.
  - `Cnt` gives the current row count, `Vid` echoes the request, `VIdx` counts rows already
    sent and `VTotal` counts all listed entries. The server ignores `Num` and `Str`.
- **Transport.** The server sends messages without transport or clock records.

## Server identities

The game identifies a server by its signature and numeric ID in `GameOpts`. The signature
lies between the fifth and sixth colon. The client parses the ID after the sixth with `atoi`.
If multiple rows share that identity, the client keeps the first row's address and ports.
Direct queries refresh the name, description and player count.

The list server reserves each identity for the first IPv4 address that registers it.

- Registrations from that address appear in order, oldest first. Registrations from other
  addresses receive normal responses but stay hidden.
- When the last registration from the original address disappears, the reservation lasts
  another `identity_hold_seconds`. Reconnecting from that address restores the listing.
- On expiry, the oldest remaining registration determines the new address. If none remain,
  the reservation ends. Changing identity via `Mod` releases the old identity and registers
  the new one.
- Entries without a usable identity (fewer than six colons or ID -1) always appear.
  Set `identity_hold_seconds = 0` to list all registrations.

Reservations exist only in memory. The server counts reservations without active entries
against `max_entries_per_address` and `max_entries`. At either limit, the next identity
transfers immediately. Existing reservations remain intact.

**Changing a server's address.** A server that changes IP stays hidden until its old connection
ends and the reservation expires. An abrupt disconnect can add a DirectPlay timeout.
Shorter reservations reduce that delay for servers with dynamic addresses.

**Identity limits.** The protocol cannot verify ownership. The first registration after a
restart or an expired reservation can claim the identity.

## List server limitations

- The other message types of the library (accounts, friends, chat rooms, news, `ViewList`, `HdrRow`, `RowPg`) are counted and not answered. The game sends none of them.
- No authentication of dedicated servers: anyone can register any name, description and server signature.
- No persistence, no IPv6, no NAT traversal, no administration interface.
- The per-address limit controls simultaneous connections only. It does not limit new connection attempts per second.
