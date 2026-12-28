---
title: Multiplayer connection lifecycle on the server
summary: How the dedicated server accepts a DirectPlay connection, assigns the client ID, handles login and character selection, ends the connection by quit, link loss, timeout, kick or ban, saves the character and frees the client ID for the next connection.
cover: media/server-connection-lifecycle/cover.svg
schematic: media/server-connection-lifecycle/schematic.svg
tags: [Multiplayer, Architecture]
audience:
  - contributors
  - modders
symbols:
  - CDPServer::HandleDPServerMsg
  - CDPServer::DispatchMsgs
  - CDPClientProxy
  - ConnectionTable
  - CRemoteClientProxy::OnConnect
  - CRemoteClientProxy::OnReceive
  - CRemoteClientProxy::OnDisconnect
  - CClientImpl::DisconnectClient
  - CClientImpl::PushToClient
  - CDAPCharacterInfo::Encode
  - Server::IServerImpl::Login
  - Server::IServerImpl::CharacterSelect
  - Server::IServerImpl::DisConnect
  - PlayerDB::Login
  - PlayerDB::Logout
  - PlayerData::LoginAccount
  - PlayerDB::LockAccountAccess
depends_on: [startup-and-module-wiring]
pipeline_test: false
---

## Scope

This guide documents one multiplayer connection on `FLServer.exe`, from the DirectPlay connect to the release of its client ID: the connect, the login and character selection exchange, entering the game, the disconnect and the reuse of the client ID. It names the module that handles each step, the state each module keeps per connection, and the limits, timeouts and settings that apply.

