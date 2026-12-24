// client_state.cpp -- Client state read as data (freelancer.pdb).

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Client state read as data (freelancer.pdb)
// ---------------------------------------------------------------------------
namespace {

// A data member of a type (base classes included): its offset, its type and the type's size.
long PdbMemberInfo(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* member, ULONG* memberType,
                   ULONG64* memberSize, int depth) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag);
        if (tag == kSymTagData) {
            WCHAR* name = nullptr;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || !name) {
                continue;
            }
            const bool match = std::wcscmp(name, member) == 0;
            LocalFree(name);
            DWORD offset = 0;
            if (!match || !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &offset)) {
                continue;
            }
            ULONG type = 0;
            ULONG64 size = 0;
            SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &type);
            SymGetTypeInfo(symHandle, modBase, type, TI_GET_LENGTH, &size);
            if (memberType != nullptr) *memberType = type;
            if (memberSize != nullptr) *memberSize = size;
            return static_cast<long>(offset);
        }
        if (tag == kSymTagBaseClass && depth < 8) {
            ULONG baseType = 0;
            DWORD baseOffset = 0;
            if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
                !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
                continue;
            }
            const long inner = PdbMemberInfo(symHandle, modBase, baseType, member, memberType, memberSize, depth + 1);
            if (inner >= 0) {
                return static_cast<long>(baseOffset) + inner;
            }
        }
    }
    return -1;
}

// The type a pointer type points to (0 when the type is no pointer).
ULONG PdbPointee(HANDLE symHandle, DWORD64 modBase, ULONG pointerType) {
    DWORD tag = 0;
    ULONG pointee = 0;
    if (SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_SYMTAG, &tag) && tag == 14 /* SymTagPointerType */ &&
        SymGetTypeInfo(symHandle, modBase, pointerType, TI_GET_TYPEID, &pointee)) {
        return pointee;
    }
    return 0;
}

// The offset of base class `baseName` (direct or indirect) within a type; -1 when it is none.
long PdbBaseOffset(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* baseName, int depth) {
    DWORD count = 0;
    if (depth > 8 || !SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        ULONG baseType = 0;
        DWORD baseOffset = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != kSymTagBaseClass ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_TYPEID, &baseType) ||
            !SymGetTypeInfo(symHandle, modBase, child, TI_GET_OFFSET, &baseOffset)) {
            continue;
        }
        WCHAR* name = nullptr;
        bool match = false;
        if (SymGetTypeInfo(symHandle, modBase, baseType, TI_GET_SYMNAME, &name) && name != nullptr) {
            match = std::wcscmp(name, baseName) == 0;
            LocalFree(name);
        }
        if (match) {
            return static_cast<long>(baseOffset);
        }
        const long inner = PdbBaseOffset(symHandle, modBase, baseType, baseName, depth + 1);
        if (inner >= 0) {
            return static_cast<long>(baseOffset) + inner;
        }
    }
    return -1;
}

// The vtable slot of a virtual member function of a type (its first declaration); -1 when absent.
long PdbVirtualSlot(HANDLE symHandle, DWORD64 modBase, ULONG typeIndex, const wchar_t* function) {
    DWORD count = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_GET_CHILDRENCOUNT, &count) || count == 0) {
        return -1;
    }
    std::vector<char> buffer(sizeof(TI_FINDCHILDREN_PARAMS) + count * sizeof(ULONG));
    auto* params = reinterpret_cast<TI_FINDCHILDREN_PARAMS*>(buffer.data());
    params->Count = count;
    params->Start = 0;
    if (!SymGetTypeInfo(symHandle, modBase, typeIndex, TI_FINDCHILDREN, params)) {
        return -1;
    }
    for (DWORD i = 0; i < count; ++i) {
        const ULONG child = params->ChildId[i];
        DWORD tag = 0;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMTAG, &tag) || tag != 5 /* SymTagFunction */) {
            continue;
        }
        WCHAR* name = nullptr;
        if (!SymGetTypeInfo(symHandle, modBase, child, TI_GET_SYMNAME, &name) || name == nullptr) {
            continue;
        }
        const bool match = std::wcscmp(name, function) == 0;
        LocalFree(name);
        DWORD offset = 0;
        if (match && SymGetTypeInfo(symHandle, modBase, child, TI_GET_VIRTUALBASEOFFSET, &offset)) {
            return static_cast<long>(offset / sizeof(void*));
        }
    }
    return -1;
}

void InstallLoginEnumHook();

HudPick ReadHudPick(const char*& reason) {
    const GameStateAccess& gs = g_GameState;
    reason = "";
    if (gs.nnScreenUp == nullptr) {
        return HudPick::Unknown;
    }
    __try {
        if (*gs.nnScreenUp) {
            reason = "neuronet_screen";
        } else if (*gs.cursorDrawFlag == 0) {
            reason = "cursor_hidden";
        } else if (*gs.serverTickPauseDepth > 0) {
            reason = "server_tick_paused";
        } else if (*gs.locationInTransition) {
            reason = "location_transition";
        } else if ((*gs.playerBase & 0x3fffffffu) != 0) {
            return HudPick::Free;
        } else if (*gs.playerShipWatched == nullptr) {
            reason = "no_player_ship";
        } else {
            return HudPick::Free;
        }
        return HudPick::Blocked;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return HudPick::Unknown;
    }
}

// The answers to the client's host enumeration. g_LoginMgr is a static object of freelancer.exe:
// its CDPClient base creates and initializes its IDirectPlay8Client before the probe is loaded, so
// its message handler is not the probe's (HookDpnMessageHandler sees only the connection of
// RemoteServer.dll). The probe replaces OnAddHost (slot 3 of IDPMsgHandler) in the vtable of
// g_LoginMgr's CDPClient base instead; DALib's CDPClient::DispatchMsgs calls it on the game
// thread for each answer it has queued (IPv4 senders with a session name). Each call is logged
// as `dplay_message` (kind enum_hosts_response, the sender's address) and counted under
// `dplay.enum_hosts_response`.
constexpr size_t kOnAddHostSlot = 3;

