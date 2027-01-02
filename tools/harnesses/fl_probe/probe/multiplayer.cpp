// multiplayer.cpp -- Multiplayer runs (user folders, virtual registry, server tick, packet trace) and deliberately wrong client reports.

#include "probe_internal.h"

#include "../group_message_names.h"

namespace probe {

// ---------------------------------------------------------------------------
// Multiplayer runs: user folders, virtual registry, server tick, packet trace
// ---------------------------------------------------------------------------
//
// User folders: with FL_PROBE_USER_DIR set, SHGetFolderPathA in the game modules answers
// CSIDL_PERSONAL, CSIDL_LOCAL_APPDATA and CSIDL_MYPICTURES with Documents, LocalAppData and
// Pictures under that folder, so the accounts (Accts\MultiPlayer), FLServer.cfg, PerfOptions.ini
// and the logs of the run stay out of the owner's folders.
//
// Virtual registry (multiplayer roles): the keys HKCU\Software\Microsoft\Microsoft Games\
// Freelancer (the client's multiplayer account) and HKCU\Software\Microsoft\FLServer (MFC's
// recent file list and settings of FLServer.exe) and everything below them live in memory.
// RegOpenKeyA, RegOpenKeyExA, RegCreateKeyExA, RegQueryValueExA, RegSetValueExA, RegDeleteKeyA,
// RegDeleteValueA and RegCloseKey of the game modules (and of mfc140.dll in the server) serve
// these trees; other keys pass through. A key opened through the real functions below HKCU keeps
// its path, so a virtual key opened relative to it (MFC opens Software, then Microsoft, then
// FLServer) is found. The Freelancer tree starts with the multiplayer account of
// FL_PROBE_MP_ACCOUNT ("<MPAccountName>,<MPAccountNameSig>"); each write is logged as
// `registry_write`.

namespace {

constexpr int kCsidlPersonal = 0x0005;

constexpr int kCsidlLocalAppData = 0x001c;

constexpr int kCsidlMyPictures = 0x0027;

constexpr int kCsidlFolderMask = 0x00ff;

using FnSHGetFolderPathA = HRESULT(WINAPI*)(HWND, int, HANDLE, DWORD, LPSTR);

FnSHGetFolderPathA g_RealSHGetFolderPathA = nullptr;

HRESULT WINAPI HookSHGetFolderPathA(HWND owner, int folder, HANDLE token, DWORD flags, LPSTR path) {
    const int id = folder & kCsidlFolderMask;
    const char* leaf = id == kCsidlPersonal       ? "Documents"
                       : id == kCsidlLocalAppData ? "LocalAppData"
                       : id == kCsidlMyPictures   ? "Pictures"
                                                  : nullptr;
    if (leaf == nullptr || path == nullptr) {
        return g_RealSHGetFolderPathA(owner, folder, token, flags, path);
    }
    const std::string dir = JoinPath(g_UserDirRoot, leaf);
    CreateDirectoryA(g_UserDirRoot.c_str(), nullptr);
    CreateDirectoryA(dir.c_str(), nullptr);
    if (dir.size() >= MAX_PATH) {
        return E_FAIL;
    }
    std::memcpy(path, dir.c_str(), dir.size() + 1);
    return S_OK;
}

struct VirtualRegistryValue {
    DWORD type;
    std::vector<BYTE> data;
};

const char kFreelancerRegistryRoot[] = "hkcu\\software\\microsoft\\microsoft games\\freelancer";

const char* const kVirtualRegistryRoots[] = {kFreelancerRegistryRoot, "hkcu\\software\\microsoft\\flserver"};

bool g_VirtualRegistry = false;

SRWLOCK g_RegistryLock = SRWLOCK_INIT;

std::map<std::string, std::map<std::string, VirtualRegistryValue>> g_VirtualKeys;

std::map<HKEY, std::string> g_VirtualHandles;

// Real keys below HKCU opened through the hooks, with their paths.
std::map<HKEY, std::string> g_RealKeyPaths;

uintptr_t g_NextVirtualHandle = 0x5F100000;

using FnRegOpenKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR, PHKEY);

using FnRegOpenKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);

using FnRegCreateKeyExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM,
                                           const LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);

using FnRegQueryValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);

using FnRegSetValueExA = LSTATUS(WINAPI*)(HKEY, LPCSTR, DWORD, DWORD, const BYTE*, DWORD);

using FnRegDeleteKeyA = LSTATUS(WINAPI*)(HKEY, LPCSTR);

using FnRegDeleteValueA = LSTATUS(WINAPI*)(HKEY, LPCSTR);

using FnRegCloseKey = LSTATUS(WINAPI*)(HKEY);

FnRegOpenKeyA g_RealRegOpenKeyA = nullptr;

FnRegOpenKeyExA g_RealRegOpenKeyExA = nullptr;

FnRegCreateKeyExA g_RealRegCreateKeyExA = nullptr;

FnRegQueryValueExA g_RealRegQueryValueExA = nullptr;

FnRegSetValueExA g_RealRegSetValueExA = nullptr;

FnRegDeleteKeyA g_RealRegDeleteKeyA = nullptr;

FnRegDeleteValueA g_RealRegDeleteValueA = nullptr;

FnRegCloseKey g_RealRegCloseKey = nullptr;

std::string NormalizeKeyPath(const char* text) {
    std::string out;
    for (const char* p = text; p != nullptr && *p != '\0'; ++p) {
        const char c = *p == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
        if (c == '\\' && (out.empty() || out.back() == '\\')) {
            continue;
        }
        out.push_back(c);
    }
    while (!out.empty() && out.back() == '\\') {
        out.pop_back();
    }
    return out;
}

// The path of base + subKey ("hkcu\..."; empty when base is neither HKCU nor a key the hooks
// know), and whether it lies in a virtual tree. Called with g_RegistryLock held.
bool VirtualKeyPath(HKEY base, const char* subKey, std::string& path) {
    path.clear();
    if (base == HKEY_CURRENT_USER) {
        path = "hkcu";
    } else if (const auto handle = g_VirtualHandles.find(base); handle != g_VirtualHandles.end()) {
        path = handle->second;
    } else if (const auto real = g_RealKeyPaths.find(base); real != g_RealKeyPaths.end()) {
        path = real->second;
    } else {
        return false;
    }
    const std::string relative = NormalizeKeyPath(subKey);
    if (!relative.empty()) {
        path += "\\" + relative;
    }
    for (const char* root : kVirtualRegistryRoots) {
        const size_t rootLength = std::strlen(root);
        if (path.compare(0, rootLength, root) == 0 && (path.size() == rootLength || path[rootLength] == '\\')) {
            return true;
        }
    }
    return false;
}

// Keeps the path of a real key opened below HKCU.
void NoteRealKey(const std::string& path, LSTATUS status, PHKEY result) {
    if (status != ERROR_SUCCESS || path.empty() || result == nullptr || *result == nullptr) {
        return;
    }
    AcquireSRWLockExclusive(&g_RegistryLock);
    g_RealKeyPaths[*result] = path;
    ReleaseSRWLockExclusive(&g_RegistryLock);
}

bool VirtualKeyExists(const std::string& path) {
    for (const auto& key : g_VirtualKeys) {
        if (key.first == path || key.first.compare(0, path.size() + 1, path + "\\") == 0) {
            return true;
        }
    }
    return false;
}

HKEY NewVirtualHandle(const std::string& path) {
    const HKEY handle = reinterpret_cast<HKEY>(g_NextVirtualHandle);
    g_NextVirtualHandle += 4;
    g_VirtualHandles[handle] = path;
    return handle;
}

// Open (create = false) or create a key of a virtual tree; -1 when the key is not in one (path
// then holds its path for NoteRealKey, or is empty).
LSTATUS OpenVirtualKey(HKEY base, const char* subKey, bool create, PHKEY result, LPDWORD disposition,
                       std::string& path) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    LSTATUS status = -1;
    if (VirtualKeyPath(base, subKey, path)) {
        const bool exists = VirtualKeyExists(path);
        if (!exists && !create) {
            status = ERROR_FILE_NOT_FOUND;
        } else {
            g_VirtualKeys[path];
            if (disposition != nullptr) {
                *disposition = exists ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
            }
            *result = NewVirtualHandle(path);
            status = ERROR_SUCCESS;
        }
    }
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegOpenKeyA(HKEY base, LPCSTR subKey, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyA(base, subKey, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegOpenKeyExA(HKEY base, LPCSTR subKey, DWORD options, REGSAM access, PHKEY result) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, false, result, nullptr, path) : -1;
    if (status == -1) {
        status = g_RealRegOpenKeyExA(base, subKey, options, access, result);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegCreateKeyExA(HKEY base, LPCSTR subKey, DWORD reserved, LPSTR keyClass,
                                   DWORD options, REGSAM access, const LPSECURITY_ATTRIBUTES security,
                                   PHKEY result, LPDWORD disposition) {
    std::string path;
    LSTATUS status = result != nullptr ? OpenVirtualKey(base, subKey, true, result, disposition, path) : -1;
    if (status == -1) {
        status = g_RealRegCreateKeyExA(base, subKey, reserved, keyClass, options, access, security,
                                       result, disposition);
        NoteRealKey(path, status, result);
    }
    return status;
}

LSTATUS WINAPI HookRegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data,
                                    LPDWORD size) {
    AcquireSRWLockShared(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockShared(&g_RegistryLock);
        return g_RealRegQueryValueExA(key, name, reserved, type, data, size);
    }
    LSTATUS status = ERROR_FILE_NOT_FOUND;
    const auto values = g_VirtualKeys.find(handle->second);
    if (values != g_VirtualKeys.end()) {
        const auto value = values->second.find(ToLower(name != nullptr ? name : ""));
        if (value != values->second.end()) {
            std::vector<BYTE> bytes = value->second.data;
            const bool text = value->second.type == REG_SZ || value->second.type == REG_EXPAND_SZ;
            if (text && (bytes.empty() || bytes.back() != 0)) {
                bytes.push_back(0);
            }
            if (type != nullptr) {
                *type = value->second.type;
            }
            status = ERROR_SUCCESS;
            if (size != nullptr) {
                if (data != nullptr && *size < bytes.size()) {
                    status = ERROR_MORE_DATA;
                } else if (data != nullptr && !bytes.empty()) {
                    std::memcpy(data, bytes.data(), bytes.size());
                }
                *size = static_cast<DWORD>(bytes.size());
            }
        }
    }
    ReleaseSRWLockShared(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegSetValueExA(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data,
                                  DWORD size) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegSetValueExA(key, name, reserved, type, data, size);
    }
    const std::string path = handle->second;
    VirtualRegistryValue& value = g_VirtualKeys[path][ToLower(name != nullptr ? name : "")];
    value.type = type;
    value.data.assign(data, data + (data != nullptr ? size : 0));
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"value\":\"" +
                 JsonEscape(name != nullptr ? name : "") + "\",\"type\":" + std::to_string(type) +
                 ",\"size\":" + std::to_string(size));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI HookRegDeleteKeyA(HKEY base, LPCSTR subKey) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    std::string path;
    if (!VirtualKeyPath(base, subKey, path)) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteKeyA(base, subKey);
    }
    const LSTATUS status = g_VirtualKeys.erase(path) != 0 ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    WriteLogLine("\"event\":\"registry_write\",\"key\":\"" + JsonEscape(path) + "\",\"deleted\":true");
    return status;
}

