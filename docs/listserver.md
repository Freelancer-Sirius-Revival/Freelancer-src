# Freelancer list server

This page documents `listserver.exe`, the decomp's optional list server, for its operators and
for contributors. Dedicated servers register with it so players can find them in the Internet
server browser. It works with the original `gundll.dll` and the rebuilt one. The
[list server protocol](re/list_server_protocol.md#choices-of-listserverexe) documents the
messages and how this server answers them.

It is a console program. The solution builds it into `bin\`, and the release archive has it in `EXE`.

## Running the list server

```
listserver.exe [-port <udp port>] [-ini <settings file>]
```

Enable DirectPlay under Windows Features > Legacy Components. Allow incoming UDP traffic
on the selected port (default 2300) and configure port forwarding if needed. The list
server does not use UPnP.

The server reads `listserver.ini` beside the executable, if it exists. An explicit `-ini` path
must exist. Command-line `-port` overrides the file.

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

The client and the dedicated server read the list server's address from `freelancer.ini`,
section `[ListServer]`:

```
[ListServer]
hostname = listserver.example.org
port = 2300
```

Edit `freelancer.ini` beside each executable and enable **Internet accessible** in FLServer.
Use a hostname or IPv4 address. The repository's `bin\freelancer.ini` names the community
list server, `gun.fllistserver.com`.

The list displays the source IP of each registration. A server behind NAT normally appears
under its public IP. If a dedicated server reaches the list server over a LAN or loopback,
Internet players instead see an unreachable local address, such as `127.0.0.1`. Use the list
server's public address for `hostname` in that case.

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

A key that is missing in the file takes its default, so the file needs only the keys you change:

```
[Server]
port = 2300
log = listserver.log

[Limits]
max_connections_per_address = 32
```

`max_connections_per_address` must be above the number of game programs that share one public address and use the list at the same time (players behind one router).

## Session

The list server hosts a DirectPlay 8 session with Freelancer's application GUID and no
password. It skips DPNSVR registration (`DPNSESSION_NODPNSVR`) and disables enumeration
replies (`DPNSESSION_NOENUMS`). The game connects directly to the configured address.

By default, `signed_session = 1` enables [DirectPlay fast signing](security.md#directplay-signing)
(`DPNSESSION_FAST_SIGNED`). This requires DirectPlay from DirectX 9 or later and works with
both versions of `gundll.dll`. With `signed_session = 0`, DirectPlay keeps state for each
connection attempt and can retry the reply twice. Signing verifies the return address.
It does not authenticate a server's name or identity.

## Limits and overflow behaviour

Because Freelancer retries immediately after a failed handshake response, the list server
leaves an invalid handshake unanswered until the handshake deadline. Rate and size limits can
close a connection earlier:

| Limit | Checked | Effect |
|---|---|---|
| `max_connections`, `max_connections_per_address` | when DirectPlay reports the connect | the connect is refused; the library reports `E_ACCESSDENIED` (status 4) and the game connects again |
| `max_message_bytes` | by DirectPlay, as the message arrives | DirectPlay discards the message without assembling it; the connection stays |
| `max_messages_per_window` | per message | the connection is closed |
| a message that is not one NUL-terminated UTF-8 text of one element in the format below | per message | counted, not answered |
| unsupported message type | per message | counted, not answered |
| `Connect`, `ConInfo`, `HostData`, `Page` in the wrong state | per message | counted, not answered |
| a key exchange that does not give the key name `CD-KEY` | at `ConInfo` | no answer; the connection is closed at the handshake deadline |
| `handshake_seconds` | once a second | the connection is closed |
| `idle_seconds` | once a second | a connection without an entry is closed |
| `max_entries`, `max_entries_per_address` | at a new entry | the `HostData` is refused (`HostDataRes` with HR `0x80070005`) |
| `max_properties`, `max_property_chars`, a property twice in one item, a `GameOpts` that is not printable ASCII | at `HostData` | the `HostData` is refused as a whole (HR `0x80070057`); the entry stays as it was |
| an entry whose server identity another address holds | at a new entry or an identity change | the entry is kept and answered as any other and not listed (see [Server identities](#server-identities)) |
| `max_pages_per_window` | at `Page` | the page is answered without rows, which ends the client's pass |
| `max_send_queue_bytes` | before a page is sent | the connection is closed |
| `max_queued_bytes` | when DirectPlay hands over a message | the message is dropped and the connection closed |

The dedicated server ignores the `HR` result in `HostDataRes`, so it shows no sign of a failed registration.

The server accepts only the [text format](re/list_server_protocol.md#text-format) that the library writes. It also refuses text inside an element, a raw `<` in a value, more than four levels of elements, more than 64 elements and more than 63 attributes on one element.

## List server logging

The server timestamps entries in local time. It logs up to 20 connection, registration or
refusal events per second and reports the number omitted as `N event lines left out`.
Each event line is limited to 400 bytes. Startup, shutdown and error messages are exempt
from the rate limit.

When the log reaches `max_log_megabytes`, the server replaces `<log>.old` with the current
log and starts a new file. The log contains these entries:

- start: the settings, the addresses and port DirectPlay listens on;
- `connection N from <address> accepted`; `connection N closed: <reason> (after S s, ... messages ignored)` with the counts of messages of an unknown type, malformed messages and messages out of order;
- `connection N: key exchange failed (<step>); not served`;
- `entry E registered by connection N (<address>): name "...", GameOpts "..."`, the values in double quotes with `"` and `\` written as `\"` and `\\`; `entry E changed by connection N (P properties)`; `entry E removed: <reason>`;
- `entry E of connection N not listed: its server identity is held by <address>`; `server identity "<signature>":<id> passed from <address> to <address>; entry E listed`;
- `connection N: HostData refused: <reason>` and `connection N: limit max_pages_per_window ...`: one such line per connection and rate period in total;
- `connect from <address> refused: limit <name>`, at most one line a second, with the number of refusals not logged since;
- on stopping, the totals of the run.

In the log and in the server list, control characters, line and paragraph separators and
characters that change the text direction are replaced with spaces.

## Server identities

The game identifies a server by its signature and numeric ID in `GameOpts`. The signature is
between the fifth and sixth colon. The client parses the ID after the sixth with `atoi`.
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

## List server limitations

- Server registrations last only for the current session. After a restart or an expired
  reservation, the first registration can claim the identity.
- The service supports IPv4 only and has no NAT traversal or administration interface.
- The per-address limit controls simultaneous connections only. It does not limit new connection attempts per second.