using FnOnAddHost = void(__fastcall*)(void* self, void* unused, void* response);

FnOnAddHost g_RealOnAddHost = nullptr;

void __fastcall HookOnAddHost(void* self, void* unused, void* response) {
    // DPNMSG_ENUM_HOSTS_RESPONSE: dwSize, pAddressSender, ...
    void* sender = nullptr;
    if (response != nullptr) {
        ReadDwordsGuarded(static_cast<const uint8_t*>(response) + 4, reinterpret_cast<unsigned int*>(&sender), 1);
    }
    WriteLogLine("\"event\":\"dplay_message\",\"kind\":\"enum_hosts_response\",\"sender\":\"" +
                 JsonEscape(DirectPlayAddressUrl(sender)) + "\",\"frame\":" + std::to_string(g_TotalFrames));
    CountGameEvent("dplay.enum_hosts_response");
    g_RealOnAddHost(self, unused, response);
}

void InstallLoginEnumHook() {
    const GameStateAccess& gs = g_GameState;
    if (gs.loginMgr == nullptr || gs.loginClientBase < 0 || g_RealOnAddHost != nullptr) {
        return;
    }
    ReplaceVtableSlot(gs.loginMgr + gs.loginClientBase, kOnAddHostSlot, reinterpret_cast<void*>(&HookOnAddHost),
                      reinterpret_cast<void**>(&g_RealOnAddHost));
    WriteLogLine(std::string("\"event\":\"login_enum_hook\",\"ok\":") +
                 (g_RealOnAddHost != nullptr ? "true" : "false"));
}