LSTATUS WINAPI HookRegDeleteValueA(HKEY key, LPCSTR name) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const auto handle = g_VirtualHandles.find(key);
    if (handle == g_VirtualHandles.end()) {
        ReleaseSRWLockExclusive(&g_RegistryLock);
        return g_RealRegDeleteValueA(key, name);
    }
    const LSTATUS status = g_VirtualKeys[handle->second].erase(ToLower(name != nullptr ? name : "")) != 0
                               ? ERROR_SUCCESS
                               : ERROR_FILE_NOT_FOUND;
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return status;
}

LSTATUS WINAPI HookRegCloseKey(HKEY key) {
    AcquireSRWLockExclusive(&g_RegistryLock);
    const bool isVirtual = g_VirtualHandles.erase(key) != 0;
    g_RealKeyPaths.erase(key);
    ReleaseSRWLockExclusive(&g_RegistryLock);
    return isVirtual ? ERROR_SUCCESS : g_RealRegCloseKey(key);
}

// Packet trace: the remote DLLs encode each packet into a buffer that starts with its 16-bit
// id and hand it to DALib.dll: the client through CDPClient::Send (imported by
// remoteserver.dll), the server through CDPClientProxy::Send (imported by RemoteClient.dll, once
// per receiving client). Each call becomes a `packet` trace line with the side that sent it,
// the receiving client's number in order of appearance (server side), the id, the size and an
// FNV-1a hash of the bytes. DALib combines and compresses the buffers afterwards.
using FnDpClientSend = bool(__fastcall*)(void* self, void* unused, unsigned char* data, unsigned long size);

using FnDpProxySend = bool(__fastcall*)(void* self, void* unused, void* data, unsigned long size);

FnDpClientSend g_RealDpClientSend = nullptr;

FnDpProxySend g_RealDpProxySend = nullptr;

SRWLOCK g_PacketLock = SRWLOCK_INIT;

std::vector<void*> g_PacketReceivers;

volatile LONG g_PacketCount = 0;

}  // namespace