| Part | Code | Decomp difference |
|---|---|---|
| DirectPlay host, connect indication, player creation and removal | [[CDPServer::HandleDPServerMsg]], [[CDPServer::DispatchMsgs]], [[CDPClientProxy]] in `DALib.dll` | Limits on connections that have not logged in ([[ConnectionTable]], `[Connections]`) |
| Client ID, packet decoding, disconnect | [[CRemoteClientProxy::OnConnect]], [[CRemoteClientProxy::OnReceive]], [[CClientImpl::DisconnectClient]] in `RemoteClient.dll` | Only `LOGIN` before an accepted login. [GA-202](../retail_bugs_fixed.md#ga-202): one report per disconnect, client ID free after the proxy is deleted |
| Login, character list and selection | [[Server::IServerImpl::Login]], [[PlayerDB::Login]], [[PlayerData::LoginAccount]], [[Server::IServerImpl::CharacterSelect]] in `Server.dll` | [GA-203](../retail_bugs_fixed.md#ga-203): a bounded number of attempts to create `accounts.cfg`. [GA-244](../retail_bugs_fixed.md#ga-244): no crash when the server sends a long character list. [GA-233](../retail_bugs_fixed.md#ga-233): characters with more than 255 items arrive complete. [GA-076](../retail_bugs_fixed.md#ga-076), [GA-223](../retail_bugs_fixed.md#ga-223): copied account folders |
| Logout and save | [[Server::IServerImpl::DisConnect]], [[PlayerDB::Logout]], [[PlayerData::AutoSave]] | [GA-212](../retail_bugs_fixed.md#ga-212): the save replaces the old file in one step. [GA-219](../retail_bugs_fixed.md#ga-219): reputation IDs are given back. [GA-235](../retail_bugs_fixed.md#ga-235): saves when Windows ends the session |
| Kick, ban and account deletion | [[CEditAccountDlg::OnKickAccount]], [[PlayerDB::LockAccountAccess]], [[PlayerDB::BanAccount]] in `FLServer.exe` and `Server.dll` | none |

The connection limits and the packet checks are server-side only and change no packet. [Program modules and transports](#/guide/startup-and-module-wiring?section=local-and-network-transports) documents how `IServer` and `IClient` calls pass through `RemoteClient.dll`, [Multiplayer authority](#/guide/netcode-authority) the checks on client reports after the login, and [Server security](../security.md) the hardening rules this guide links to. In single player, `rpclocal.dll` passes `Connect` and `DisConnect` to `Server.dll` directly: there is no DirectPlay session, no client ID assignment, no connection limit and no packet decoding.

## Modules and state per connection

Four modules keep state for one connection. The client ID that `RemoteClient.dll` assigns is the session ID of every `IServer` and `IClient` call and the slot number in [[PlayerDB]]. It is not the DirectPlay player ID.

| Module | State | Created | Freed |
|---|---|---|---|
| DirectPlay (`dpnet.dll`) | The player and its DirectPlay player ID | when the connect completes | when the player is destroyed |
| `DALib.dll` | A [[CDPClientProxy]]: DirectPlay player ID, send queue, link saturation. An entry in [[ConnectionTable]]: address, connect and creation time, logged-in flag | at the connect indication ([[CDPServer::HandleDPServerMsg]]) | when [[CDPServer::DispatchMsgs]] processes the destroyed player or the aborted connect |
| `RemoteClient.dll` | The proxy's client ID, `m_LoginAccepted`, `m_Refused`, `m_DisconnectReported`. Slot `clientID - 1` of the 128 proxy pointers in [[CClientImpl]] and the client count | when the player is created ([[CRemoteClientProxy::OnConnect]]) | in the proxy's destructor |
| `Server.dll` | The [[PlayerData]] slot `g_Players[clientID]`, occupied while its `ClientID` is not 0 ([[PlayerDB::IsValid]]). The account's [[CAccount]] records the client ID of the logged-in connection. | at the login ([[PlayerData::LoginAccount]]) | at the logout ([[PlayerData::Teardown]]) |

DirectPlay calls [[CDPServer::HandleDPServerMsg]] on its own threads. The handler queues the creation, destruction and received data of each player. The server thread processes the queue once per tick: [[ServerThreadProc]] calls `IServer::Update`, which calls [[CClientImpl::Update]] and [[CDPServer::DispatchMsgs]]. Every step of this guide except the connect indication therefore runs on the server thread, in the order the messages arrived.

```mermaid
sequenceDiagram
  participant C as Game client
  participant D as DALib CDPServer
  participant R as RemoteClient
  participant S as Server.dll
  C->>D: DirectPlay connect (session password)
  D->>D: connect indication: proxy, connection limits
  D->>R: player created: lowest free client ID
  R->>C: CONNECTRESPONSE (client ID)
  R->>S: OnConnect: message of the day
  C->>S: LOGIN
  S->>C: LOGINRESPONSE (status)
  C->>S: REQUESTCHARINFO
  S->>C: CHARACTERINFO
  C->>S: SELECTCHARACTER
  S->>C: player list, reputation, CHARSELECTVERIFIED
  C->>S: ENTERBASE or launch request
  C->>D: close (quit, menu)
  D->>R: player destroyed
  R->>S: DisConnect: save, slot cleared
  D->>D: proxy deleted: client ID free
  %% anchor C -> CLoginMgr::Connect
  %% anchor D -> CDPServer::DispatchMsgs
  %% anchor R -> CRemoteClientProxy::OnConnect
  %% anchor S -> Server::IServerImpl::Login
```

## Connect and client ID

### Connect indication

DirectPlay checks the session password and the player count itself and refuses the connect with `DPNERR_INVALIDPASSWORD` or `DPNERR_SESSIONFULL`. The client shows "wrong password" or "server full" for these two errors and "connect failed" for any other.

- **Player count.** [[CDPServer::SetMaxPlayers]] sets the session's limit to the server's player count plus 1, because the server's own DirectPlay player counts as one.
- **Password.** [[CDPServer::SetPassword]] sets the session password. An empty password clears it. `Server.dll` does not read the password field of the login.

For a connect that DirectPlay admits, [[CDPServer::HandleDPServerMsg]] creates a proxy (`DPN_MSGID_INDICATE_CONNECT`) and passes it with the remote address to the connection limits. When a limit refuses the connect, the handler deletes the proxy and returns `E_FAIL`, so DirectPlay creates no player and `RemoteClient.dll` and `Server.dll` do not see the attempt. [Pending connections and login timeouts](../security.md#pending-connections-and-login-timeouts) lists the rules and keys, and [Shared addresses](../security.md#shared-addresses) how an address is counted.

:::excerpt CDPServer::HandleDPServerMsg
from: case DPN_MSGID_INDICATE_CONNECT
to: LeaveCriticalSection\(&s_ClientProxiesCs\);
caption: The connect indication creates the proxy and passes it to the connection limits before DirectPlay creates a player.
:::

### Player creation and client ID

When DirectPlay has created the player, [[CDPServer::DispatchMsgs]] calls the proxy's `OnConnect` and then starts its login time. [[CRemoteClientProxy::OnConnect]]:

1. takes the lowest free slot of the 128 and uses its number as the client ID,
2. raises the client count,
3. sends `CONNECTRESPONSE` with the client ID,
4. calls [[Server::IServerImpl::OnConnect]], which sends the message of the day (`motd.dat`, [server configuration](../ini/server.md#other-startup-configuration-that-is-not-ini)).

The client waits for `CONNECTRESPONSE` and stores the client ID ([[CLoginMgr::OnConnectResponse]]). `Server.dll` keeps nothing for the connection until the login.

:::excerpt CRemoteClientProxy::OnConnect
caption: The lowest free slot gives the client ID. CONNECTRESPONSE is sent before the call of Server.dll's OnConnect.
:::

## Packets before the login

[[CRemoteClientProxy::OnReceive]] decodes each received block into packets and passes them to [[HandleClientPacket]]. Until `Server.dll` has accepted the login, it accepts only `FLPACKET_CLIENT_LOGIN` and disconnects a client that sends anything else. A stock client sends nothing but `LOGIN` before the login response. The original decodes and dispatches every packet type from the first message ([packet checks](../network_hardening.md#server-receive-loop-and-client-connections)).

:::excerpt CRemoteClientProxy::OnReceive
from: if \(channel == PACKET_CHANNEL_SERVER \|\|
to: Refuse\(\);
caption: Before the login is accepted, only LOGIN passes.
:::

A connection that has not logged in counts as pending for the connection limits. The login time (`[Connections] login_seconds`, default 15 s) starts when the player is created, after `CONNECTRESPONSE` is queued. When it expires, [[CDPServer::DispatchMsgs]] closes the connection through [[CDPClientProxy::Disconnect]], so the disconnect follows the path in [Disconnect in RemoteClient](#/guide/server-connection-lifecycle?section=disconnect-in-remoteclient). In the original a connection that never logs in keeps its DirectPlay player and its client ID until the client closes it or the link is lost.

## Login

The client logs in when the server list closes ([[CLoginMgr::Login]]). In multiplayer it sends the account name, an empty password and the create flag 1. The account name is derived from the player's account key in the registry and the server's signature, so each server receives a different name for the same player. `HandleClientPacket` copies at most 39 characters of the name.

[[Server::IServerImpl::Login]] ignores a second `LOGIN` on a connection whose slot already has a client ID. Otherwise it passes the login to [[PlayerDB::Login]] and sends the status in `LOGINRESPONSE`:

:::excerpt Server::IServerImpl::Login
caption: Login: the duplicate test, the account checks, the controller event and the response.
:::

### Account folder

The accounts of a multiplayer server are folders in `Accts\MultiPlayer` of the server's user data folder (`My Games\Freelancer`). [[PlayerDB::LoadUserData]] names an account's folder `<length>-<CRC>` from the length and the account CRC of the account name ([[Server_AccountDirName]]). At start, [[PlayerDB::Init]] reads the server's ID and signature from `accounts.cfg` in the same folder and creates the file when it is missing.

- A missing folder is created when the login contains the create flag and the server allows new players (FLServer's "Allow new players"). Otherwise the status is `LOGIN_NO_ACCOUNT`.
- The `name` file in the folder holds the account name. A name that does not match gives `LOGIN_NO_ACCOUNT`.
- A `banned` file marks the account as banned and an `admin` file gives it admin rights. [[CAccount::InitFromFolder]] reads both when [[PlayerDB::Init]] indexes the folders at server start. Admin rights allow universe chat and, on a decomp server, the `/teleport` command ([Nav map teleport](#/guide/dormant-features?section=nav-map-teleport-nav-map-teleport)).
- Each `.fl` file in the folder is one character ([Saved games and character files](#/guide/saves-and-character-files)). [[PlayerDB::Init]] needs the names of all characters. [[CharacterNameIndex]] keeps them in `character_names.txt` beside the account folders, with the size and the time of each file, so only files that are new or have changed are opened (`[Accounts] character_name_index`, on by default).

> **Original bugs, fixed in the decomp:** [GA-203](../retail_bugs_fixed.md#ga-203), [GA-076](../retail_bugs_fixed.md#ga-076), [GA-223](../retail_bugs_fixed.md#ga-223)
>
> Three bugs concern the files in this folder:
>
> - **GA-203.** The server hangs at its start when `accounts.cfg` cannot be created, or is damaged and cannot be deleted. The decomp gives up after four attempts and runs without a verified server account.
> - **GA-076.** When two folders have the same account name, the characters of the first one are missing in the accounts list and do not count for the character limit. The ban and the admin rights are those of the folder read last, so a ban can get lost. In the decomp the account has the characters of both folders, and the ban and admin rights of the folder that the login uses.
> - **GA-223.** The server crashes when a player logs in whose account folder was copied into `Accts\MultiPlayer` while the server runs. The decomp reads the folder at the login.

[[PlayerData::LoginAccount]] refuses a locked or banned account. Otherwise it stores the client ID in the slot and in the account, which marks the slot as occupied, and loads the account's characters. On an accepted login `Server.dll` resets the session's anticheat state, sends `PLAYER_LOGIN` to the controllers and counts the login. `RemoteClient.dll` notes the accepted status as it sends the response ([[CClientImpl::SendServerLoginResponse]]): from then on the connection accepts every client packet type and no longer counts as pending.

| Status | Value | Server condition | Client message |
|---|---:|---|---|
| `LOGIN_BANNED` | 0 | the account has a `banned` file | account banned |
| `LOGIN_ALREADY_LOGGED_IN` | 1 | a logged-in slot has the same account name | account in use |
| `LOGIN_NO_ACCOUNT` | 2 | no folder and no permission to create one, or the `name` file does not match | account not valid |
| `LOGIN_ACCEPTED` | 3 | the account is loaded | - |
| `LOGIN_NO_CHARACTER` | 6 | the account folder is not accessible | account not valid |
| `LOGIN_ACCOUNT_LOCKED` | 7 | the account is locked by an operator action in progress | account locked by the administrator |

> **Original bug, fixed in the decomp:** [CB-X3](../retail_bugs_fixed.md#cb-x3)
>
> When the player cancels the wait for the answer, or no answer comes, the client says that the account is not valid. In the decomp a cancelled login shows no message and a missing answer the message for a failed connection.

After a refused login the client shows the message and closes the connection ([[LoginToServer]]).

## Character list, selection and entering the game

After the login the client requests the character list. [[Server::IServerImpl::CharacterInfoReq]] sends `CHARACTERINFO` with the account's characters. Creating and deleting a character send the list again. An account holds at most `[Accounts] max_characters` characters (default 5, [reference](../ini/decomp_extended.md#accounts)), and a creation beyond the limit adds none.

> **Original bug, fixed in the decomp:** [GA-233](../retail_bugs_fixed.md#ga-233)
>
> `CHARACTERINFO` counts the items of a character in one byte, so a character with more than 255 items arrives damaged at the client: items are missing, and the client can crash. The decomp sends at most 255 items per character in the list, and the complete equipment when the character enters its base or space.

[[Server::IServerImpl::CharacterSelect]] loads the selected character:

1. [[PlayerData::SelectCharacter]] finds the character in the account. When the session had already selected a character, it first takes the player out of the system and the base and ends a trade. It sends the selecting player the other players' names, groups, ranks and systems and sends every player with a selected character the new name (`PLAYERLIST` messages).
2. [[PlayerData::LoadSelectedCharacter]] reads the save file and sends the visited objects, weapon groups, mission log and interface state, then passes the file to the controllers (`PLAYER_LOAD`).
3. `CharacterSelect` resets the session's anticheat state, sends the reputation to every player, sends `SYSTEM_ENTER` to the controllers and `CHARSELECTVERIFIED` with the server time to the client.

The client waits for `CHARSELECTVERIFIED` and enters the game: a character saved at a base sends `ENTERBASE` ([[Server::IServerImpl::BaseEnter]]), and a character saved in space requests its ship and launches ([launch and position updates](#/guide/netcode-ship-updates?section=launch-trade-lanes-docking-jumps-and-death)). In multiplayer the server accepts `ENTERBASE` only after a character is selected ([checks in Server.dll](../network_hardening.md#serverdll-and-contentdll)).

The client waits up to 60 s for each answer: 5 s without a dialog, then with a cancellable dialog ([[WaitForServerResponse]]). After a failed selection it returns to the server list.

### GA-244: an account with many items crashes the server

[[CClientImpl::PushToClient]] encodes every packet into a buffer of 10,240 bytes on the stack. A packet that does not fit is encoded again into a heap buffer of `[Network] max_server_packet_size` bytes (default 102,400), and a packet that does not fit there either is dropped. `CHARACTERINFO` contains the equipment and cargo of every character, so an account with a few hundred items in total needs the second buffer.

:::excerpt CClientImpl::PushToClient
from: unsigned char stackBuffer
to: proxy->Send\(largeBuffer
caption: The first attempt uses the stack buffer, the second a larger heap buffer.
:::

> **Original bug, fixed in the decomp:** [GA-244](../retail_bugs_fixed.md#ga-244)
>
> `CDAPCharacterInfo::Encode` checks the free space before each field and stops at the first one that does not fit. For the name and the description of a character it copies the text before it stops. When byte 10,240 of the packet is inside one of these texts, the copy overwrites the stack behind the buffer, including the return address.
>
> The server crashes when the player logs in or returns to the character selection, each time until the items of the account change. The exact length of the list decides: an account with 139, 141, 141 and 60 items on its four characters has a list of 11,845 bytes, with byte 10,240 in the name of the fourth character, and crashes the server. With one item more on the first character it does not. The texts of a character come before its items, so an account with one character cannot cause the crash.

**Fix.** [[CDAPCharacterInfo::Encode]] copies nothing after the first field that does not fit, and the second attempt sends the complete list.

## Disconnect

The client has no logout packet. Every disconnect ends with DirectPlay destroying the player, after one side closes the connection or DirectPlay detects a lost link.

| Cause | Where it starts | First step |
|---|---|---|
| The player quits or returns to the main menu | [[ShutdownServerConnection]] on the client | `IServer::Shutdown` deletes the DirectPlay client, which closes with `DPNCLOSE_IMMEDIATE` ([CB-190](../retail_bugs_fixed.md#cb-190)) |
| The link is lost | DirectPlay | DirectPlay destroys the player when the other side stops answering |
| No login within `login_seconds`, or room for a new pending connection at `max_pending` | [[CDPServer::DispatchMsgs]] | [[CDPClientProxy::Disconnect]] |
| A packet type the client must not send, a packet that does not decode, or more messages than `max_messages_per_second` | [[CRemoteClientProxy::OnReceive]] | the proxy's `Refuse`, which calls `Disconnect` and drops further data |
| Kick, ban, character or account deletion in FLServer or by an [FLHook](../../plugins/flhook/README.md) command | [[PlayerDB::LockAccountAccess]], [[PlayerDB::DeleteAccount]] | [[CClientImpl::DisconnectClient]] |
| A base or room exit that does not match the player's base, a failed original cheat check at a save | [[PlayerData::SendClientNullPacket]], [[PlayerData::CheckForCheats]] | `PushToClient` with no packet, which calls `Disconnect` |
| A jump gate to a system that does not exist | [[Server::IServerImpl::SystemSwitchOutComplete]] | [[CClientImpl::DisconnectClient]] |

> **Original bug, fixed in the decomp:** [CB-190](../retail_bugs_fixed.md#cb-190)
>
> When the player quits from the multiplayer server list, or within about 45 s after leaving it, the process can stay and never end.

The server sets no timeout of its own for a logged-in connection. [[CDPServer::CDPServer]] sets DirectPlay's connect timeout (1,000 ms), connect retries (5) and the time without data after which DirectPlay sends a keep-alive (1,000 ms). The client's [[CDPClient::CDPClient]] sets 3,000 ms, 1 retry and 5,000 ms, and sends a one-byte ping about once a second, which the server answers with its link quality. When DirectPlay ends the client's session, the client shows "connection lost" and returns to the server list ([[HandleServerDisconnect]]).

### Disconnect in RemoteClient

A disconnect reaches `Server.dll` through one of two paths. Both end with one call of [[Server::IServerImpl::DisConnect]] and one lowered client count.

```mermaid
flowchart TD
  Close["Client closes, link lost,<br/>CDPClientProxy::Disconnect"] --> Destroy["DirectPlay destroys the player"]
  Kick["Server.dll: IClient::DisconnectClient"] --> Mark["mark reported, count - 1,<br/>Refuse: DestroyClient"]
  Mark --> DisC1["IServer::DisConnect"]
  Mark --> Destroy
  Destroy --> Queue["DispatchMsgs: player destroyed"]
  Queue --> OnDis{"OnDisconnect:<br/>already reported?"}
  OnDis -- no --> Count["DisconnectClient: count - 1,<br/>IServer::DisConnect"]
  OnDis -- yes --> Del
  Count --> Del["delete the proxy: client ID slot free"]
  %% anchor Close -> CDPClientProxy::Disconnect
  %% anchor Kick -> CClientImpl::DisconnectClient
  %% anchor Mark -> CClientImpl::DisconnectClient
  %% anchor DisC1 -> Server::IServerImpl::DisConnect
  %% anchor Queue -> CDPServer::DispatchMsgs
  %% anchor OnDis -> CRemoteClientProxy::OnDisconnect
  %% anchor Count -> CClientImpl::DisconnectClient
  %% anchor Del -> CRemoteClientProxy::~CRemoteClientProxy
```

[[CDPServer::DispatchMsgs]] processes the destroyed player: it calls the proxy's `OnDisconnect`, removes the connection from the connection limits and deletes the proxy. The proxy's destructor frees its client ID slot, so the next connect can receive the same client ID.

:::excerpt CClientImpl::DisconnectClient
caption: Each client is counted and reported to Server.dll once, and the slot stays taken until the proxy is deleted.
:::

### GA-202: a kick disconnects a client twice

> **Original bug, fixed in the decomp:** [GA-202](../retail_bugs_fixed.md#ga-202)
>
> `CClientImpl::DisconnectClient` lowers the client count, destroys the DirectPlay player, calls `DisConnect` and frees the client's slot. When DirectPlay reports the destroyed player, `OnDisconnect` runs the same function again for the proxy's client ID.
>
> Every disconnect that `Server.dll` starts (kick, ban, account deletion, cheat detector) lowers the client count twice, so the count in FLServer's status bar and bandwidth log is too low. A client that connects between the two passes receives the freed client ID and is the one the second pass logs out.

**Fix.** The proxy records that its disconnect was reported, and the second pass does nothing. The slot is freed by the proxy's destructor and only while it holds that proxy. Until then, packets addressed to the old client ID reach the old proxy ([client ID after a kick](../network_hardening.md#server-receive-loop-and-client-connections)).

### Logout in Server.dll

[[Server::IServerImpl::DisConnect]] does nothing for a client ID without a login. For a docked player it first leaves the room and the base (`LocationExit`, `BaseExit`). [[PlayerDB::Logout]] then:

1. saves the character in multiplayer ([[PlayerData::AutoSave]]),
2. takes the player out of the system and the base and ends a trade,
3. sends `PLAYER_LOGOUT` to the controllers and counts the logout,
4. removes the player from the group and, when a character was selected, from the other players' lists,
5. logs `LOG: Logout on account ...`,
6. clears the slot ([[PlayerData::Teardown]]): `ClientID` and the account's client ID become 0, so the slot is free for the next login with this client ID.

:::excerpt PlayerDB::Logout
from: if \(!SinglePlayer\(\)\)
to: slot.Teardown\(\);
caption: The save comes first, the slot is cleared last.
:::

> **Original bug, fixed in the decomp:** [GA-219](../retail_bugs_fixed.md#ga-219)
>
> Each logout or change of character uses up one of the 4096 reputation IDs, so a multiplayer server can hang after a long time. The decomp gives the IDs back. If none is free, an object gets no reputation and the server goes on.

### Save at disconnect

[[PlayerData::AutoSave]] writes only for a selected character with a system. [[PlayerData::SerializeToFile]] runs the original cheat detector first ([original cheat detector](../security.md#original-cheat-detector)), writes `temp.fl` in `Accts\MultiPlayer` and moves it over the character's file ([GA-212](../retail_bugs_fixed.md#ga-212)). [[PlayerData::WriteSaveLocation]] decides where the character starts at the next login:

| Player at the disconnect | Saved location |
|---|---|
| Docked | The base. `BaseExit` saves once, and the logout saves again with the last base. |
| In space | The position of the latest update the client sent, or the object's position when the server has none, and the orientation |
| Between base and space without a ship | The last base |

[When the server saves](#/guide/saves-and-character-files?section=when-the-server-saves) lists the other moments of a save.

> **Original bugs, fixed in the decomp:** [GA-212](../retail_bugs_fixed.md#ga-212), [GA-235](../retail_bugs_fixed.md#ga-235)
>
> A player can lose progress or the character:
>
> - **GA-212.** The server deletes the old character file before the new one is in place, so a full disk or a locked file can cost the player the character.
> - **GA-235.** When Windows shuts down, restarts or signs the user out while FLServer runs, the characters of the players who are online are not saved. The decomp saves them and closes the server.

### Kick, ban and account deletion in FLServer

The server window has no player list. The operator acts on accounts in **Edit Accounts**, which shows logged-in accounts in italics. Each action holds the server lock ([[LockServer]]), so it runs between two server ticks.

| Action | Code | Effect on a logged-in player |
|---|---|---|
| Kick Account From Server | [[CEditAccountDlg::OnKickAccount]] | [[PlayerDB::LockAccountAccess]] disconnects the player and locks the account, a changed "Banned" box is applied, then the account is unlocked |
| OK with a changed "Banned" box | [[CEditAccountDlg::OnOK]] | the same lock, [[PlayerDB::BanAccount]] writes or deletes the `banned` file, unlock |
| Delete character | [[CAccountsDlg::OnDeleteCharacter]] | the same lock, the save file is deleted, unlock |
| Delete account | [[PlayerDB::DeleteAccount]] | disconnects the player, deletes the folder's files and the account |

A ban takes effect at the next login (`LOGIN_BANNED`). A kicked player that is not banned can log in again at once.

## Limits and settings

| Setting | Default | Effect |
|---|---|---|
| FLServer.cfg max players | 16 (1–128) | [[PlayerDB]] slots and the DirectPlay session limit (the value plus 1). The client ID is at most this value. |
| FLServer.cfg password | none | DirectPlay session password |
| FLServer.cfg allow new players | on | A login without an account folder creates one |
| `motd.dat` | - | Message of the day sent at each connect |
| `[Connections]` in `decomp_extended.ini` | 15 s login time, 3 pending per address, 16 connections per address, 16 pending, block after 3 login timeouts for 60 s, signed session, 1000 messages per second and client | [Pending connections](../security.md#pending-connections-and-login-timeouts), [DirectPlay signing](../security.md#directplay-signing), [reference](../ini/decomp_extended.md#connections) |
| `[Accounts] max_characters` | 5 | Characters per account, the same value on client and server ([reference](../ini/decomp_extended.md#accounts)) |

[Server configuration](../ini/server.md#other-startup-configuration-that-is-not-ini) documents `FLServer.cfg` and `motd.dat`. The client ID range (1–128), the DirectPlay timeouts and the client's 60 s wait are constants in the code.