bool ReadAnimationState(AnimationState& out) {
    const GameStateAccess& gs = g_GameState;
    out = AnimationState();
    __try {
        if (gs.scriptManager != nullptr) {
            const uint8_t* head = *reinterpret_cast<const uint8_t* const*>(gs.scriptManager + gs.sequencesOffset);
            const size_t size = *reinterpret_cast<const size_t*>(gs.scriptManager + gs.sequencesOffset + 4);
            const uint8_t* node = head != nullptr ? *reinterpret_cast<const uint8_t* const*>(head) : nullptr;
            for (size_t i = 0; i < size && i < 64 && node != nullptr && node != head; ++i) {
                const uint8_t* sequence = *reinterpret_cast<const uint8_t* const*>(node + 8);
                if (sequence != nullptr && sequence[gs.seqLetterbox] != 0 && sequence[gs.seqActive] != 0) {
                    ++out.letterboxed;
                    if (out.skippable == nullptr && sequence[gs.seqPlaying] != 0 &&
                        (sequence[gs.seqSkippable] != 0 || g_Config.skipAllAnimations)) {
                        out.skippable = sequence;
                    }
                }
                node = *reinterpret_cast<const uint8_t* const*>(node);
            }
        }
        if (gs.roomEntry != nullptr && *gs.roomEntry != nullptr) {
            const uint8_t* runtime =
                *reinterpret_cast<const uint8_t* const*>(static_cast<const uint8_t*>(*gs.roomEntry) + gs.roomRuntimeOffset);
            out.cameraMoving = runtime != nullptr && runtime[gs.cameraMovingOffset] != 0;
        }
        out.menuAnimating = gs.typeSelect != nullptr && gs.typeSelect[gs.typeSelectAnimatingOffset] != 0;
        out.fading = gs.fadeAnimating != nullptr && *gs.fadeAnimating;
        out.known = gs.scriptManager != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadClientBase(unsigned int& baseId) {
    if (g_GameState.playerBase == nullptr) {
        return false;
    }
    __try {
        baseId = *g_GameState.playerBase;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The widescreen shift of a registry object in pixels, the rule of WidescreenHUDShiftPixelsFor
// (Space/HUD/WidescreenHUDShiftScope.cpp): on a surface wider than 4:3 the corner windows are
// drawn and picked half the spare width to the side: HUD_Status and the NeuroNet buttons
// (CNNMainButton) to the right, HUD_Target, HUD_ContactList and the comm window
// (CHUD_Receiver) and the main menu column (CTypeSelect) to the left, the "Version" caption of the
// options menu and the server list to the right; the centred children (SpecialModeText,
// SpecialModeTextCancel, ScaledBackground) keep their place. A NeuroNet button flying to an open panel loses its shift
// on the way, and its panel, once open, has none.
// The share of a NeuroNet object (root is the CNNMainButton): an object in the open button's
// chain loses the shift as the button flies to its panel (none once the move ends), one in the
// closing button's chain gains it back; the rest has the full shift. Without the PDB offsets the
// full shift.
double NeuroNetShare(const void* root, const void* object) {
    if (g_Win3D.nnMainOpenOffset < 0 || g_Win3D.nnMainClosingOffset < 0) {
        return 1.0;
    }
    const auto* main = static_cast<const uint8_t*>(root);
    unsigned int buttons[2] = {};
    if (!ReadDwordsGuarded(main + g_Win3D.nnMainOpenOffset, &buttons[0], 1) ||
        !ReadDwordsGuarded(main + g_Win3D.nnMainClosingOffset, &buttons[1], 1)) {
        return 1.0;
    }
    bool active = false;
    double progress = 1.0;
    if (g_Win3D.nnMainMoverActiveOffset >= 0) {
        active = main[g_Win3D.nnMainMoverActiveOffset] != 0;
        const float elapsed = *reinterpret_cast<const float*>(main + g_Win3D.nnMainMoverElapsedOffset);
        const float duration = *reinterpret_cast<const float*>(main + g_Win3D.nnMainMoverDurationOffset);
        progress = active && duration > 0.0f ? elapsed / duration : 1.0;
    }
    auto chainContains = [&](unsigned int wanted) {
        if (wanted == 0) {
            return false;
        }
        for (const void* walk = object; walk != nullptr && walk != root; walk = Win3DParentOf(walk)) {
            if (reinterpret_cast<uintptr_t>(walk) == wanted) {
                return true;
            }
        }
        return false;
    };
    if (chainContains(buttons[0])) {
        return active ? 1.0 - progress : 0.0;
    }
    if (chainContains(buttons[1])) {
        return active ? progress : 0.0;
    }
    return 1.0;
}

// Escape for a skippable sequence (skip_animations): one press, released two frames later; a
// sequence still playing kSkipRepeatFrames later gets another, at most kSkipMaxPresses.
constexpr int kSkipRepeatFrames = 30;

constexpr int kSkipMaxPresses = 3;

const void* g_SkipTarget = nullptr;

int g_SkipPresses = 0;

int g_RoomSkipPresses = 0;

int g_SkipPressFrame = 0;

bool g_SkipKeyDown = false;

bool g_ClientBaseKnown = false;

unsigned int g_ClientBase = 0;

bool g_ClientLaunched = false;

// The player had a ship in space since the last base change (a single-player run that starts in
// space docks without a launch before).
bool g_ClientShipSeen = false;

}  // namespace

GameStateAccess g_GameState;

// A global's address from the PDB (the name with or without a namespace in front); 0 when absent.
DWORD64 PdbGlobalAddress(HANDLE symHandle, DWORD64 modBase, const char* name, ULONG* typeIndex) {
    PdbGlobalSearch search = {name, 0};
    const std::string mask = std::string("*") + name;
    SymEnumSymbols(symHandle, modBase, mask.c_str(), FindPdbGlobal, &search);
    if (typeIndex != nullptr) {
        *typeIndex = search.typeIndex;
    }
    return search.address;
}

long PdbPointeeMemberOffset(HANDLE symHandle, DWORD64 modBase, ULONG pointerType, const std::string& members) {
    ULONG type = PdbPointee(symHandle, modBase, pointerType);
    long offset = 0;
    size_t start = 0;
    while (type != 0) {
        const size_t dot = members.find('.', start);
        const std::string member = members.substr(start, dot == std::string::npos ? dot : dot - start);
        const long inner =
            PdbMemberInfo(symHandle, modBase, type, std::wstring(member.begin(), member.end()).c_str(), &type, nullptr, 0);
        if (inner < 0) {
            return -1;
        }
        offset += inner;
        if (dot == std::string::npos) {
            return offset;
        }
        start = dot + 1;
    }
    return -1;
}

void ResolveGameState() {
    if (g_GameState.resolved) {
        return;
    }
    g_GameState.resolved = true;
    if (g_OriginalClient) {
        ResolveOriginalGameState();
        InstallLoginEnumHook();
        return;
    }
    HMODULE exe = GetModuleHandleA(nullptr);
    HANDLE symHandle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(0x0F1F1F4F));
    if (!SymInitialize(symHandle, GetExeDir().c_str(), FALSE)) {
        return;
    }
    char path[MAX_PATH] = {};
    GetModuleFileNameA(exe, path, MAX_PATH);
    MODULEINFO info = {};
    K32GetModuleInformation(GetCurrentProcess(), exe, &info, sizeof(info));
    const DWORD64 base = SymLoadModuleEx(symHandle, nullptr, path, nullptr,
                                         static_cast<DWORD64>(reinterpret_cast<uintptr_t>(exe)), info.SizeOfImage,
                                         nullptr, 0);
    GameStateAccess& gs = g_GameState;
    if (base != 0) {
        PdbGlobalSearch manager = {"g_GFScriptManager", 0};
        SymEnumSymbols(symHandle, base, "*g_GFScriptManager", FindPdbGlobal, &manager);
        ULONG listType = 0;
        ULONG64 listSize = 0;
        const long listOffset =
            manager.address != 0
                ? PdbMemberInfo(symHandle, base, manager.typeIndex, L"m_Sequences", &listType, &listSize, 0)
                : -1;
        std::vector<char> symBuffer(sizeof(SYMBOL_INFO) + 256);
        auto* sym = reinterpret_cast<SYMBOL_INFO*>(symBuffer.data());
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (listOffset >= 0 && listSize >= 8 && SymGetTypeFromName(symHandle, base, "GFScriptSequence", sym)) {
            gs.scriptManager = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(manager.address));
            gs.sequencesOffset = listOffset + static_cast<long>(listSize) - 8;  // head, size
            const long settings = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Settings", 0);
            gs.seqPlaying = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Playing", 0);
            gs.seqActive = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_Active", 0);
            if (settings >= 0 && SymGetTypeFromName(symHandle, base, "GFScriptSettings", sym)) {
                gs.seqLetterbox = settings + PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Letterbox", 0);
                gs.seqSkippable = settings + PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Skippable", 0);
            }
        }
        PdbGlobalSearch room = {"s_LocationCurrentRoomEntry", 0};
        SymEnumSymbols(symHandle, base, "*s_LocationCurrentRoomEntry", FindPdbGlobal, &room);
        const ULONG entryType = room.address != 0 ? PdbPointee(symHandle, base, room.typeIndex) : 0;
        ULONG runtimePointer = 0;
        const long runtimeOffset =
            entryType != 0 ? PdbMemberInfo(symHandle, base, entryType, L"Runtime", &runtimePointer, nullptr, 0) : -1;
        const ULONG runtimeType = runtimeOffset >= 0 ? PdbPointee(symHandle, base, runtimePointer) : 0;
        if (runtimeType != 0) {
            gs.roomEntry = reinterpret_cast<void* const*>(static_cast<uintptr_t>(room.address));
            gs.roomRuntimeOffset = runtimeOffset;
            gs.cameraMovingOffset = PdbMemberOffset(symHandle, base, runtimeType, L"m_CameraMoving", 0);
        }
        PdbGlobalSearch typeSelect = {"s_TypeSelect", 0};
        SymEnumSymbols(symHandle, base, "*s_TypeSelect", FindPdbGlobal, &typeSelect);
        if (typeSelect.address != 0) {
            gs.typeSelect = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(typeSelect.address));
            gs.typeSelectAnimatingOffset = PdbMemberOffset(symHandle, base, typeSelect.typeIndex, L"m_Animating", 0);
        }
        PdbGlobalSearch playerBase = {"s_PlayerBaseID", 0};
        SymEnumSymbols(symHandle, base, "*s_PlayerBaseID", FindPdbGlobal, &playerBase);
        gs.playerBase = reinterpret_cast<const unsigned int*>(static_cast<uintptr_t>(playerBase.address));
        PdbGlobalSearch shift = {"WidescreenHUDShiftPixelsFor", 0};
        SymEnumSymbols(symHandle, base, "*WidescreenHUDShiftPixelsFor*", FindPdbGlobal, &shift);
        gs.hudShift = shift.address != 0;
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "CUIFastTable", sym)) {
            ULONG64 vectorSize = 0;
            const long rows = PdbMemberInfo(symHandle, base, sym->TypeIndex, L"m_Rows", nullptr, &vectorSize, 0);
            if (rows >= 0 && vectorSize >= 12) {
                gs.tableRowsOffset = rows + static_cast<long>(vectorSize) - 12;  // first, last, end
            }
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "UIFastTableRow", sym)) {
            SymGetTypeInfo(symHandle, base, sym->TypeIndex, TI_GET_LENGTH, &gs.rowSize);
            gs.rowSelectableOffset = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"Selectable", 0);
        }
        gs.nnScreenUp = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_NNScreenUp")));
        gs.cursorDrawFlag = reinterpret_cast<const unsigned char*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_MouseCursorDrawFlag")));
        gs.serverTickPauseDepth = reinterpret_cast<const int*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_ServerTickPauseDepth")));
        gs.locationInTransition = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_LocationInTransition")));
        gs.playerShipWatched = reinterpret_cast<const uint8_t* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_PlayerShipWatcher")));
        gs.fadeAnimating = reinterpret_cast<const bool*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_FadeAnimating")));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (g_Config.laneTrace && SymGetTypeFromName(symHandle, base, "CClientShipGameobj", sym)) {
            gs.objRWInShip = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"IObjRW", 0);
            gs.laneFlags = PdbMemberOffset(symHandle, base, sym->TypeIndex, L"m_TradeLaneFlags", 0);
        }
        if (SymGetTypeFromName(symHandle, base, "IObjRW", sym)) {
            gs.watchableInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"CWatchable", 0);
            gs.inspectInObjRW = PdbBaseOffset(symHandle, base, sym->TypeIndex, L"IObjInspect", 0);
        }
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        if (SymGetTypeFromName(symHandle, base, "IObjInspect", sym)) {
            gs.getTargetSlot = PdbVirtualSlot(symHandle, base, sym->TypeIndex, L"GetTarget");
            gs.getThrottleSlot = PdbVirtualSlot(symHandle, base, sym->TypeIndex, L"GetThrottle");
        }
        gs.commandFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_HUDCmdMode1Filter")));
        gs.keyFocus = reinterpret_cast<void* const*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "s_KeyFocus")));
        ULONG loginType = 0;
        gs.loginMgr = reinterpret_cast<uint8_t*>(
            static_cast<uintptr_t>(PdbGlobalAddress(symHandle, base, "g_LoginMgr", &loginType)));
        if (gs.loginMgr != nullptr) {
            gs.loginClientBase = PdbBaseOffset(symHandle, base, loginType, L"CDPClient", 0);
        }
        ULONG displayType = 0;
        const DWORD64 display = PdbGlobalAddress(symHandle, base, "g_Display", &displayType);
        const long optionsOffset = display != 0 ? PdbMemberOffset(symHandle, base, displayType, L"Options", 0) : -1;
        if (optionsOffset >= 0) {
            gs.displayOptions = reinterpret_cast<int*>(static_cast<uintptr_t>(display + optionsOffset));
        }
        SymUnloadModule64(symHandle, base);
    }
    SymCleanup(symHandle);
    const bool hudPick = gs.nnScreenUp != nullptr && gs.cursorDrawFlag != nullptr &&
                         gs.serverTickPauseDepth != nullptr && gs.locationInTransition != nullptr &&
                         gs.playerShipWatched != nullptr && gs.playerBase != nullptr;
    if (!hudPick) {
        gs.nnScreenUp = nullptr;
    }
    if (g_ProbeRole == "client") {
        InstallLoginEnumHook();
    }
    const bool scripts = gs.scriptManager != nullptr && gs.seqLetterbox >= 0 && gs.seqSkippable >= 0 &&
                         gs.seqPlaying >= 0 && gs.seqActive >= 0;
    if (!scripts) {
        gs.scriptManager = nullptr;
    }
    if (gs.cameraMovingOffset < 0) {
        gs.roomEntry = nullptr;
    }
    if (gs.typeSelectAnimatingOffset < 0) {
        gs.typeSelect = nullptr;
    }
    char msg[560];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"game_state_access\",\"source\":\"pdb\",\"script_sequences\":%s,\"room_camera\":%s,"
                  "\"main_menu\":%s,\"player_base\":%s,\"table_rows\":%s,\"hud_shift\":%s,\"hud_pick\":%s,"
                  "\"ship_position\":%s,\"target_slot\":%ld,\"login_mgr\":%s,\"fade\":%s,\"display_options\":%s",
                  scripts ? "true" : "false", gs.roomEntry != nullptr ? "true" : "false",
                  gs.typeSelect != nullptr ? "true" : "false", gs.playerBase != nullptr ? "true" : "false",
                  (gs.tableRowsOffset >= 0 && gs.rowSize > 0 && gs.rowSelectableOffset >= 0) ? "true" : "false",
                  gs.hudShift ? "true" : "false", hudPick ? "true" : "false",
                  (gs.playerShipWatched != nullptr && gs.watchableInObjRW >= 0 && gs.inspectInObjRW >= 0) ? "true"
                                                                                                         : "false",
                  gs.getTargetSlot, (gs.loginMgr != nullptr && gs.loginClientBase >= 0) ? "true" : "false",
                  gs.fadeAnimating != nullptr ? "true" : "false", gs.displayOptions != nullptr ? "true" : "false");
    WriteLogLine(msg);
}