uint32_t Fnv1a(const unsigned char* data, unsigned long size) {
    uint32_t hash = 2166136261u;
    for (unsigned long i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

namespace {

// UPDATEOBJECT (packet id 0x0101): the state byte, then the object id (bytes 3 to 6) and the
// position (three floats, bytes 7 to 18).
constexpr unsigned int kPacketUpdateObject = 0x0101;
// FLPACKET_COMMON_REQUEST_PLAYER_STATS: the client's request and the server's answer.
constexpr unsigned int kPacketPlayerStats = 0x0118;

unsigned int PacketId(const unsigned char* bytes, unsigned long size) {
    return (bytes != nullptr && size >= 2) ? static_cast<unsigned int>(bytes[0] | (bytes[1] << 8)) : 0u;
}

unsigned int PacketObjectId(const unsigned char* bytes, unsigned long size) {
    unsigned int obj = 0;
    if (size >= 7) {
        std::memcpy(&obj, bytes + 3, sizeof(obj));
    }
    return obj;
}

// CHATMSG (FLPACKET_COMMON_CHATMSG, packet id 0x0105): a chat message, its text in the UTF-16
// text records of a render display list.
constexpr unsigned int kPacketChatMsg = 0x0105;

constexpr unsigned int kPacketMarkObj = 0x0246;
// FLPACKET_SERVER_SENDCOMM: a radio message; the speaker (bytes 2 to 5) and the listener (6 to 9).
constexpr unsigned int kPacketSendComm = 0x024f;
constexpr LONG kChatPacketsLogged = 50;

// The text of a chat message: every run of at least three printable ASCII characters stored as
// UTF-16LE, joined by " | ", at most 200 characters. Both byte alignments are tried; the one
// with the longer text is kept.
std::string ChatPacketText(const unsigned char* bytes, unsigned long size) {
    std::string best;
    for (unsigned long start = 0; start < 2; ++start) {
        std::string text;
        std::string run;
        for (unsigned long i = start; i <= size; i += 2) {
            const bool printable = i + 1 < size && bytes[i + 1] == 0 && bytes[i] >= 0x20 && bytes[i] < 0x7f;
            if (printable) {
                run += static_cast<char>(bytes[i]);
                continue;
            }
            if (run.size() >= 3) {
                text += (text.empty() ? "" : " | ") + run;
            }
            run.clear();
        }
        if (text.size() > best.size()) {
            best = text;
        }
    }
    if (best.size() > 200) {
        best.resize(200);
    }
    return best;
}

// A chat message sent: the log event `chat_packet` (kind = the side, `to`, `size`, `text`; the
// first kChatPacketsLogged of the process), counted as `chat_packet` and `chat_packet.<side>`.
void NoteChatPacket(const char* side, int receiver, const unsigned char* bytes, unsigned long size) {
    static volatile LONG s_Logged = 0;
    CountGameEvent("chat_packet");
    CountGameEvent(std::string("chat_packet.") + side);
    if (InterlockedIncrement(&s_Logged) > kChatPacketsLogged) {
        return;
    }
    WriteLogLine(std::string("\"event\":\"chat_packet\",\"kind\":\"") + side + "\",\"to\":" + std::to_string(receiver) +
                 ",\"size\":" + std::to_string(size) + ",\"text\":\"" + JsonEscape(ChatPacketText(bytes, size)) +
                 "\",\"frame\":" + std::to_string(g_TotalFrames));
}

// A chat message to or from ChatAddress::GROUP_CONTROL carries a group message: the id, the size
// 8, the type and the player, then the receiver and the sender. Logged as `group_message` (kind =
// the type, `side`, `to`, `player`), counted as `group_message` and `group_message.<kind>`.
void NoteGroupMessage(const char* side, int receiver, const unsigned char* bytes, unsigned long size) {
    constexpr unsigned long kGroupMessagePacketSize = 22;
    constexpr unsigned int kGroupControl = 0x00010004;
    if (size != kGroupMessagePacketSize) {
        return;
    }
    unsigned int fields[5] = {};  // size, type, player, receiver, sender
    std::memcpy(fields, bytes + 2, sizeof(fields));
    if (fields[0] != 8 || (fields[3] != kGroupControl && fields[4] != kGroupControl)) {
        return;
    }
    const std::string kind = GroupMessageName(fields[1]);
    CountGameEvent("group_message");
    CountGameEvent("group_message." + kind);
    WriteLogLine("\"event\":\"group_message\",\"kind\":\"" + kind + "\",\"side\":\"" + side + "\",\"to\":" +
                 std::to_string(receiver) + ",\"player\":" + std::to_string(fields[2]) + ",\"frame\":" +
                 std::to_string(g_TotalFrames));
}

// MARKOBJ: the object id (bytes 2 to 5), then 1 for a mark and 0 for none. Logged as `mark_packet`
// (kind = `set` or `cleared`, `to`, `object`), counted as `mark_packet` and `mark_packet.<kind>`.
void NoteMarkPacket(int receiver, const unsigned char* bytes, unsigned long size) {
    if (size < 7) {
        return;
    }
    unsigned int object = 0;
    std::memcpy(&object, bytes + 2, sizeof(object));
    const std::string kind = bytes[6] != 0 ? "set" : "cleared";
    CountGameEvent("mark_packet");
    CountGameEvent("mark_packet." + kind);
    WriteLogLine("\"event\":\"mark_packet\",\"kind\":\"" + kind + "\",\"to\":" + std::to_string(receiver) +
                 ",\"object\":" + std::to_string(object) + ",\"frame\":" + std::to_string(g_TotalFrames));
}

void NoteCommPacket(int receiver, const unsigned char* bytes, unsigned long size) {
    if (size < 10) {
        return;
    }
    unsigned int sender = 0;
    unsigned int target = 0;
    std::memcpy(&sender, bytes + 2, sizeof(sender));
    std::memcpy(&target, bytes + 6, sizeof(target));
    CountGameEvent("comm_packet");
    WriteLogLine("\"event\":\"comm_packet\",\"to\":" + std::to_string(receiver) +
                 ",\"sender\":" + std::to_string(sender) + ",\"target\":" + std::to_string(target) +
                 ",\"frame\":" + std::to_string(g_TotalFrames));
}

void TracePacket(const char* side, int receiver, const void* data, unsigned long size) {
    InterlockedIncrement(&g_PacketCount);
    const auto* bytes = static_cast<const unsigned char*>(data);
    const unsigned int id = PacketId(bytes, size);
    if (id == kPacketChatMsg) {
        NoteChatPacket(side, receiver, bytes, size);
        NoteGroupMessage(side, receiver, bytes, size);
    } else if (id == kPacketMarkObj) {
        NoteMarkPacket(receiver, bytes, size);
    } else if (id == kPacketSendComm) {
        NoteCommPacket(receiver, bytes, size);
    }
    char body[320];
    int n = std::snprintf(body, sizeof(body),
                          "\"event\":\"packet\",\"side\":\"%s\",\"to\":%d,\"id\":%u,\"size\":%lu,\"hash\":\"%08x\"",
                          side, receiver, id, size, bytes != nullptr ? Fnv1a(bytes, size) : 0u);
    if (id == kPacketUpdateObject && size >= 7 && n > 0 && n < static_cast<int>(sizeof(body))) {
        n += std::snprintf(body + n, sizeof(body) - n, ",\"obj\":%u", PacketObjectId(bytes, size));
    }
    // The whole UPDATEOBJECT: the position (bytes 7 to 18), the throttle byte (byte 23, the
    // throttle times 127 as a signed byte) and the timestamp (bytes 24 to 27).
    if (id == kPacketUpdateObject && size >= 28 && n > 0 && n < static_cast<int>(sizeof(body))) {
        float pos[3] = {};
        float stamp = 0.0f;
        std::memcpy(pos, bytes + 7, sizeof(pos));
        std::memcpy(&stamp, bytes + 24, sizeof(stamp));
        const int throttle = static_cast<signed char>(bytes[23]);
        std::snprintf(body + n, sizeof(body) - n,
                      ",\"pos\":[%.2f,%.2f,%.2f],\"throttle\":%d,\"ts\":%.4f,\"wall_ms\":%.3f", pos[0], pos[1],
                      pos[2], throttle, stamp, WallClockMs());
    }
    WriteTraceLine(body);
}

volatile LONG g_SentUpdatesHeld = 0;

double g_LastUpdateSentWallMs = 0.0;

bool __fastcall HookDpClientSend(void* self, void* unused, unsigned char* data, unsigned long size) {
    // hold_player_stats: the request is dropped (the caller sees a sent message), so the server
    // does not answer and the game stays without the player's reputations.
    if (PacketId(data, size) == kPacketPlayerStats) {
        const bool held = g_Config.holdPlayerStats;
        WriteLogLine(std::string("\"event\":\"player_stats\",\"kind\":\"") + (held ? "held" : "sent") + "\"");
        CountGameEvent(held ? "player_stats.held" : "player_stats.sent");
        if (held) {
            return true;
        }
    }
    if (PacketId(data, size) == kPacketUpdateObject && size >= 19) {
        const double now = WallClockMs();
        // hold_updates: the update is dropped (the caller sees a sent message) unless the last
        // one sent is at least that old.
        if (g_Config.holdUpdatesSeconds > 0.0 && g_LastUpdateSentWallMs > 0.0 &&
            now - g_LastUpdateSentWallMs < g_Config.holdUpdatesSeconds * 1000.0) {
            InterlockedIncrement(&g_SentUpdatesHeld);
            return true;
        }
        g_LastUpdateSentWallMs = now;
        SentUpdate u = {ProbeClockMs(), {}};
        std::memcpy(u.pos, data + 7, sizeof(u.pos));
        AcquireSRWLockExclusive(&g_SentUpdatesLock);
        g_ClientOwnShip = PacketObjectId(data, size);
        if (g_SentUpdates.size() < 100000) {
            g_SentUpdates.push_back(u);
        }
        ReleaseSRWLockExclusive(&g_SentUpdatesLock);
    }
    TracePacket("client", 0, data, size);
    return g_RealDpClientSend(self, unused, data, size);
}

constexpr const char* kSharedServerObjectsName = "Local\\fl_probe_server_objects";

bool __fastcall HookDpProxySend(void* self, void* unused, void* data, unsigned long size) {
    AcquireSRWLockExclusive(&g_PacketLock);
    auto known = std::find(g_PacketReceivers.begin(), g_PacketReceivers.end(), self);
    if (known == g_PacketReceivers.end()) {
        g_PacketReceivers.push_back(self);
        known = g_PacketReceivers.end() - 1;
    }
    const int receiver = static_cast<int>(known - g_PacketReceivers.begin()) + 1;
    ReleaseSRWLockExclusive(&g_PacketLock);
    TracePacket("server", receiver, data, size);
    NoteSolarPacket(static_cast<const unsigned char*>(data), size);
    NoteBayPacket(static_cast<const unsigned char*>(data), size);
    return g_RealDpProxySend(self, unused, data, size);
}

// Server tick (server role): FLServer.exe's server thread calls GiveClientRunPermission
// (Common.dll) once per server frame; the hook counts the frame and runs the trace there.
using FnGiveClientRunPermission = void(__cdecl*)();

FnGiveClientRunPermission g_RealGiveClientRunPermission = nullptr;

void __cdecl HookGiveClientRunPermission() {
    ServerTick();
    g_RealGiveClientRunPermission();
}

// run_permission_wait = false: the wait for the other process's frame is left out.
void __cdecl SkipRunPermissionWait() {}

void PatchRunPermissionWait(HMODULE mod, const char* procName) {
    if (g_Config.runPermissionWait) {
        return;
    }
    void* original = nullptr;
    const bool ok = PatchModuleIat(mod, "Common.dll", procName, reinterpret_cast<void*>(&SkipRunPermissionWait),
                                   &original);
    WriteLogLine(std::string("\"event\":\"run_permission_wait_skipped\",\"proc\":\"") + procName + "\",\"ok\":" +
                 (ok ? "true" : "false"));
}

// The client's own position reports (client role): the SPObjUpdate entry of RemoteServer.dll's
// IServerImpl vtable (found by its exported address) is replaced; each call keeps a copy of the
// report (SPObjUpdateInfo, src/include/Server/IServerTypes.h: object id, orientation w x y z,
// position, the client's time as a double, throttle bits, state) with the server interface and
// the session id it was sent with, for client_report.
struct MtObjUpdateInfo {
    unsigned int objectId;
    float orientation[4];
    float position[3];
    double timestamp;
    unsigned int throttleBits;
    unsigned char state;
    unsigned char pad[3];
};
static_assert(sizeof(MtObjUpdateInfo) == 48, "SPObjUpdateInfo size");

using FnRemoteObjUpdate = void(__fastcall*)(void* self, void* edx, const MtObjUpdateInfo* info, unsigned int session);

struct RemoteServerAccess {
    int slot = -1;  // the SPObjUpdate slot of IServerImpl's vtable
    uintptr_t imageBegin = 0;
    uintptr_t imageEnd = 0;
    FnRemoteObjUpdate realObjUpdate = nullptr;
    void* server = nullptr;
    unsigned int session = 0;
    MtObjUpdateInfo lastUpdate = {};
    LONG updates = 0;
};

RemoteServerAccess g_RemoteServer;

void __fastcall HookRemoteObjUpdate(void* self, void* edx, const MtObjUpdateInfo* info, unsigned int session) {
    if (info != nullptr) {
        g_RemoteServer.server = self;
        g_RemoteServer.session = session;
        g_RemoteServer.lastUpdate = *info;
        InterlockedIncrement(&g_RemoteServer.updates);
    }
    g_RemoteServer.realObjUpdate(self, edx, info, session);
}

void InstallRemoteObjUpdateHook(HMODULE remoteServer) {
    if (g_ProbeRole != "client" || g_RemoteServer.slot >= 0) {
        return;
    }
    void* const target = reinterpret_cast<void*>(
        FindExport(remoteServer, "?SPObjUpdate@IServerImpl@@UAEXABUSPObjUpdateInfo@@I@Z"));
    void** const vtable = reinterpret_cast<void**>(FindExport(remoteServer, "??_7IServerImpl@@6BIServer@@@"));
    for (int i = 0; target != nullptr && vtable != nullptr && i < 128; ++i) {
        if (vtable[i] == target) {
            g_RemoteServer.slot = i;
            break;
        }
    }
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), remoteServer, &info, sizeof(info));
    g_RemoteServer.imageBegin = reinterpret_cast<uintptr_t>(remoteServer);
    g_RemoteServer.imageEnd = g_RemoteServer.imageBegin + info.SizeOfImage;
    WriteLogLine("\"event\":\"obj_update_slot\",\"slot\":" + std::to_string(g_RemoteServer.slot));
}

// Whether server is an object of RemoteServer.dll (its vtable lies in the module's image).
bool IsRemoteServerObject(const void* server) {
    if (server == nullptr || g_RemoteServer.imageBegin == 0) {
        return false;
    }
    __try {
        const uintptr_t vtable = reinterpret_cast<uintptr_t>(*static_cast<void* const*>(server));
        return vtable >= g_RemoteServer.imageBegin && vtable < g_RemoteServer.imageEnd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Client role, every frame: the SPObjUpdate entry of the vtable of the client's server object
// (g_Server, a class of RemoteServer.dll derived from IServerImpl) points at HookRemoteObjUpdate.
void KeepRemoteObjUpdateHooked(void* server) {
    if (g_RemoteServer.slot < 0 || !IsRemoteServerObject(server)) {
        return;
    }
    void** const vtable = *static_cast<void***>(server);
    void** const entry = &vtable[g_RemoteServer.slot];
    if (*entry == reinterpret_cast<void*>(&HookRemoteObjUpdate)) {
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        return;
    }
    g_RemoteServer.realObjUpdate = reinterpret_cast<FnRemoteObjUpdate>(*entry);
    *entry = reinterpret_cast<void*>(&HookRemoteObjUpdate);
    DWORD ignored = 0;
    VirtualProtect(entry, sizeof(void*), oldProtect, &ignored);
    char msg[160];
    std::snprintf(msg, sizeof(msg), "\"event\":\"obj_update_hook\",\"ok\":true,\"slot\":%d,\"vtable\":\"%p\"",
                  g_RemoteServer.slot, static_cast<void*>(vtable));
    WriteLogLine(msg);
}

}  // namespace

std::string g_UserDirRoot;

// Seeds the Freelancer tree with the account of FL_PROBE_MP_ACCOUNT.
void StartVirtualRegistry() {
    g_VirtualRegistry = true;
    const std::string account = GetEnvString("FL_PROBE_MP_ACCOUNT");
    const size_t comma = account.find(',');
    const std::string key = std::string(kFreelancerRegistryRoot) + "\\1.0";
    auto& values = g_VirtualKeys[key];
    if (comma != std::string::npos) {
        const std::string name = account.substr(0, comma);
        const std::string signature = account.substr(comma + 1);
        values["mpaccountname"] = {REG_SZ, std::vector<BYTE>(name.begin(), name.end())};
        values["mpaccountnamesig"] = {REG_SZ, std::vector<BYTE>(signature.begin(), signature.end())};
    }
    if (g_OriginalClient) {
        // Without this value the original shows its licence agreement at the start.
        values["firstrun"] = {REG_DWORD, {1, 0, 0, 0}};
    }
    WriteLogLine("\"event\":\"virtual_registry\",\"key\":\"" + JsonEscape(key) + "\",\"account\":\"" +
                 JsonEscape(account.substr(0, comma)) + "\"");
}

void PatchRegistryImports(HMODULE mod) {
    PatchModuleIat(mod, nullptr, "RegOpenKeyA", reinterpret_cast<void*>(&HookRegOpenKeyA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyA));
    PatchModuleIat(mod, nullptr, "RegOpenKeyExA", reinterpret_cast<void*>(&HookRegOpenKeyExA),
                   reinterpret_cast<void**>(&g_RealRegOpenKeyExA));
    PatchModuleIat(mod, nullptr, "RegCreateKeyExA", reinterpret_cast<void*>(&HookRegCreateKeyExA),
                   reinterpret_cast<void**>(&g_RealRegCreateKeyExA));
    PatchModuleIat(mod, nullptr, "RegQueryValueExA", reinterpret_cast<void*>(&HookRegQueryValueExA),
                   reinterpret_cast<void**>(&g_RealRegQueryValueExA));
    PatchModuleIat(mod, nullptr, "RegSetValueExA", reinterpret_cast<void*>(&HookRegSetValueExA),
                   reinterpret_cast<void**>(&g_RealRegSetValueExA));
    PatchModuleIat(mod, nullptr, "RegDeleteKeyA", reinterpret_cast<void*>(&HookRegDeleteKeyA),
                   reinterpret_cast<void**>(&g_RealRegDeleteKeyA));
    PatchModuleIat(mod, nullptr, "RegDeleteValueA", reinterpret_cast<void*>(&HookRegDeleteValueA),
                   reinterpret_cast<void**>(&g_RealRegDeleteValueA));
    PatchModuleIat(mod, nullptr, "RegCloseKey", reinterpret_cast<void*>(&HookRegCloseKey),
                   reinterpret_cast<void**>(&g_RealRegCloseKey));
}

// UTC milliseconds (GetSystemTimePreciseAsFileTime, which the virtual clock leaves alone).
double WallClockMs() {
    FILETIME ft = {};
    GetSystemTimePreciseAsFileTime(&ft);
    const unsigned long long ticks = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return static_cast<double>(ticks / 10ULL - 11644473600000000ULL) / 1000.0;
}

SRWLOCK g_SentUpdatesLock = SRWLOCK_INIT;
std::vector<SentUpdate> g_SentUpdates;
unsigned int g_ClientOwnShip = 0;

SharedServerObjects* OpenSharedServerObjects(bool create) {
    static SharedServerObjects* s_View = nullptr;
    static bool s_Tried = false;
    if (s_View != nullptr || (s_Tried && !create)) {
        return s_View;
    }
    s_Tried = true;
    HANDLE mapping = create ? CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                                 sizeof(SharedServerObjects), kSharedServerObjectsName)
                            : OpenFileMappingA(FILE_MAP_READ, FALSE, kSharedServerObjectsName);
    if (mapping == nullptr) {
        if (!create) {
            s_Tried = false;  // the client tries again until the server has made the mapping
        }
        return nullptr;
    }
    s_View = static_cast<SharedServerObjects*>(
        MapViewOfFile(mapping, create ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, sizeof(SharedServerObjects)));
    return s_View;
}

// A consistent copy of the newest block; false without one.
bool ReadSharedServerObjects(SharedServerObjects& out) {
    SharedServerObjects* view = OpenSharedServerObjects(false);
    if (view == nullptr) {
        return false;
    }
    for (int attempt = 0; attempt < 8; ++attempt) {
        const LONG before = view->seq;
        if ((before & 1) != 0) {
            Sleep(0);
            continue;
        }
        MemoryBarrier();
        out.count = (std::min)(view->count, static_cast<LONG>(kSharedServerObjectsMax));
        out.wallMs = view->wallMs;
        out.playerShip = view->playerShip;
        out.tick = view->tick;
        std::memcpy(out.objects, view->objects, sizeof(SharedServerObject) * (std::max)(0L, out.count));
        MemoryBarrier();
        if (view->seq == before) {
            return before != 0;
        }
    }
    return false;
}

// The imports of a game module that multiplayer runs replace.
void PatchMultiplayerImports(HMODULE mod, const std::string& nameLower) {
    if (!g_UserDirRoot.empty()) {
        PatchModuleIat(mod, nullptr, "SHGetFolderPathA", reinterpret_cast<void*>(&HookSHGetFolderPathA),
                       reinterpret_cast<void**>(&g_RealSHGetFolderPathA));
    }
    if (g_VirtualRegistry) {
        PatchRegistryImports(mod);
    }
    if (nameLower == "remoteserver.dll") {
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClient@@QAE_NPAEK@Z",
                                       reinterpret_cast<void*>(&HookDpClientSend),
                                       reinterpret_cast<void**>(&g_RealDpClientSend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteserver.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
        PatchRunPermissionWait(mod, "?WaitForClientRunPermission@@YAXXZ");
        InstallRemoteObjUpdateHook(mod);
    } else if (nameLower == "remoteclient.dll") {
        // The second name is the one up to release 1.1 and in the original.
        const bool ok = PatchModuleIat(mod, "DALib.dll", "?Send@CDPClientProxy@@QAE_NPBXK@Z",
                                       reinterpret_cast<void*>(&HookDpProxySend),
                                       reinterpret_cast<void**>(&g_RealDpProxySend)) ||
                        PatchModuleIat(mod, "DALib.dll", "?Send@CDPClientProxy@@QAE_NPAXK@Z",
                                       reinterpret_cast<void*>(&HookDpProxySend),
                                       reinterpret_cast<void**>(&g_RealDpProxySend));
        WriteLogLine(std::string("\"event\":\"packet_hook\",\"module\":\"remoteclient.dll\",\"ok\":") +
                     (ok ? "true" : "false"));
    } else if (nameLower == "flserver.exe" && g_ProbeRole == "server") {
        PatchModuleIat(mod, "Common.dll", "?GiveClientRunPermission@@YAXXZ",
                       reinterpret_cast<void*>(&HookGiveClientRunPermission),
                       reinterpret_cast<void**>(&g_RealGiveClientRunPermission));
        PatchRunPermissionWait(mod, "?WaitForServerRunPermission@@YAXXZ");
    }
}

// ---------------------------------------------------------------------------
// Deliberately wrong client reports (client_report, multiplayer client only)
// ---------------------------------------------------------------------------
//
// The step calls one method of the client's server interface (g_Server of freelancer.exe, in a
// multiplayer client an object of RemoteServer.dll, derived from its IServerImpl) with the session id the client uses
// (s_PlayerConnectionID), through RemoteServer.dll's exports, `count` times in one frame. It
// sends only when the client's last DirectPlay connect named host 127.0.0.1 and the object's
// vtable lies in RemoteServer.dll; otherwise it logs `client_report` with `ok` false and the reason and counts
// `client_report_refused`. Values: an object id is a number, `own_ship` (the id of the client's
// last position report) or `id:<nickname>` (CreateID); a float a number, `nan` or `bits:<hex>`; a
// position `x, y, z`, `own` (the last position report's) or `own_ahead:<m>` (that far along the
// ship's nose). Reports and keys (defaults in brackets):
//   obj_collision: source [own_ship], source_sub [1], target, target_sub [1], damage
//   badlands_collision: badlands [0], object, sub [1]
//   munition: munition, attacker [own_ship], object, sub [1], hit_pos [own]
//   obj_update: object [own_ship], orientation [own] (w, x, y, z), pos [own], time_add [0] (seconds
//     after the last report's time), throttle [own], with step_ahead (metres along the nose) and
//     step_time (seconds) added per repeat
//   mine: system, pos [own], loot, secondary, quantity
//   hail: ship, target [0], system [0]; launch_complete: base [0], object;
//   jump_in_complete: system, object
//   hull_status: value; add_item: arch, hardpoint [""], amount [1], health [1], mounted [0];
//   ship_arch: arch; equipment: arch, amount [1] (a list with this one item);
//   remove_item: equip, amount [1]; set_cash: cash; change_cash: delta;
//   good_buy / good_sell: base, good, amount; dock: base
// Logged as `client_report` (report, count, the values sent) and counted as `client_report` and
// `client_report.<report>`.

namespace {

struct ClientReportAccess {
    bool resolved = false;
    void* const* server = nullptr;            // &g_Server
    const unsigned int* connection = nullptr;  // &s_PlayerConnectionID
};

ClientReportAccess g_ClientReport;

unsigned int ReportId(const std::string& text) {
    const std::string value = Trim(text);
    if (value == "own_ship") {
        return g_RemoteServer.lastUpdate.objectId;
    }
    if (value.rfind("id:", 0) == 0) {
        const auto createId = reinterpret_cast<FnCreateIdProbe>(
            FindExport(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
        return createId != nullptr ? createId(Trim(value.substr(3)).c_str()) : 0;
    }
    return static_cast<unsigned int>(std::strtoul(value.c_str(), nullptr, 0));
}

unsigned int ReportFloatBits(const std::string& text) {
    const std::string value = ToLower(Trim(text));
    if (value == "nan") {
        return 0x7fc00000u;
    }
    if (value.rfind("bits:", 0) == 0) {
        return static_cast<unsigned int>(std::strtoul(value.c_str() + 5, nullptr, 16));
    }
    const float number = static_cast<float>(std::atof(value.c_str()));
    unsigned int bits = 0;
    std::memcpy(&bits, &number, 4);
    return bits;
}

float ReportFloat(const std::string& text) {
    const unsigned int bits = ReportFloatBits(text);
    float value = 0.0f;
    std::memcpy(&value, &bits, 4);
    return value;
}

// The nose of the last position report: the ship's -z axis turned by its orientation.
void ReportNose(double out[3]) {
    const float* q = g_RemoteServer.lastUpdate.orientation;
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    out[0] = -(2.0 * (x * z + w * y));
    out[1] = -(2.0 * (y * z - w * x));
    out[2] = -(1.0 - 2.0 * (x * x + y * y));
}

bool ReportPosition(const std::string& text, float out[3]) {
    const std::string value = Trim(text);
    const float* own = g_RemoteServer.lastUpdate.position;
    if (value == "own" || value.rfind("own_ahead:", 0) == 0) {
        const double ahead = value == "own" ? 0.0 : std::atof(value.c_str() + 10);
        double nose[3] = {};
        ReportNose(nose);
        for (int axis = 0; axis < 3; ++axis) {
            out[axis] = static_cast<float>(own[axis] + ahead * nose[axis]);
        }
        return g_RemoteServer.updates > 0;
    }
    return std::sscanf(value.c_str(), "%f , %f , %f", &out[0], &out[1], &out[2]) == 3;
}

template <typename Fn>
Fn RemoteServerExport(const char* name) {
    return reinterpret_cast<Fn>(FindExport(GetModuleHandleA("remoteserver.dll"), name));
}

void ResolveClientReportAccess() {
    if (g_ClientReport.resolved || g_ProbeRole != "client") {
        return;
    }
    g_ClientReport.resolved = true;
    HMODULE exe = GetModuleHandleA(nullptr);
    g_ClientReport.server = reinterpret_cast<void* const*>(ResolvePdbGlobalAddress(exe, "g_Server"));
    g_ClientReport.connection =
        reinterpret_cast<const unsigned int*>(ResolvePdbGlobalAddress(exe, "s_PlayerConnectionID"));
}

void RunClientReport(const ProbeStep& step) {
    const std::string report = ToLower(Trim(StepValue(step, "report")));
    const int count = (std::max)(1, std::atoi(StepValue(step, "count", "1").c_str()));
    ResolveClientReportAccess();
    void* server = g_ClientReport.server != nullptr ? *g_ClientReport.server : nullptr;
    const unsigned int session = g_ClientReport.connection != nullptr ? *g_ClientReport.connection : 0;
    std::string refused;
    if (g_ProbeRole != "client") {
        refused = "not a multiplayer client";
    } else if (g_LastConnectHost.find("hostname=127.0.0.1;") == std::string::npos) {
        refused = "server address is not 127.0.0.1";
    } else if (!IsRemoteServerObject(server)) {
        refused = "no RemoteServer.dll server interface";
    } else if (session == 0) {
        refused = "no session id";
    }
    if (!refused.empty()) {
        WriteLogLine("\"event\":\"client_report\",\"report\":\"" + JsonEscape(report) + "\",\"ok\":false,\"refused\":\"" +
                     JsonEscape(refused) + "\",\"host\":\"" + JsonEscape(g_LastConnectHost) + "\",\"step\":" +
                     std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("client_report_refused");
        return;
    }

    using FnInfoSession = void(__fastcall*)(void*, void*, const void*, unsigned int);
    char detail[400] = {};
    bool known = true;
    if (report == "obj_collision") {
        struct {
            unsigned int sourceId;
            unsigned short sourceSub, pad06;
            unsigned int targetId;
            unsigned short targetSub, pad0e;
            unsigned int damageBits;
        } info = {ReportId(StepValue(step, "source", "own_ship")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "source_sub", "1").c_str())), 0,
                  ReportId(StepValue(step, "target")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "target_sub", "1").c_str())), 0,
                  ReportFloatBits(StepValue(step, "damage", "0"))};
        const auto fn = RemoteServerExport<FnInfoSession>("?SPObjCollision@IServerImpl@@UAEXABUSPObjCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"source\":%u,\"target\":%u,\"damage_bits\":\"0x%08x\"", info.sourceId,
                      info.targetId, info.damageBits);
    } else if (report == "badlands_collision") {
        struct {
            unsigned int badlandsId;
            unsigned int objectId;
            unsigned short sub, pad;
        } info = {ReportId(StepValue(step, "badlands", "0")), ReportId(StepValue(step, "object")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "sub", "1").c_str())), 0};
        const auto fn = RemoteServerExport<FnInfoSession>(
            "?SPBadLandsObjCollision@IServerImpl@@UAEXABUSPBadLandsObjCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"object\":%u", info.objectId);
    } else if (report == "munition") {
        float hit[3] = {};
        ReportPosition(StepValue(step, "hit_pos", "own"), hit);
        struct {
            unsigned int munition;
            unsigned int attacker;
            unsigned int objectId;
            unsigned short sub, pad;
            float hitPos[3];
        } info = {ReportId(StepValue(step, "munition")), ReportId(StepValue(step, "attacker", "own_ship")),
                  ReportId(StepValue(step, "object")),
                  static_cast<unsigned short>(std::atoi(StepValue(step, "sub", "1").c_str())), 0,
                  {hit[0], hit[1], hit[2]}};
        const auto fn = RemoteServerExport<FnInfoSession>(
            "?SPMunitionCollision@IServerImpl@@UAEXABUSPMunitionCollisionInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail), "\"munition\":%u,\"attacker\":%u,\"object\":%u,\"hit_pos\":[%.1f,%.1f,%.1f]",
                      info.munition, info.attacker, info.objectId, hit[0], hit[1], hit[2]);
    } else if (report == "obj_update") {
        MtObjUpdateInfo info = g_RemoteServer.lastUpdate;
        info.objectId = ReportId(StepValue(step, "object", "own_ship"));
        const std::string orientation = Trim(StepValue(step, "orientation", "own"));
        if (orientation != "own") {
            std::sscanf(orientation.c_str(), "%f , %f , %f , %f", &info.orientation[0], &info.orientation[1],
                        &info.orientation[2], &info.orientation[3]);
        }
        float pos[3] = {};
        ReportPosition(StepValue(step, "pos", "own"), pos);
        const std::string throttle = Trim(StepValue(step, "throttle", "own"));
        if (throttle != "own") {
            info.throttleBits = ReportFloatBits(throttle);
        }
        const double time = g_RemoteServer.lastUpdate.timestamp + std::atof(StepValue(step, "time_add", "0").c_str());
        const double stepAhead = std::atof(StepValue(step, "step_ahead", "0").c_str());
        const double stepTime = std::atof(StepValue(step, "step_time", "0").c_str());
        double nose[3] = {};
        ReportNose(nose);
        const auto fn = RemoteServerExport<FnRemoteObjUpdate>("?SPObjUpdate@IServerImpl@@UAEXABUSPObjUpdateInfo@@I@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            for (int axis = 0; axis < 3; ++axis) {
                info.position[axis] = static_cast<float>(pos[axis] + stepAhead * i * nose[axis]);
            }
            info.timestamp = time + stepTime * i;
            fn(server, nullptr, &info, session);
        }
        std::snprintf(detail, sizeof(detail),
                      "\"object\":%u,\"orientation\":[%.3f,%.3f,%.3f,%.3f],\"pos\":[%.1f,%.1f,%.1f],\"time\":%.3f,"
                      "\"last_time\":%.3f,\"step_ahead\":%.1f,\"step_time\":%.3f",
                      info.objectId, info.orientation[0], info.orientation[1], info.orientation[2], info.orientation[3],
                      pos[0], pos[1], pos[2], time, g_RemoteServer.lastUpdate.timestamp, stepAhead, stepTime);
    } else if (report == "mine") {
        float pos[3] = {};
        ReportPosition(StepValue(step, "pos", "own"), pos);
        const unsigned int system = ReportId(StepValue(step, "system"));
        const unsigned int loot = ReportId(StepValue(step, "loot", "0"));
        const unsigned int secondary = ReportId(StepValue(step, "secondary", "0"));
        const unsigned int quantity = ReportId(StepValue(step, "quantity", "1"));
        using FnMine = void(__fastcall*)(void*, void*, unsigned int, const float*, unsigned int, unsigned int,
                                         unsigned int, unsigned int);
        const auto fn = RemoteServerExport<FnMine>("?MineAsteroid@IServerImpl@@UAEXIABVVector@@IIII@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, system, pos, loot, secondary, quantity, session);
        }
        std::snprintf(detail, sizeof(detail), "\"system\":%u,\"pos\":[%.1f,%.1f,%.1f],\"loot\":%u,\"secondary\":%u,\"quantity\":%u",
                      system, pos[0], pos[1], pos[2], loot, secondary, quantity);
    } else if (report == "hail" || report == "launch_complete" || report == "jump_in_complete") {
        unsigned int a = 0;
        unsigned int b = 0;
        unsigned int c = 0;
        if (report == "hail") {
            a = ReportId(StepValue(step, "ship"));
            b = ReportId(StepValue(step, "target", "0"));
            c = ReportId(StepValue(step, "system", "0"));
            using FnHail = void(__fastcall*)(void*, void*, unsigned int, unsigned int, unsigned int);
            const auto fn = RemoteServerExport<FnHail>("?Hail@IServerImpl@@UAEXIII@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, a, b, c);
            }
        } else {
            a = ReportId(StepValue(step, report == "launch_complete" ? "base" : "system", "0"));
            b = ReportId(StepValue(step, "object"));
            using FnTwo = void(__fastcall*)(void*, void*, unsigned int, unsigned int);
            const auto fn = RemoteServerExport<FnTwo>(report == "launch_complete" ? "?LaunchComplete@IServerImpl@@UAEXII@Z"
                                                                                : "?JumpInComplete@IServerImpl@@UAEXII@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, a, b);
            }
        }
        std::snprintf(detail, sizeof(detail), "\"a\":%u,\"b\":%u,\"c\":%u", a, b, c);
    } else if (report == "hull_status") {
        const float value = ReportFloat(StepValue(step, "value", "1"));
        using FnHull = void(__fastcall*)(void*, void*, float, unsigned int);
        const auto fn = RemoteServerExport<FnHull>("?ReqHullStatus@IServerImpl@@UAEXMI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, value, session);
        }
        std::snprintf(detail, sizeof(detail), "\"value\":%.3f", value);
    } else if (report == "ship_arch") {
        const unsigned int arch = ReportId(StepValue(step, "arch"));
        using FnArch = void(__fastcall*)(void*, void*, unsigned int, unsigned int);
        const auto fn = RemoteServerExport<FnArch>("?ReqShipArch@IServerImpl@@UAEXII@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, arch, session);
        }
        std::snprintf(detail, sizeof(detail), "\"arch\":%u", arch);
    } else if (report == "equipment") {
        // A list with one item, built with Common.dll's EquipDesc and EquipDescList.
        const unsigned int arch = ReportId(StepValue(step, "arch"));
        const int amount = std::atoi(StepValue(step, "amount", "1").c_str());
        const HMODULE common = GetModuleHandleA("common.dll");
        const auto descInit = reinterpret_cast<void(__fastcall*)(void*, void*)>(
            FindExport(common, "??0EquipDesc@@QAE@XZ"));
        const auto setArch = reinterpret_cast<void(__fastcall*)(void*, void*, unsigned int)>(
            FindExport(common, "?SetArchID@EquipDesc@@QAEXI@Z"));
        const auto setCount = reinterpret_cast<void(__fastcall*)(void*, void*, int)>(
            FindExport(common, "?SetCount@EquipDesc@@QAEXH@Z"));
        const auto listInit = reinterpret_cast<void(__fastcall*)(void*, void*)>(
            FindExport(common, "??0EquipDescList@@QAE@XZ"));
        const auto listAdd = reinterpret_cast<int(__fastcall*)(void*, void*, const void*, bool)>(
            FindExport(common, "?AddEquipmentItem@EquipDescList@@QAEHABUEquipDesc@@_N@Z"));
        const auto listFree = reinterpret_cast<void(__fastcall*)(void*, void*)>(
            FindExport(common, "??1EquipDescList@@QAE@XZ"));
        const auto fn = RemoteServerExport<FnInfoSession>("?ReqEquipment@IServerImpl@@UAEXABVEquipDescList@@I@Z");
        if (descInit != nullptr && setArch != nullptr && setCount != nullptr && listInit != nullptr &&
            listAdd != nullptr && listFree != nullptr && fn != nullptr) {
            alignas(8) unsigned char desc[128] = {};
            alignas(8) unsigned char list[64] = {};
            descInit(desc, nullptr);
            setArch(desc, nullptr, arch);
            setCount(desc, nullptr, amount);
            listInit(list, nullptr);
            listAdd(list, nullptr, desc, false);
            for (int i = 0; i < count; ++i) {
                fn(server, nullptr, list, session);
            }
            listFree(list, nullptr);
        } else {
            known = false;
        }
        std::snprintf(detail, sizeof(detail), "\"arch\":%u,\"amount\":%d", arch, amount);
    } else if (report == "add_item") {
        const unsigned int arch = ReportId(StepValue(step, "arch"));
        const std::string hardpoint = Trim(StepValue(step, "hardpoint"));
        const int amount = std::atoi(StepValue(step, "amount", "1").c_str());
        const float health = ReportFloat(StepValue(step, "health", "1"));
        const bool mounted = std::atoi(StepValue(step, "mounted", "0").c_str()) != 0;
        // The decomp's parameter is bool, the original's unsigned char; both pass one byte.
        using FnAdd = void(__fastcall*)(void*, void*, unsigned int, const char*, int, float, bool, unsigned int);
        auto fn = RemoteServerExport<FnAdd>("?ReqAddItem@IServerImpl@@UAEXIPBDHM_NI@Z");
        if (fn == nullptr) {
            fn = RemoteServerExport<FnAdd>("?ReqAddItem@IServerImpl@@UAEXIPBDHMEI@Z");
        }
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, arch, hardpoint.c_str(), amount, health, mounted, session);
        }
        std::snprintf(detail, sizeof(detail), "\"arch\":%u,\"hardpoint\":\"%s\",\"amount\":%d", arch,
                      JsonEscape(hardpoint).c_str(), amount);
    } else if (report == "remove_item") {
        const unsigned short equip = static_cast<unsigned short>(ReportId(StepValue(step, "equip")));
        const int amount = std::atoi(StepValue(step, "amount", "1").c_str());
        using FnRemove = void(__fastcall*)(void*, void*, unsigned short, int, unsigned int);
        const auto fn = RemoteServerExport<FnRemove>("?ReqRemoveItem@IServerImpl@@UAEXGHI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, equip, amount, session);
        }
        std::snprintf(detail, sizeof(detail), "\"equip\":%u,\"amount\":%d", equip, amount);
    } else if (report == "set_cash" || report == "change_cash") {
        const int value = std::atoi(StepValue(step, report == "set_cash" ? "cash" : "delta", "0").c_str());
        using FnCash = void(__fastcall*)(void*, void*, int, unsigned int);
        const auto fn = RemoteServerExport<FnCash>(report == "set_cash" ? "?ReqSetCash@IServerImpl@@UAEXHI@Z"
                                                                       : "?ReqChangeCash@IServerImpl@@UAEXHI@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, value, session);
        }
        std::snprintf(detail, sizeof(detail), "\"value\":%d", value);
    } else if (report == "good_buy" || report == "good_sell") {
        const unsigned int base = ReportId(StepValue(step, "base"));
        const unsigned int good = ReportId(StepValue(step, "good"));
        const unsigned int amount = ReportId(StepValue(step, "amount", "1"));
        if (report == "good_buy") {
            const unsigned int info[4] = {base, 0, good, amount};
            const auto fn = RemoteServerExport<FnInfoSession>("?GFGoodBuy@IServerImpl@@UAEXABUGFGoodBuyInfo@@I@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, info, session);
            }
        } else {
            const unsigned int info[3] = {base, good, amount};
            const auto fn = RemoteServerExport<FnInfoSession>("?GFGoodSell@IServerImpl@@UAEXABUGFGoodSellInfo@@I@Z");
            for (int i = 0; fn != nullptr && i < count; ++i) {
                fn(server, nullptr, info, session);
            }
        }
        std::snprintf(detail, sizeof(detail), "\"base\":%u,\"good\":%u,\"amount\":%u", base, good, amount);
    } else if (report == "dock") {
        const unsigned int base = ReportId(StepValue(step, "base"));
        using FnDock = void(__fastcall*)(void*, void*, const unsigned int*, const unsigned int*);
        const auto fn = RemoteServerExport<FnDock>("?Dock@IServerImpl@@UAEXABI0@Z");
        for (int i = 0; fn != nullptr && i < count; ++i) {
            fn(server, nullptr, &base, &session);
        }
        std::snprintf(detail, sizeof(detail), "\"base\":%u", base);
    } else {
        known = false;
    }
    WriteLogLine("\"event\":\"client_report\",\"report\":\"" + JsonEscape(report) + "\",\"ok\":" +
                 (known ? "true" : "false") + ",\"count\":" + std::to_string(count) + ",\"session\":" +
                 std::to_string(session) + (detail[0] != '\0' ? std::string(",") + detail : std::string()) +
                 ",\"step\":" + std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
    if (known) {
        CountGameEvent("client_report");
        CountGameEvent("client_report." + report);
    }
}

// ids_text: the texts of string ids as the client finds them. The modules are the resource DLLs
// the client has loaded, in the order of its list (the high word of an id indexes it), and each
// text is read as
// GetIDsStringWWithRawFallback reads it: the string table entry, else the resource of type 23
// with the same number. Logs `ids_text` per id with `module` (index), `kind` (`string`, `html`,
// `none`), `length` and `text` (UTF-8, cut at 2000 characters); counts `ids_text.empty` for each
// id with no text.
void RunIdsTextStep(const ProbeStep& step) {
    // The client's list: resources.dll (WinMain), then the DLL lines of freelancer.ini's
    // [Resources] in their order; a DLL that is not loaded keeps its index with no module.
    static std::vector<std::string> s_ModuleNames;
    static bool s_Resolved = false;
    if (!s_Resolved) {
        s_Resolved = true;
        s_ModuleNames.push_back("resources.dll");
        std::ifstream ini(GetExeDir() + "\\freelancer.ini");
        std::string line;
        bool inResources = false;
        while (std::getline(ini, line)) {
            const std::string trimmed = Trim(line.substr(0, line.find(';')));
            if (!trimmed.empty() && trimmed[0] == '[') {
                inResources = ToLower(trimmed) == "[resources]";
                continue;
            }
            const size_t eq = trimmed.find('=');
            if (inResources && eq != std::string::npos && ToLower(Trim(trimmed.substr(0, eq))) == "dll") {
                s_ModuleNames.push_back(Trim(trimmed.substr(eq + 1)));
            }
        }
        std::string names;
        for (const std::string& name : s_ModuleNames) {
            names += (names.empty() ? "\"" : ",\"") + JsonEscape(name) + "\"";
        }
        WriteLogLine("\"event\":\"ids_text_access\",\"modules\":[" + names + "]");
    }
    std::vector<std::string> ids;
    for (const std::string& value : StepValues(step, "ids")) {
        size_t start = 0;
        while (start <= value.size()) {
            const size_t comma = value.find(',', start);
            const std::string part = Trim(value.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
            if (!part.empty()) ids.push_back(part);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
    }
    const size_t moduleCount = s_ModuleNames.size();
    for (const std::string& idText : ids) {
        const unsigned int id = static_cast<unsigned int>(std::strtoul(idText.c_str(), nullptr, 0));
        const unsigned int index = id >> 16;
        const unsigned int local = id & 0xffff;
        HMODULE module = index < moduleCount ? GetModuleHandleA(s_ModuleNames[index].c_str()) : nullptr;
        std::wstring text;
        std::string kind = "none";
        if (module != nullptr) {
            HRSRC info = FindResourceExA(module, MAKEINTRESOURCEA(6), MAKEINTRESOURCEA((local >> 4) + 1), 0);
            const unsigned short* cursor = info != nullptr
                ? static_cast<const unsigned short*>(LockResource(LoadResource(module, info))) : nullptr;
            if (cursor != nullptr) {
                for (unsigned int entry = local & 0xf; entry != 0; --entry) cursor += cursor[0] + 1;
                if (cursor[0] != 0) {
                    text.assign(reinterpret_cast<const wchar_t*>(cursor + 1), cursor[0]);
                    kind = "string";
                }
            }
            if (text.empty()) {
                HRSRC raw = FindResourceExA(module, MAKEINTRESOURCEA(0x17), MAKEINTRESOURCEA(local), 0);
                if (raw != nullptr) {
                    const wchar_t* data = static_cast<const wchar_t*>(LockResource(LoadResource(module, raw)));
                    const DWORD words = SizeofResource(module, raw) / 2;
                    if (data != nullptr && words != 0) {
                        text.assign(data, words);
                        kind = "html";
                    }
                }
            }
        }
        const size_t length = text.size();
        if (text.size() > 2000) text.resize(2000);
        char moduleFile[MAX_PATH] = {};
        if (module != nullptr) GetModuleFileNameA(module, moduleFile, MAX_PATH);
        const char* moduleName = std::strrchr(moduleFile, '\\');
        moduleName = moduleName != nullptr ? moduleName + 1 : moduleFile;
        WriteLogLine("\"event\":\"ids_text\",\"id\":" + std::to_string(id) + ",\"module\":" + std::to_string(index) +
                     ",\"module_count\":" + std::to_string(moduleCount) + ",\"module_file\":\"" + JsonEscape(moduleName) +
                     "\",\"module_loaded\":" + (module != nullptr ? "true" : "false") + ",\"kind\":\"" + kind +
                     "\",\"length\":" + std::to_string(length) + ",\"text\":\"" + JsonEscape(WideToUtf8(text.c_str())) +
                     "\",\"step\":" + std::to_string(step.order) + ",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent("ids_text");
        if (length == 0) CountGameEvent("ids_text.empty");
    }
}

// nav_zones: the zone shading the nav map built last (CNNNavMap::m_ShadeVertices, {x, y, z, ARGB}):
// its vertices by colour. A sphere or ellipsoid has 17 vertices, a box 4, a cylinder 38.
// The probe is built with the game's _ITERATOR_DEBUG_LEVEL, so its std::vector has the same layout.
struct ShadeVertex {
    float x, y, z;
    unsigned int argb;
};

void RunNavZonesStep(const ProbeStep& step) {
    ResolveWin3DAccess();
    int green = 0;
    int red = 0;
    int white = 0;
    int other = 0;
    bool ok = false;
    std::vector<RegistryControl> controls;
    if (g_Win3D.navShadeVerticesOffset >= 0 && CollectRegistryControls(controls)) {
        for (const RegistryControl& rc : controls) {
            if (!RttiHasBase(rc.info.object, ".?AVCNNNavMap@@")) {
                continue;
            }
            const auto* map = static_cast<const uint8_t*>(rc.info.object);
            const auto& vertices =
                *reinterpret_cast<const std::vector<ShadeVertex>*>(map + g_Win3D.navShadeVerticesOffset);
            const int count = static_cast<int>(vertices.size());
            ok = count <= 6000;
            for (int i = 0; ok && i < count; ++i) {
                const unsigned int argb = vertices[i].argb;
                const unsigned int r = (argb >> 16) & 0xff;
                const unsigned int g = (argb >> 8) & 0xff;
                const unsigned int b = argb & 0xff;
                if (r == g && g == b) {
                    ++white;
                } else if (g > r && g > b) {
                    ++green;
                } else if (r > g && r > b) {
                    ++red;
                } else {
                    ++other;
                }
            }
            break;
        }
    }
    WriteLogLine("\"event\":\"nav_zones\",\"step\":" + std::to_string(step.order) + ",\"ok\":" +
                 (ok ? "true" : "false") + ",\"green\":" + std::to_string(green) + ",\"red\":" +
                 std::to_string(red) + ",\"white\":" + std::to_string(white) + ",\"other\":" +
                 std::to_string(other));
}

// The collision groups of the solar in this process: all in its list, and those not destroyed;
// -1 without the object.
void ReadSolarGroups(unsigned int id, int& total, int& living) {
    constexpr unsigned int CLASS_SOLAR = 0x303;  // CObject::CLASS_SOLAR
    total = -1;
    living = -1;
    const HMODULE common = GetModuleHandleA("common.dll");
    const auto find = reinterpret_cast<void*(__cdecl*)(const unsigned int&, unsigned int)>(
        FindExport(common, "?Find@CObject@@SAPAU1@ABIW4Class@1@@Z"));
    const auto release = reinterpret_cast<unsigned int(__fastcall*)(void*, void*)>(
        FindExport(common, "?Release@CObject@@QAEIXZ"));
    const auto groups = reinterpret_cast<const void*(__fastcall*)(const void*, void*)>(
        FindExport(common, "?GetArchGroups@CEqObj@@QBEABVArchGroupManager@@XZ"));
    const auto size = reinterpret_cast<int(__fastcall*)(const void*, void*)>(
        FindExport(common, "?Size@ArchGroupManager@@QBEHXZ"));
    const auto numLiving = reinterpret_cast<int(__fastcall*)(const void*, void*)>(
        FindExport(common, "?NumLiving@ArchGroupManager@@QBEHXZ"));
    if (find == nullptr || release == nullptr || groups == nullptr || size == nullptr ||
        numLiving == nullptr) {
        return;
    }
    void* const object = find(id, CLASS_SOLAR);
    if (object == nullptr) {
        return;
    }
    const void* const manager = groups(object, nullptr);
    total = size(manager, nullptr);
    living = numLiving(manager, nullptr);
    release(object, nullptr);  // Find adds a reference
}

// client_solar, solar = <nickname>: whether this process has the solar's object (`object`), its
// collision groups (`groups`, `groups_living`), and its marker on the open nav map (`map`: shown,
// hidden or none, none also without a map).
void RunClientSolarStep(const ProbeStep& step) {
    ResolveWin3DAccess();
    const std::string solar = StepValue(step, "solar");
    const auto createId = reinterpret_cast<FnCreateIdProbe>(
        FindExport(GetModuleHandleA("common.dll"), "?CreateID@@YAIPBD@Z"));
    const unsigned int id = createId != nullptr ? createId(solar.c_str()) : 0;
    const bool object = FindClientObject(id) != nullptr;
    int groups = -1;
    int groupsLiving = -1;
    ReadSolarGroups(id, groups, groupsLiving);
    std::string map = "none";
    std::vector<RegistryControl> controls;
    const bool known = g_Win3D.navItemsOffset >= 0 && g_Win3D.navItemIdOffset >= 0 && g_Win3D.navItemShownOffset >= 0;
    if (known && CollectRegistryControls(controls)) {
        for (const RegistryControl& rc : controls) {
            if (!RttiHasBase(rc.info.object, ".?AVCNNNavMap@@")) {
                continue;
            }
            const auto* navMap = static_cast<const uint8_t*>(rc.info.object);
            const auto& items =
                *reinterpret_cast<const std::list<const uint8_t*>*>(navMap + g_Win3D.navItemsOffset);
            for (const uint8_t* const item : items) {
                if (*reinterpret_cast<const unsigned int*>(item + g_Win3D.navItemIdOffset) == id) {
                    map = item[g_Win3D.navItemShownOffset] != 0 ? "shown" : "hidden";
                }
            }
            break;
        }
    }
    WriteLogLine("\"event\":\"client_solar\",\"step\":" + std::to_string(step.order) + ",\"ok\":" +
                 (known && id != 0 ? "true" : "false") + ",\"solar\":\"" + JsonEscape(solar) + "\",\"object\":" +
                 (object ? "true" : "false") + ",\"groups\":" + std::to_string(groups) + ",\"groups_living\":" +
                 std::to_string(groupsLiving) + ",\"map\":\"" + map + "\"");
}

// Every frame on the game thread: the camera hook, the light count line.
ULONGLONG g_LightLineMs = 0;

}  // namespace

// Client role, every frame: keeps the position-report hook on the client's server object.
void ClientReportTick() {
    if (g_ProbeRole != "client" || g_RemoteServer.slot < 0) {
        return;
    }
    ResolveClientReportAccess();
    if (g_ClientReport.server != nullptr) {
        KeepRemoteObjUpdateHooked(*g_ClientReport.server);
    }
}

void RunSceneStep(const ProbeStep& step) {
    if (step.sceneAction == "client_report") {
        RunClientReport(step);
        return;
    }
    if (step.sceneAction == "window") {
        RunWindowStep(step);
        return;
    }
    const std::string action = step.sceneAction;
    if (action == "camera") {
        SceneCameraSpec c;
        c.mode = ToLower(StepValue(step, "mode", "game"));
        c.target = StepValue(step, "target");
        c.hasCenter = ParseTriple(StepValue(step, "center"), c.center);
        c.radius = std::atof(StepValue(step, "radius", "30000").c_str());
        ParseTriple(StepValue(step, "pos"), c.pos);
        ParseTriple(StepValue(step, "look_at"), c.lookAt);
        ParseTriple(StepValue(step, "velocity"), c.velocity);
        c.distance = std::atof(StepValue(step, "distance", "60").c_str());
        c.yaw = std::atof(StepValue(step, "yaw", "0").c_str());
        c.pitch = std::atof(StepValue(step, "pitch", "15").c_str());
        c.spin = std::atof(StepValue(step, "spin", "0").c_str());
        c.height = std::atof(StepValue(step, "height", "15").c_str());
        c.fov = std::atof(StepValue(step, "fov", "0").c_str());
        c.startMs = ProbeClockMs();
        c.targetFrame = ToLower(StepValue(step, "frame", "world")) == "target";
        // lock_target = true: the object the target names now (nearest:ship) stays the target.
        if (ToLower(StepValue(step, "lock_target", "false")) == "true" && !c.target.empty()) {
            const unsigned int id = SceneObjectOf(c.target);
            if (id != 0) {
                c.target = "obj:" + std::to_string(id);
            }
        }
        if (c.mode == "overview" && !c.hasCenter && c.target.empty()) {
            c.target = "player";
        }
        g_SceneCamera = c;
        PatchActiveCamera();
        char msg[300];
        std::snprintf(msg, sizeof(msg), "\"event\":\"camera\",\"step\":%d,\"mode\":\"%s\",\"target\":\"%s\",\"ok\":%s,\"frame\":%d",
                      step.order, JsonEscape(c.mode).c_str(), JsonEscape(c.target).c_str(),
                      g_SceneAccess.ok ? "true" : "false", g_TotalFrames);
        WriteLogLine(msg);
        return;
    }
    if (action == "marker") {
        const std::string clear = StepValue(step, "clear");
        if (!clear.empty()) {
            auto& markers = g_SceneAnnotations.markers;
            if (ToLower(clear) == "true" || clear == "all") {
                markers.clear();
            } else {
                markers.erase(std::remove_if(markers.begin(), markers.end(),
                                             [&](const SceneMarker& m) { return m.id == clear; }),
                              markers.end());
            }
            WriteLogLine("\"event\":\"marker\",\"step\":" + std::to_string(step.order) + ",\"cleared\":\"" +
                         JsonEscape(clear) + "\"");
            return;
        }
        SceneMarker m;
        m.kind = ToLower(StepValue(step, "kind", "box"));
        m.id = StepValue(step, "id", m.kind + std::to_string(step.order));
        m.at = StepValue(step, "at");
        m.to = StepValue(step, "to");
        m.text = StepValue(step, "label");
        m.color = ParseSceneColor(StepValue(step, "color"), m.color);
        m.size = std::atoi(StepValue(step, "size", m.kind == "box" ? "14" : "18").c_str());
        m.radius = std::atof(StepValue(step, "radius", "0").c_str());
        m.labels = ToLower(StepValue(step, "labels", "false")) == "true";
        m.hardpoints = SplitCommaList(StepValue(step, "hardpoints"));
        m.control = StepValue(step, "control");
        m.types = SplitCommaList(StepValue(step, "types"));
        m.scaled = ToLower(StepValue(step, "scaled", "false")) == "true";
        m.fresh = ToLower(StepValue(step, "fresh", "false")) == "true";
        m.picks = ToLower(StepValue(step, "picks", "false")) == "true";
        m.freshColor = ParseSceneColor(StepValue(step, "fresh_color"), m.freshColor);
        m.alertColor = ParseSceneColor(StepValue(step, "alert_color"), m.alertColor);
        m.labelNames = ToLower(StepValue(step, "labels", "false")) == "name";
        m.labelMode = ToLower(StepValue(step, "labels", "false"));
        if (m.labelMode != "type" && m.labelMode != "faction_type") {
            m.labelMode.clear();
        }
        m.labels = m.labels || m.labelNames || !m.labelMode.empty();
        m.labelsSkip = StepValue(step, "labels_skip");
        m.file = StepValue(step, "file");
        if (m.kind == "surface") {
            m.hardpoints = SplitCommaList(StepValue(step, "only"));
        }
        m.part = StepValue(step, "part", "Root");
        m.player = ToLower(StepValue(step, "player", "false")) == "true";
        m.missing = ToLower(StepValue(step, "missing", "false")) == "true";
        m.lines = ToLower(StepValue(step, "lines", "false")) == "true";
        m.filter = StepValue(step, "filter");
        for (const auto& kv : step.rawKeys) {
            if (kv.first.rfind("color_", 0) == 0 && kv.first != "color_by") {
                m.keyColors[kv.first.substr(6)] = ParseSceneColor(kv.second, RGB(255, 255, 255));
            }
        }
        for (const std::string& kindName : SplitCommaList(ToLower(StepValue(step, "dashed")))) {
            m.dashed.insert(kindName);
        }
        m.numbers = ToLower(StepValue(step, "numbers"));
        m.fill = std::atof(StepValue(step, "fill", "0").c_str());
        m.width = std::atoi(StepValue(step, "width", "2").c_str());
        m.colorBy = ToLower(StepValue(step, "color_by"));
        m.newSeconds = std::atof(StepValue(step, "new_seconds", "0").c_str());
        m.newColor = ParseSceneColor(StepValue(step, "new_color"), m.newColor);
        m.dim = std::atof(StepValue(step, "dim", "0.4").c_str());
        m.feather = std::atof(StepValue(step, "feather", "40").c_str());
        m.setMs = ProbeClockMs();
        if (m.kind == "camera_track") {
            m.tickSeconds = std::atoi(StepValue(step, "tick_seconds", "0").c_str());
        }
        if (m.kind == "npc_route" && !IsMultiplayerClient()) {
            m.npcId = SceneObjectOf(m.at);
        }
        if (m.kind == "track") {
            g_PlayerTrackOn = true;
        }
        if (m.fresh) {
            for (unsigned int id : SceneScan(0x7f0000u)) {
                m.baseline.insert(id);
            }
        }
        const std::string offset = StepValue(step, "offset");
        if (!offset.empty()) {
            std::sscanf(offset.c_str(), "%d , %d", &m.offsetX, &m.offsetY);
        }
        auto& markers = g_SceneAnnotations.markers;
        markers.erase(std::remove_if(markers.begin(), markers.end(), [&](const SceneMarker& old) { return old.id == m.id; }),
                      markers.end());
        markers.push_back(m);
        // The view the markers are projected with is recorded by the camera hook.
        PatchActiveCamera();
        // The world point of `at` when the marker is set (`pos`), for measurements against a hardpoint.
        std::string atPos;
        double atPoint[3] = {};
        if (!m.at.empty() && ScenePoint(m.at, atPoint)) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), ",\"pos\":[%.2f,%.2f,%.2f]", atPoint[0], atPoint[1], atPoint[2]);
            atPos = buf;
        }
        WriteLogLine("\"event\":\"marker\",\"step\":" + std::to_string(step.order) + ",\"id\":\"" + JsonEscape(m.id) +
                     "\",\"kind\":\"" + JsonEscape(m.kind) + "\",\"at\":\"" + JsonEscape(m.at) + "\"" + atPos);
        return;
    }
    if (action == "annotate") {
        SceneAnnotations& a = g_SceneAnnotations;
        if (ToLower(StepValue(step, "clear")) == "true") {
            a.title.clear();
            a.caption.clear();
            a.legend.clear();
        }
        const std::string title = StepValue(step, "title", "\x01");
        if (title != "\x01") a.title = title;
        const std::string caption = StepValue(step, "caption", "\x01");
        if (caption != "\x01") a.caption = caption;
        const std::vector<std::string> legend = StepValues(step, "legend");
        if (!legend.empty()) {
            a.legend.clear();
            for (const std::string& entry : legend) {
                const size_t colon = entry.find(':');
                if (colon == std::string::npos) continue;
                a.legend.push_back({ParseSceneColor(entry.substr(0, colon), RGB(255, 255, 255)), Trim(entry.substr(colon + 1))});
            }
        }
        a.scaleBar = ToLower(StepValue(step, "scale_bar", a.scaleBar ? "true" : "false")) == "true";
        a.margin = ToLower(StepValue(step, "margin", a.margin ? "true" : "false")) == "true";
        WriteLogLine("\"event\":\"annotate\",\"step\":" + std::to_string(step.order) + ",\"title\":\"" +
                     JsonEscape(a.title) + "\",\"legend\":" + std::to_string(a.legend.size()));
        return;
    }
    if (action == "receive_delay") {
        // ms = <n> (a multiplayer client): from now on every received message reaches the game
        // that much later (receive_delay_ms). A message is never handed on before one that came
        // earlier: with a shorter delay than before, the ones still waiting go first.
        const int ms = std::atoi(StepValue(step, "ms", "0").c_str());
        g_Config.receiveDelayMs = ms > 0 ? ms : 0;
        WriteLogLine("\"event\":\"receive_delay_step\",\"step\":" + std::to_string(step.order) + ",\"ms\":" +
                     std::to_string(g_Config.receiveDelayMs));
        return;
    }
    if (action == "interface") {
        // hide = true: the game's options [INTERFACE] (the interface windows and texts), HUD and
        // DRAW MOUSE off from the next frame on, the values before kept; hide = false puts them
        // back. The game's picture then has no corner panels, bars, texts or cursor.
        static const int kOptionIndices[3] = {0x06, 0x0a, 0x0e};
        static int s_SavedOptions[3] = {1, 1, 1};
        static bool s_Hidden = false;
        ResolveGameState();
        int* options = g_GameState.displayOptions;
        const bool hide = ToLower(StepValue(step, "hide", "true")) == "true";
        bool ok = options != nullptr;
        if (ok && hide && !s_Hidden) {
            for (int i = 0; i < 3; ++i) {
                s_SavedOptions[i] = options[kOptionIndices[i]];
                options[kOptionIndices[i]] = 0;
            }
            s_Hidden = true;
        } else if (ok && !hide && s_Hidden) {
            for (int i = 0; i < 3; ++i) options[kOptionIndices[i]] = s_SavedOptions[i];
            s_Hidden = false;
        }
        WriteLogLine("\"event\":\"interface\",\"step\":" + std::to_string(step.order) + ",\"hide\":" +
                     (hide ? "true" : "false") + ",\"ok\":" + (ok ? "true" : "false") + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        return;
    }
    if (action == "pair") {
        RunPairStep(step);
        return;
    }
    if (action == "player_stats") {
        // hold = true | false (a multiplayer client): whether the game's requests for the player
        // stats are kept from the server from now on (hold_player_stats).
        g_Config.holdPlayerStats = ToLower(StepValue(step, "hold", "false")) == "true";
        WriteLogLine("\"event\":\"player_stats_step\",\"step\":" + std::to_string(step.order) + ",\"hold\":" +
                     (g_Config.holdPlayerStats ? "true" : "false"));
        return;
    }
    if (action == "nav_zones") {
        RunNavZonesStep(step);
        return;
    }
    if (action == "client_solar") {
        RunClientSolarStep(step);
        return;
    }
    if (action == "ids_text") {
        RunIdsTextStep(step);
        return;
    }
    if (action == "server_window") {
        RunServerWindowStep(step);
        return;
    }
    if (action == "pop_sphere") {
        HMODULE content = GetModuleHandleA("content.dll");
        if (content != nullptr) {
            ResolvePopSpheres(content);
        }
        const PopSphereAccess& p = g_PopSpheres;
        // A remove without pos takes the sphere the probe added last for the system.
        static std::map<unsigned int, std::array<double, 4>> added;
        const std::string mode = ToLower(StepValue(step, "mode", "add"));
        const std::string systemName = StepValue(step, "system");
        unsigned int system = ScenePlayerSystem();
        if (!systemName.empty()) {
            const FnCreateId createId = SceneCreateId();
            system = createId != nullptr ? createId(systemName.c_str()) : 0;
        }
        double pos[3] = {};
        float radius = static_cast<float>(std::atof(StepValue(step, "radius", "10000").c_str()));
        bool havePos = false;
        const auto last = added.find(system);
        if (mode == "remove" && StepValue(step, "pos").empty() && last != added.end()) {
            pos[0] = last->second[0];
            pos[1] = last->second[1];
            pos[2] = last->second[2];
            if (StepValue(step, "radius").empty()) {
                radius = static_cast<float>(last->second[3]);
            }
            havePos = true;
        } else {
            havePos = ScenePoint(StepValue(step, "pos", "player"), pos);
        }
        if (mode == "add" && havePos) {
            added[system] = {static_cast<float>(pos[0]), static_cast<float>(pos[1]), static_cast<float>(pos[2]), radius};
        }
        bool ok = false;
        if (havePos) {
            ok = PopSphereChange(mode != "remove", system, static_cast<float>(pos[0]), static_cast<float>(pos[1]),
                                 static_cast<float>(pos[2]), radius);
        }
        static PopSphere spheres[256];
        int count = 0;
        ReadPopSpheresGuarded(spheres, 256, count);
        std::string list;
        for (int i = 0; i < count && i < 8; ++i) {
            char item[120];
            std::snprintf(item, sizeof(item), "%s[%.0f,%.0f,%.0f,%.0f,%u]", i == 0 ? "" : ",", spheres[i].x, spheres[i].y,
                          spheres[i].z, spheres[i].radius, spheres[i].system);
            list += item;
        }
        WriteLogLine("\"event\":\"pop_sphere_list\",\"step\":" + std::to_string(step.order) + ",\"spheres\":[" + list + "]");
        char msg[400];
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"pop_sphere\",\"step\":%d,\"mode\":\"%s\",\"ok\":%s,\"system\":\"%s\",\"system_id\":%u,"
                      "\"system_param\":%s,\"call\":\"%s\",\"pos\":[%.0f,%.0f,%.0f],\"radius\":%.0f,\"spheres\":%d,\"frame\":%d",
                      step.order, JsonEscape(mode).c_str(), ok ? "true" : "false", JsonEscape(systemName).c_str(), system,
                      p.params == 5 ? "true" : "false", PopSphereCallName(g_PopSphereCall), pos[0], pos[1], pos[2],
                      radius, count, g_TotalFrames);
        WriteGameEvent(msg);
        CountGameEvent("pop_sphere");
        return;
    }
}

void SceneTick() {
    if (g_ProbeRole == "server") {
        return;
    }
    if (g_SceneCamera.mode != "game") {
        PatchActiveCamera();
    }
    SceneTrackTick();
    if (g_Config.lightCount) {
        const ULONGLONG now = ProbeClockMs();
        if (g_LightLineMs == 0) {
            g_LightLineMs = now;
        }
        if (now - g_LightLineMs >= 1000) {
            g_LightLineMs = now;
            char msg[160];
            std::snprintf(msg, sizeof(msg), "\"event\":\"light_count\",\"max_on\":%d,\"draws\":%d,\"frame\":%d",
                          g_LightsMaxSinceLine, g_LightDraws, g_TotalFrames);
            WriteLogLine(msg);
            g_LightsMaxSinceLine = 0;
            g_LightDraws = 0;
        }
    }
}

}  // namespace probe