// The player's ship position on a client, through the ship object's IObjInspect::GetPosition
// (the first virtual function; thiscall, returns a reference). False without a ship.
bool ReadClientShipPosition(float pos[3]) {
    const GameStateAccess& gs = g_GameState;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0) {
        return false;
    }
    using FnGetPosition = const float*(__fastcall*)(const void* self, void* unused);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getPosition = (*reinterpret_cast<const FnGetPosition* const*>(inspect))[0];
        const float* position = getPosition(inspect, nullptr);
        if (position == nullptr) {
            return false;
        }
        std::memcpy(pos, position, 3 * sizeof(float));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Whether the player's ship on a client has a target (IObjInspect::GetTarget); false without a
// ship or without the slot.
// The throttle of the player's ship on a client (IObjInspect::GetThrottle); false without a ship
// or without the slot. s_PlayerThrottle is only the last value the throttle keys or the wheel set.
bool ReadClientShipThrottle(float& throttle) {
    const GameStateAccess& gs = g_GameState;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0 ||
        gs.getThrottleSlot < 0) {
        return false;
    }
    using FnGetThrottle = int(__fastcall*)(const void* self, void* unused, float* out);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getThrottle = (*reinterpret_cast<const FnGetThrottle* const*>(inspect))[gs.getThrottleSlot];
        float value = 0.0f;
        getThrottle(inspect, nullptr, &value);
        throttle = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadClientShipTarget(bool& hasTarget) {
    const GameStateAccess& gs = g_GameState;
    hasTarget = false;
    if (gs.playerShipWatched == nullptr || gs.watchableInObjRW < 0 || gs.inspectInObjRW < 0 || gs.getTargetSlot < 0) {
        return false;
    }
    using FnGetTarget = int(__fastcall*)(const void* self, void* unused, void** outTarget);
    __try {
        const uint8_t* watched = *gs.playerShipWatched;
        if (watched == nullptr) {
            return false;
        }
        const uint8_t* inspect = watched - gs.watchableInObjRW + gs.inspectInObjRW;
        const auto getTarget = (*reinterpret_cast<const FnGetTarget* const*>(inspect))[gs.getTargetSlot];
        void* target = nullptr;
        getTarget(inspect, nullptr, &target);
        hasTarget = target != nullptr;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The entry rows of a CUIFastTable (rows below the header with Selectable set); -1 when unreadable.
int ReadTableEntryRows(const void* table) {
    const GameStateAccess& gs = g_GameState;
    if (table == nullptr || gs.tableRowsOffset < 0 || gs.rowSize == 0 || gs.rowSelectableOffset < 0) {
        return -1;
    }
    __try {
        const auto* rows = static_cast<const uint8_t*>(table) + gs.tableRowsOffset;
        const uint8_t* first = *reinterpret_cast<const uint8_t* const*>(rows);
        const uint8_t* last = *reinterpret_cast<const uint8_t* const*>(rows + 4);
        if (first == nullptr || last < first) {
            return 0;
        }
        const size_t count = (std::min)(static_cast<size_t>((last - first) / gs.rowSize), static_cast<size_t>(4096));
        int entries = 0;
        for (size_t i = 1; i < count; ++i) {
            entries += first[i * gs.rowSize + gs.rowSelectableOffset] != 0 ? 1 : 0;
        }
        return entries;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int HudShiftPixels(const void* object) {
    if (!g_GameState.hudShift || object == nullptr || g_ClientHeight <= 0 ||
        g_ClientWidth * 3 <= g_ClientHeight * 4) {
        return 0;
    }
    const void* root = object;
    bool version = false;
    for (const void* walk = object; walk != nullptr; walk = Win3DParentOf(walk)) {
        const std::string name = Win3DNameOf(walk);
        if (name == "SpecialModeText" || name == "SpecialModeTextCancel" || name == "ScaledBackground") {
            return 0;
        }
        version = version || name == "Version";
        root = walk;
    }
    const std::string rootName = Win3DNameOf(root);
    double share = 0.0;
    if (rootName == "HUD_Status") {
        share = 1.0;
    } else if (RttiHasBase(root, ".?AVCNNMainButton@@")) {
        share = NeuroNetShare(root, object);
    } else if (rootName == "HUD_Target" || rootName == "HUD_ContactList" ||
               RttiHasBase(root, ".?AVCHUD_Receiver@@")) {
        share = -1;
    } else if (RttiHasBase(root, ".?AVCTypeSelect@@")) {
        share = -1;
    } else if (version && (RttiHasBase(root, ".?AVCPageOptions@@") || RttiHasBase(root, ".?AVCPageServerSelect@@"))) {
        share = 1;
    }
    const double equivalent = g_ClientHeight * 4.0 / 3.0;
    const double spare = std::floor((g_ClientWidth - equivalent) * 0.5);
    return spare >= 1.0 ? static_cast<int>(std::floor(share * spare + 0.5)) : 0;
}

// The animation state of the current frame (TickClientState).
AnimationState g_Animation;
// The last frame on which something of g_Animation played. One animation can follow another
// within a few frames (the main menu's slide starts after the boot fade-in has ended), so
// `animation = none` asks for kAnimationQuietFrames frames without one.
int g_AnimationBusyFrame = 0;

bool AnimationBusy(const AnimationState& a) {
    return a.letterboxed > 0 || a.cameraMoving || a.menuAnimating || a.fading;
}

// The HUD's pick state of the current frame (ReadHudPick); a change is logged as `hud_pick`.
HudPick g_HudPick = HudPick::Unknown;
const char* g_HudPickReason = "";
int g_HudPickSinceFrame = 0;

// Once per frame on the client: the HUD's pick state, animation events (animation_started / animation_ended when the
// first letterboxed sequence starts and the last one ends), the skip, and in a multiplayer
// client, and in single player without trace, the player's moves from s_PlayerBaseID
// (entered_base, launched, docked).
void TickClientState() {
    if (g_ProbeRole == "server") {
        return;
    }
    ResolveGameState();
    const char* reason = "";
    const HudPick pick = ReadHudPick(reason);
    if (pick != g_HudPick || std::strcmp(reason, g_HudPickReason) != 0) {
        WriteLogLine(std::string("\"event\":\"hud_pick\",\"state\":\"") +
                     (pick == HudPick::Free ? "free" : pick == HudPick::Blocked ? "blocked" : "unknown") +
                     "\",\"reason\":\"" + reason + "\",\"frames_before\":" +
                     std::to_string(g_TotalFrames - g_HudPickSinceFrame) + ",\"frame\":" +
                     std::to_string(g_TotalFrames));
        g_HudPick = pick;
        g_HudPickReason = reason;
        g_HudPickSinceFrame = g_TotalFrames;
    }
    const AnimationState before = g_Animation;
    AnimationState now;
    if (ReadAnimationState(now)) {
        g_Animation = now;
    }
    if (AnimationBusy(g_Animation)) {
        g_AnimationBusyFrame = g_TotalFrames;
    }
    if (AnimationBusy(g_Animation) != AnimationBusy(before)) {
        WriteLogLine(std::string("\"event\":\"animation_busy\",\"busy\":") +
                     (AnimationBusy(g_Animation) ? "true" : "false") + ",\"letterboxed\":" +
                     std::to_string(g_Animation.letterboxed) + ",\"camera_moving\":" +
                     (g_Animation.cameraMoving ? "true" : "false") + ",\"menu\":" +
                     (g_Animation.menuAnimating ? "true" : "false") + ",\"fading\":" +
                     (g_Animation.fading ? "true" : "false") + ",\"frame\":" + std::to_string(g_TotalFrames));
    }
    if (g_Animation.known && (before.letterboxed > 0) != (g_Animation.letterboxed > 0)) {
        const char* name = g_Animation.letterboxed > 0 ? "animation_started" : "animation_ended";
        WriteGameEvent(std::string("\"event\":\"") + name + "\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(name);
    }
    if (g_SkipKeyDown && g_TotalFrames - g_SkipPressFrame >= 2) {
        InjectSingleKey(VK_ESCAPE, false);
        g_SkipKeyDown = false;
    }
    // A NeuroNet screen over a sequence (the offer of a bar character) takes Escape as its Cancel.
    const bool nnScreen = g_GameState.nnScreenUp != nullptr && *g_GameState.nnScreenUp;
    if (g_Config.skipAnimations && g_Animation.skippable != nullptr && !g_SkipKeyDown && !nnScreen) {
        if (g_Animation.skippable != g_SkipTarget) {
            g_SkipTarget = g_Animation.skippable;
            g_SkipPresses = 0;
        }
        if (g_SkipPresses < kSkipMaxPresses &&
            (g_SkipPresses == 0 || g_TotalFrames - g_SkipPressFrame >= kSkipRepeatFrames)) {
            ++g_SkipPresses;
            g_SkipPressFrame = g_TotalFrames;
            g_SkipKeyDown = true;
            InjectSingleKey(VK_ESCAPE, true);
            WriteGameEvent("\"event\":\"animation_skip\",\"kind\":\"letterbox\",\"press\":" +
                           std::to_string(g_SkipPresses) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("animation_skip");
        }
    }
    // The room camera of a base (a move between rooms): Escape (USER_CANCEL) ends the move at once
    // (RoomControl.cpp). One press when a move starts, again after kSkipRepeatFrames while it runs.
    if (g_Config.skipAnimations && g_Animation.cameraMoving && g_Animation.skippable == nullptr &&
        !g_SkipKeyDown) {
        if (!before.cameraMoving) {
            g_RoomSkipPresses = 0;
        }
        if (g_RoomSkipPresses < kSkipMaxPresses &&
            (g_RoomSkipPresses == 0 || g_TotalFrames - g_SkipPressFrame >= kSkipRepeatFrames)) {
            ++g_RoomSkipPresses;
            g_SkipPressFrame = g_TotalFrames;
            g_SkipKeyDown = true;
            InjectSingleKey(VK_ESCAPE, true);
            WriteGameEvent("\"event\":\"animation_skip\",\"kind\":\"room_camera\",\"press\":" +
                           std::to_string(g_RoomSkipPresses) + ",\"frame\":" + std::to_string(g_TotalFrames));
            CountGameEvent("animation_skip");
        }
    }
    // Single player with trace = true has these events from the trace (NotePlayerChange).
    if (g_ProbeRole != "client" && g_Config.trace) {
        return;
    }
    unsigned int base = 0;
    if (!ReadClientBase(base)) {
        return;
    }
    if (base == 0 && !g_ClientShipSeen) {
        float pos[3];
        g_ClientShipSeen = ReadClientShipPosition(pos);
    }
    if (g_ClientBaseKnown && base == g_ClientBase) {
        return;
    }
    const char* change = nullptr;
    if (base != 0 && (!g_ClientBaseKnown || g_ClientBase == 0)) {
        change = g_ClientLaunched || g_ClientShipSeen ? "docked" : "entered_base";
        g_ClientShipSeen = false;
    } else if (base == 0 && g_ClientBaseKnown && g_ClientBase != 0) {
        change = "launched";
        g_ClientLaunched = true;
    }
    g_ClientBaseKnown = true;
    g_ClientBase = base;
    WriteTraceLine("\"event\":\"client_base\",\"base\":" + std::to_string(base));
    if (change != nullptr) {
        WriteLogLine(std::string("\"event\":\"") + change + "\",\"base\":" + std::to_string(base) +
                     ",\"side\":\"client\",\"frame\":" + std::to_string(g_TotalFrames));
        CountGameEvent(change);
    }
}

// The MSVC x86 RTTI of a polymorphic object: vftable[-1] is the complete object locator
// (+0x0c type descriptor, +0x10 class hierarchy descriptor); a type descriptor's decorated name
// is at +8 (".?AVCNNButtonControl@@"). Copies the undecorated class name and tells whether
// requiredBase is among the bases; false on unreadable memory. The names of the original client's
// classes are given and compared as the decomp's (DecompClassName).
bool ReadRttiClassName(const void* object, char* out, size_t outSize, const char* requiredBase,
                       bool* hasBase) {
    out[0] = '\0';
    *hasBase = false;
    __try {
        const auto* vtable = *reinterpret_cast<const uintptr_t* const*>(object);
        const auto* locator = reinterpret_cast<const uint32_t*>(vtable[-1]);
        const char* name = reinterpret_cast<const char*>(static_cast<uintptr_t>(locator[3]) + 8);
        if (std::strncmp(name, ".?AV", 4) == 0 || std::strncmp(name, ".?AU", 4) == 0) {
            name += 4;
        }
        size_t n = 0;
        while (name[n] != '\0' && !(name[n] == '@' && name[n + 1] == '@') && n + 1 < outSize) {
            out[n] = name[n];
            ++n;
        }
        out[n] = '\0';
        char decompName[128];
        if (g_OriginalClient) {
            DecompClassName(out, decompName, sizeof(decompName));
            std::snprintf(out, outSize, "%s", decompName);
        }
        const auto* hierarchy = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(locator[4]));
        const uint32_t count = hierarchy[2];
        const auto* bases = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hierarchy[3]));
        for (uint32_t i = 0; i < count && i < 64; ++i) {
            const auto* descriptor = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(bases[i]));
            const char* baseName = reinterpret_cast<const char*>(static_cast<uintptr_t>(descriptor[0]) + 8);
            if (g_OriginalClient && std::strncmp(baseName, ".?A", 3) == 0 && baseName[3] != '\0') {
                DecompClassName(baseName + 4, decompName, sizeof(decompName));
                *hasBase = std::strncmp(requiredBase, ".?AV", 4) == 0 && std::strcmp(decompName, requiredBase + 4) == 0;
                if (*hasBase) {
                    break;
                }
            }
            if (std::strcmp(baseName, requiredBase) == 0) {
                *hasBase = true;
                break;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

// True when the object's class is `base` (an RTTI type name such as ".?AVCTextWin@@") or derives
// from it.
bool RttiHasBase(const void* object, const char* base) {
    char className[128];
    bool hasBase = false;
    return ReadRttiClassName(object, className, sizeof(className), base, &hasBase) && hasBase;
}

std::string Win3DNameOf(const void* object) {
    if (object == nullptr) {
        return std::string();
    }
    const char* name = static_cast<const char*>(object) + g_Win3D.nameOffset;
    size_t n = 0;
    while (n < 32 && name[n] != '\0') {
        ++n;
    }
    return std::string(name, n);
}

void* Win3DParentOf(const void* object) {
    return *reinterpret_cast<void* const*>(static_cast<const char*>(object) + g_Win3D.parentOffset);
}

HoverSweep g_Sweep;

PixelRect StepRegionPixels(const ProbeStep& step) {
    UpdateClientDimensionsFromWindow();
    const int w = (std::max)(g_ClientWidth, 64);
    const int h = (std::max)(g_ClientHeight, 64);
    return {static_cast<int>(step.region[0] * w), static_cast<int>(step.region[1] * h),
            static_cast<int>(step.region[2] * w), static_cast<int>(step.region[3] * h)};
}

// Starts a sweep over the points of a grid with the given spacing whose first point lies half a
// spacing inside the step's region, limited to `area`. False when the hover cannot be read in
// this build.
bool StartHoverSweepGrid(const ProbeStep& step, int spacing, const PixelRect& area) {
    ResolveGameCursor();
    ResolveWin3DAccess();
    g_Sweep = HoverSweep();
    if (!g_Win3D.ok) {
        return false;
    }
    const PixelRect region = StepRegionPixels(step);
    const int x0 = (std::max)(area.x0, region.x0);
    const int y0 = (std::max)(area.y0, region.y0);
    const int x1 = (std::min)(area.x1, region.x1);
    const int y1 = (std::min)(area.y1, region.y1);
    for (int y = region.y0 + spacing / 2; y < y1; y += spacing) {
        if (y < y0) {
            continue;
        }
        for (int x = region.x0 + spacing / 2; x < x1; x += spacing) {
            if (x >= x0) {
                g_Sweep.points.emplace_back(x, y);
            }
        }
    }
    return true;
}

// Starts a sweep over the step's region (normalized; default the whole client area) at the
// step's grid spacing.
bool StartHoverSweep(const ProbeStep& step) {
    return StartHoverSweepGrid(step, step.grid, StepRegionPixels(step));
}

// Fills in name, class, user data, parent and ancestors of a hovered object (once).
void DescribeControl(ControlInfo& info) {
    if (info.described) {
        return;
    }
    info.described = true;
    info.name = Win3DNameOf(info.object);
    char className[128];
    bool isWinControl = false;
    ReadRttiClassName(info.object, className, sizeof(className), ".?AVCWinControl@@", &isWinControl);
    info.className = className;
    info.isWinControl = isWinControl;
    if (isWinControl && g_Win3D.userDataOffset >= 0) {
        info.userData =
            *reinterpret_cast<const int*>(static_cast<const char*>(info.object) + g_Win3D.userDataOffset);
    }
    void* parent = Win3DParentOf(info.object);
    info.parentName = Win3DNameOf(parent);
    for (int depth = 0; parent != nullptr && depth < 16; ++depth) {
        info.ancestors.push_back(Win3DNameOf(parent));
        parent = Win3DParentOf(parent);
    }
}

// One frame of the sweep: records the hover of the last point and moves to the next one.
// True when every point has been read, or when the sweep has found its object.
bool AdvanceHoverSweep() {
    if (g_Sweep.readPending) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next - 1];
        void* hovered = *g_Win3D.hover;
        if (hovered != nullptr) {
            auto it = g_Sweep.index.find(hovered);
            if (it == g_Sweep.index.end()) {
                it = g_Sweep.index.emplace(hovered, g_Sweep.controls.size()).first;
                ControlInfo info;
                info.object = hovered;
                info.minX = info.maxX = p.first;
                info.minY = info.maxY = p.second;
                g_Sweep.controls.push_back(info);
            }
            ControlInfo& info = g_Sweep.controls[it->second];
            info.minX = (std::min)(info.minX, p.first);
            info.maxX = (std::max)(info.maxX, p.first);
            info.minY = (std::min)(info.minY, p.second);
            info.maxY = (std::max)(info.maxY, p.second);
            ++info.hits;
            bool found = g_Sweep.stopObject != nullptr && hovered == g_Sweep.stopObject;
            if (!found && g_Sweep.stopAt != nullptr) {
                DescribeControl(info);
                found = ControlMatches(info, *g_Sweep.stopAt);
            }
            if (found) {
                g_Sweep.found = true;
                g_Sweep.foundX = p.first;
                g_Sweep.foundY = p.second;
                g_Sweep.foundControl = it->second;
                g_Sweep.next = g_Sweep.points.size();
            }
        }
        g_Sweep.readPending = false;
    }
    if (g_Sweep.next < g_Sweep.points.size()) {
        const std::pair<int, int>& p = g_Sweep.points[g_Sweep.next++];
        SetVirtualMousePosition(p.first, p.second, true);
        g_Sweep.readPending = true;
        return false;
    }
    // The names, classes and ancestors, read while the objects still exist.
    for (ControlInfo& info : g_Sweep.controls) {
        DescribeControl(info);
    }
    return true;
}

// Whether a control has the name of a step. A name that ends with * is the beginning of the
// control's name: the trade window numbers its controls anew each time it opens.
static bool IsControlName(const std::string& name, const std::string& wanted) {
    if (!wanted.empty() && wanted.back() == '*') {
        return _strnicmp(name.c_str(), wanted.c_str(), wanted.size() - 1) == 0;
    }
    return _stricmp(name.c_str(), wanted.c_str()) == 0;
}

bool ControlMatches(const ControlInfo& info, const ProbeStep& step) {
    if (!step.controlName.empty() && !IsControlName(info.name, step.controlName)) {
        return false;
    }
    if (!step.controlClass.empty() && _stricmp(info.className.c_str(), step.controlClass.c_str()) != 0) {
        return false;
    }
    if (!step.controlParent.empty()) {
        bool found = false;
        for (const std::string& ancestor : info.ancestors) {
            if (_stricmp(ancestor.c_str(), step.controlParent.c_str()) == 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    if (step.hasControlData && (!info.isWinControl || info.userData != step.controlData)) {
        return false;
    }
    if (step.controlGrey >= 0 && ControlGrey(info.object) != step.controlGrey) {
        return false;
    }
    if (!step.controlText.empty() && _stricmp(ControlText(info.object).c_str(), step.controlText.c_str()) != 0) {
        return false;
    }
    return true;
}

std::string ControlJson(const ControlInfo& info, int x, int y) {
    char buf[640];
    std::snprintf(buf, sizeof(buf),
                  "\"name\":\"%s\",\"class\":\"%s\",\"parent\":\"%s\",\"user_data\":%lld,"
                  "\"x\":%d,\"y\":%d,\"norm\":[%.4f,%.4f],\"rect\":[%d,%d,%d,%d],\"hits\":%d",
                  JsonEscape(info.name).c_str(), JsonEscape(info.className).c_str(),
                  JsonEscape(info.parentName).c_str(), info.isWinControl ? info.userData : -1LL, x, y,
                  static_cast<double>(x) / (std::max)(g_ClientWidth, 1),
                  static_cast<double>(y) / (std::max)(g_ClientHeight, 1), info.minX, info.minY,
                  info.maxX, info.maxY, info.hits);
    return buf;
}

// The objects a dump_controls sweep hit, each with the middle of its hit extent.
void DumpSweptControls(int stepOrder) {
    const std::vector<ControlInfo>& controls = g_Sweep.controls;
    char head[200];
    std::snprintf(head, sizeof(head),
                  "\"event\":\"dump_controls\",\"step\":%d,\"source\":\"sweep\",\"ok\":%s,\"count\":%u,\"frame\":%d",
                  stepOrder, g_Win3D.ok ? "true" : "false", static_cast<unsigned>(controls.size()),
                  g_TotalFrames);
    WriteLogLine(head);
    for (const ControlInfo& info : controls) {
        WriteLogLine("\"event\":\"control\",\"step\":" + std::to_string(stepOrder) + "," +
                     ControlJson(info, (info.minX + info.maxX) / 2, (info.minY + info.maxY) / 2));
    }
}

}  // namespace probe
