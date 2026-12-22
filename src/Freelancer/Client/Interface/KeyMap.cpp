// Loading, saving, lookup and changes of the key map, and sending of keyboard and mouse input.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp.

#include "KeyMap.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "EventHandler.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Space/PlayerBehavior.h"
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <list>
#include <string.h>
#include <vector>
#include <windows.h>

namespace
{
    unsigned const KEY_CMD_NICKNAME_COUNT = 0xCC;

    constexpr int MAX_KEY_CODE = 0xff;
    // A primary and an alternate key.
    constexpr unsigned MAX_BINDINGS_PER_COMMAND = 2;
    // Unsigned: the negative codes of the mouse are above it.
    constexpr unsigned KEYBOARD_CODE_LIMIT = 0x101;
    // Of the Cyrillic keyboard layouts.
    constexpr UINT CYRILLIC_CODE_PAGE = 1251;
    // The upper half of the lParam of a key message: scan code and KF_* flags.
    constexpr int KEY_DATA_HIGH_WORD_SHIFT = 16;
    constexpr unsigned KEY_DATA_SCAN_CODE_MASK = 0xff;
    constexpr unsigned KEY_DATA_STATE_FLAGS = (unsigned)(KF_UP | KF_REPEAT | KF_ALTDOWN | KF_MENUMODE)
                                              << KEY_DATA_HIGH_WORD_SHIFT;
    constexpr unsigned KEY_DATA_REPEAT = (unsigned)KF_REPEAT << KEY_DATA_HIGH_WORD_SHIFT;
    // Bits of GetClientMouseButtons.
    constexpr unsigned MOUSE_BUTTON0_HELD = 1;
    constexpr unsigned MOUSE_BUTTON1_HELD = 2;
    constexpr unsigned MOUSE_BUTTON2_HELD = 4;

    char const* const KEY_CMD_NICKNAMES[KEY_CMD_NICKNAME_COUNT] = {
#include "KeyMapNicknames.inc"
    };

    std::list<KeyCmd> s_KeyCmds;
    std::list<KeyMapGroup> s_KeyMapGroups;
    // The newest group first; it wins.
    std::list<KeyMapGroup*> s_ActiveGroups;
    bool s_KeyMapLoaded = false;
    char s_UserKeyMapPath[MAX_PATH] = {};

    // The keys that are down, with the modifiers at the time of the press.
    struct KeyMapHeldKey
    {
        unsigned Key;
        unsigned Modifiers;
    };
    std::list<KeyMapHeldKey> s_HeldKeys;

    // Returns USER_NONE for an unknown name.
    unsigned ResolveNicknameID(char const* name)
    {
        unsigned index = 0;
        for (; index < KEY_CMD_NICKNAME_COUNT; ++index)
        {
            if (_stricmp(name, KEY_CMD_NICKNAMES[index]) == 0)
                return index;
        }
        return USER_NONE;
    }

    KeyCmd* FindKeyCmdByNicknameID(unsigned nicknameID)
    {
        for (KeyCmd& cmd : s_KeyCmds)
        {
            if (cmd.NicknameID == nicknameID)
                return &cmd;
        }
        return nullptr;
    }

    // Of several modifiers only the last one counts.
    // Retail: 0x005765b0
    bool ParseKeyValue(INIReader& reader, KeyBinding* outBinding)
    {
        outBinding->VirtualKey = 0;
        outBinding->Modifiers = 0;

        char const* token = reader.GetValueString(0);
        if (token == nullptr || token[0] == '\0')
            return false;

        if (token[0] == '"')
        {
            outBinding->VirtualKey = (unsigned char)token[1];
        }
        else if (token[0] == '0')
        {
            unsigned parsed = 0;
            if (sscanf(token, "%X", &parsed) != 1)
            {
                outBinding->VirtualKey = 0;
                return false;
            }
            outBinding->VirtualKey = (int)parsed;
        }
        else
        {
            int parsed = MsvcrtAtoi(token);
            if (parsed < MOUSE_KEY_BUTTON7 || parsed > MAX_KEY_CODE)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid KeyMap key value (%s)",
                      __FILE__, __LINE__, token);
            }
            outBinding->VirtualKey = parsed;
        }

        unsigned paramIndex = 1;
        while (!reader.IsValueEmpty(paramIndex))
        {
            char const* mod = reader.GetValueString(paramIndex);
            if (mod == nullptr || mod[0] == '\0')
                break;
            if (_strnicmp(mod, "shift", sizeof("shift") - 1) == 0)
                outBinding->Modifiers = KEY_MOD_SHIFT;
            else if (_strnicmp(mod, "control", sizeof("control") - 1) == 0)
                outBinding->Modifiers = KEY_MOD_CONTROL;
            else if (_strnicmp(mod, "alt", sizeof("alt") - 1) == 0)
                outBinding->Modifiers = KEY_MOD_ALT;
            else
                return false;
            ++paramIndex;
        }
        return true;
    }

    // Returns false for an unknown nickname.
    // Retail: 0x005766e0
    bool ParseKeyCmdSection(INIReader& reader, KeyCmd* cmd)
    {
        cmd->NicknameID = 0;

        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                cmd->NicknameID = ResolveNicknameID(reader.GetValueString());
                if (cmd->NicknameID == 0)
                    return false;
            }
            else if (reader.IsValue("ids_name"))
            {
                cmd->IDsName = (unsigned)(int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                cmd->IDsInfo = (unsigned)(int)reader.GetValueFloat(0);
            }
            else if (reader.IsValue("state"))
            {
                // The words are added up. keydown is the default.
                unsigned mask = 0;
                unsigned paramIndex = 0;
                if (!reader.IsValueEmpty(0))
                {
                    do
                    {
                        char const* const stateTok = reader.GetValueString(paramIndex);
                        if (_stricmp(stateTok, "keydown") == 0)
                            mask |= KEY_CMD_STATE_KEY_DOWN;
                        else if (_stricmp(stateTok, "keyup") == 0)
                            mask |= KEY_CMD_STATE_KEY_UP;
                        else if (_stricmp(stateTok, "repeat") == 0)
                            mask |= KEY_CMD_STATE_REPEAT;
                        else if (_stricmp(stateTok, "shift_ignore") == 0)
                            mask |= KEY_CMD_STATE_SHIFT_IGNORE;
                        ++paramIndex;
                    } while (!reader.IsValueEmpty(paramIndex));
                }
                if (mask == 0)
                    mask = KEY_CMD_STATE_KEY_DOWN;
                cmd->StateMask = mask;
            }
            else if (reader.IsValue("key"))
            {
                KeyBinding binding;
                binding.VirtualKey = 0;
                binding.Modifiers = 0;
                if (ParseKeyValue(reader, &binding))
                    cmd->Bindings.push_back(binding);
            }
        }

        return cmd->NicknameID != 0;
    }

    bool DispatchKeyCommand(unsigned nicknameID, HUDDispatchMode mode)
    {
        return HUDDispatchCommand(nicknameID, mode);
    }
} // namespace

// Retail: 0x00576550
bool KeyCmd::BindingMatchesState(KeyBinding const* binding, HUDCmdRecord const* record) const
{
    unsigned const needBit =
        record->KeyDown ? KEY_CMD_STATE_KEY_DOWN : KEY_CMD_STATE_KEY_UP;
    if ((StateMask & needBit) == 0)
        return false;

    if (record->Repeat && (StateMask & KEY_CMD_STATE_REPEAT) == 0)
        return false;

    if ((StateMask & KEY_CMD_STATE_SHIFT_IGNORE) != 0)
        return true;

    return binding->Modifiers == record->Modifiers;
}

// Retail: 0x00576bb0
bool LoadKeyMapINI(char const* relPath, bool fatal)
{
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, relPath, nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, fatal))
        return false;

    if (!reader.ReadHeader() || !reader.IsHeader("KeyMap=1.1"))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: KeyMap file (%s) is not version 1.1",
              __FILE__, __LINE__, fullPath);
    }

    static KeyCmd const defaultKeyCmd = {0u, 0u, 0u, KEY_CMD_STATE_KEY_DOWN,
                                          std::vector<KeyBinding>()};

    bool groupRead = false;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("KeyCmd"))
        {
            s_KeyCmds.push_back(defaultKeyCmd);
            if (!ParseKeyCmdSection(reader, &s_KeyCmds.back()))
                s_KeyCmds.pop_back();
        }
        else if (reader.IsHeader("KeyMap"))
        {
            groupRead = true;
            s_KeyMapGroups.push_back(KeyMapGroup());
            KeyMapGroup& group = s_KeyMapGroups.back();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    group.Nickname = reader.GetValueString();
                }
                else if (reader.IsValue("key"))
                {
                    KeyCmd* const cmd = FindKeyCmdByNickname(reader.GetValueString(0));
                    if (cmd != nullptr)
                        group.Commands.push_back(cmd);
                }
            }
        }
    }

    return groupRead;
}

// Retail: 0x00576f40
bool LoadUserKeyMapINI(char const* path)
{
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, path, nullptr);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return false;

    if (!reader.ReadHeader() || !reader.IsHeader("KeyMap=1.1"))
        return false;

    for (KeyCmd& cmd : s_KeyCmds)
        cmd.Bindings.clear();

    // Only the nickname and the keys are read.
    bool sectionRead = false;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("KeyCmd"))
            continue;

        KeyCmd* cmd = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                cmd = FindKeyCmdByNicknameID(ResolveNicknameID(reader.GetValueString()));
            }
            else if (reader.IsValue("key") && cmd != nullptr)
            {
                KeyBinding binding;
                binding.VirtualKey = 0;
                binding.Modifiers = 0;
                if (ParseKeyValue(reader, &binding))
                    cmd->Bindings.push_back(binding);
            }
        }
        sectionRead = true;
    }

    return sectionRead;
}

// Retail: 0x005772d0
bool SaveUserKeyMapINI(char const* fullPath)
{
    FILE* file = fopen(fullPath, "w");
    if (file == nullptr)
        return false;

    fprintf(file, "; Freelancer - User Key Commands\n");
    fprintf(file, "\n[KeyMap=1.1]\n");

    for (KeyCmd& cmd : s_KeyCmds)
    {
        if (cmd.Bindings.empty())
            continue;
        if (cmd.NicknameID == 0)
            continue;

        char const* nick = (cmd.NicknameID < KEY_CMD_NICKNAME_COUNT)
                               ? KEY_CMD_NICKNAMES[cmd.NicknameID]
                               : "USER_NONE";
        fprintf(file, "\n[KeyCmd]\n");
        fprintf(file, "nickname = %s\n", nick);

        for (KeyBinding const& binding : cmd.Bindings)
        {
            fprintf(file, "key = %d", binding.VirtualKey);
            if (binding.Modifiers == KEY_MOD_SHIFT)
                fprintf(file, ",SHIFT\n");
            else if (binding.Modifiers == KEY_MOD_CONTROL)
                fprintf(file, ",CONTROL\n");
            else if (binding.Modifiers == KEY_MOD_ALT)
                fprintf(file, ",ALT\n");
            else
                fprintf(file, "\n");
        }
    }

    fclose(file);
    return true;
}

// Retail: 0x00575d60
char const* GetKeyMapINIRelPath()
{
    return "interface/KeyMap.ini";
}

// Retail: 0x00575d70
char const* EnsureUserKeyMapPath()
{
    if (s_UserKeyMapPath[0] == '\0')
    {
        GetUserDataPath(s_UserKeyMapPath);
        size_t len = strlen(s_UserKeyMapPath);
        if (len + sizeof("/UserKeyMap.ini") > sizeof(s_UserKeyMapPath))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: user data path %s is too long for UserKeyMap.ini\n",
                  __FILE__, __LINE__, s_UserKeyMapPath);
            s_UserKeyMapPath[0] = '\0';
            return s_UserKeyMapPath;
        }
        memcpy(s_UserKeyMapPath + len, "/UserKeyMap.ini", sizeof("/UserKeyMap.ini"));
    }
    return s_UserKeyMapPath;
}

// Retail: 0x00577ef0
KeyCmd* FindKeyCmdByNickname(char const* nickname)
{
    return FindKeyCmdByNicknameID(ResolveNicknameID(nickname));
}

// Retail: 0x00577e10
bool KeyMapFindCommandBinding(unsigned nicknameID, KeyBindingLookup* out, unsigned bindingIndex)
{
    for (KeyCmd& cmd : s_KeyCmds)
    {
        if (cmd.NicknameID != nicknameID)
            continue;
        out->NicknameID = nicknameID;
        if (bindingIndex < cmd.Bindings.size())
        {
            out->VirtualKey = cmd.Bindings[bindingIndex].VirtualKey;
            out->Modifiers = cmd.Bindings[bindingIndex].Modifiers;
            return true;
        }
    }
    return false;
}

// Retail: 0x00577e80
bool KeyMapFindPrimaryBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    return KeyMapFindCommandBinding(nicknameID, out, 0);
}

// Retail: 0x00577ea0
bool KeyMapFindAltBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    return KeyMapFindCommandBinding(nicknameID, out, 1);
}

// Retail: 0x00577ec0
KeyCmd* FindKeyCmdByID(unsigned nicknameID)
{
    return FindKeyCmdByNicknameID(nicknameID);
}

// Retail: 0x00575dc0
unsigned KeyMapGetModifierState()
{
    unsigned mods = 0;
    if (GetKeyState(VK_SHIFT) < 0)
        mods = KEY_MOD_SHIFT;
    if (GetKeyState(VK_CONTROL) < 0)
        mods |= KEY_MOD_CONTROL;
    if (GetKeyState(VK_MENU) < 0)
        mods |= KEY_MOD_ALT;
    return mods;
}

// Retail: 0x00578220
bool UpdateKeyCmdBinding(unsigned nicknameID, int newVirtualKey, unsigned newModifiers,
                         int oldVirtualKey, unsigned oldModifiers)
{
    KeyCmd* cmd = FindKeyCmdByNicknameID(nicknameID);
    if (cmd == nullptr)
        return false;

    unsigned bindIndex = 0;
    for (; bindIndex < cmd->Bindings.size(); ++bindIndex)
    {
        KeyBinding& binding = cmd->Bindings[bindIndex];
        if (binding.VirtualKey != oldVirtualKey || binding.Modifiers != oldModifiers)
            continue;

        if (newVirtualKey != 0)
        {
            binding.VirtualKey = newVirtualKey;
            binding.Modifiers = newModifiers;
            return true;
        }

        cmd->Bindings.erase(cmd->Bindings.begin() + (int)bindIndex);
        return true;
    }

    if (newVirtualKey == 0)
        return false;
    if (cmd->Bindings.size() >= MAX_BINDINGS_PER_COMMAND)
        return false;

    KeyBinding added = {};
    added.VirtualKey = newVirtualKey;
    added.Modifiers = newModifiers;
    cmd->Bindings.push_back(added);
    return false;
}

// Retail: 0x00576b60
KeyMapGroup* FindKeyMapGroup(char const* groupNickname)
{
    for (KeyMapGroup& group : s_KeyMapGroups)
    {
        if (_stricmp(group.Nickname.c_str(), groupNickname) == 0)
            return &group;
    }
    return nullptr;
}

namespace
{
    void EnsureKeyMapLoaded()
    {
        // A failed load is tried again on the next call.
        if (s_KeyMapLoaded)
            return;
        if (!LoadKeyMapINI("interface/KeyMap.ini", true))
            return;
        s_KeyMapLoaded = true;
        LoadUserKeyMapINI(EnsureUserKeyMapPath());
    }

    // The character of a WM_CHAR. The game window is an ANSI window, so Windows sends a byte in the
    // code page of the keyboard layout. For Cyrillic layouts it is converted to Unicode; other
    // layouts keep the byte. Code page 1251 has no rouble and no hryvnia sign, and Windows sends
    // '?' for them: from the 8 key it is the rouble sign, from the key left of 1 the hryvnia sign.
    unsigned WideCharOfTypedByte(unsigned charCode, LPARAM keyData)
    {
        bool const unmapped = charCode == '?';
        if (!unmapped && (charCode < 0x80 || charCode > 0xff))
            return charCode;

        LANGID const language = LOWORD(GetKeyboardLayout(0));
        char codePageText[8] = {};
        if (GetLocaleInfoA(MAKELCID(language, SORT_DEFAULT), LOCALE_IDEFAULTANSICODEPAGE,
                           codePageText, (int)sizeof(codePageText)) == 0)
            return charCode;
        if (atoi(codePageText) != (int)CYRILLIC_CODE_PAGE)
            return charCode;

        if (unmapped)
        {
            constexpr unsigned ROUBLE_SIGN = 0x20bd;
            constexpr unsigned HRYVNIA_SIGN = 0x20b4;
            UINT const scanCode = (UINT)((keyData >> KEY_DATA_HIGH_WORD_SHIFT) & KEY_DATA_SCAN_CODE_MASK);
            UINT const key = MapVirtualKeyA(scanCode, MAPVK_VSC_TO_VK);
            if (key == '8')
                return ROUBLE_SIGN;
            if (key == VK_OEM_3)
                return HRYVNIA_SIGN;
            return charCode;
        }

        char const byte = (char)charCode;
        wchar_t wide = 0;
        if (MultiByteToWideChar(CYRILLIC_CODE_PAGE, 0, &byte, 1, &wide, 1) != 1)
            return charCode;
        return (unsigned)wide;
    }

    // The key of [Hud] hide_key, 0 = none.
    int s_HudHideKey = 0;

    const DecompExtended::Key HUD_HIDE_KEYS[] = {
        DecompExtended::Int("Hud", "hide_key", &s_HudHideKey, 0, DecompExtended::SIDE_CLIENT,
                          "virtual-key code",
                          "Key that hides the interface for screenshots, pressed without Shift, "
                          "Ctrl or Alt: the first press hides the HUD (on a base the whole "
                          "interface with the cursor), the second the cursor, the third shows "
                          "both again. A Windows virtual-key code, for example 123 for F12; 0 "
                          "for none. A key bound in keymap.ini loses that binding.")
            .Range(0.0, 254.0),
    };

    DecompExtended::Registration s_HudHideKeysRegistration(HUD_HIDE_KEYS);

    // What the hide key has hidden.
    enum HudHideStep
    {
        HUD_HIDE_NONE = 0,
        HUD_HIDE_HUD = 1,    // on a base the whole interface
        HUD_HIDE_CURSOR = 2, // the cursor too
        HUD_HIDE_STEP_COUNT = 3
    };
    HudHideStep s_HudHideStep = HUD_HIDE_NONE;
    int s_SavedHudOption = 1;
    int s_SavedInterfaceOption = 1;
    int s_SavedDrawMouseOption = 1;

    void AdvanceHudHideStep()
    {
        s_HudHideStep = (HudHideStep)((s_HudHideStep + 1) % HUD_HIDE_STEP_COUNT);
        if (s_HudHideStep == HUD_HIDE_HUD)
        {
            s_SavedHudOption = GetGameOption(GAME_OPT_HUD);
            s_SavedInterfaceOption = GetGameOption(GAME_OPT_INTERFACE_GROUP);
            s_SavedDrawMouseOption = GetGameOption(GAME_OPT_DRAW_MOUSE);
            SetGameOption(GAME_OPT_HUD, 0);
            // On a base.
            if (GetPlayerObjRW() == nullptr)
                SetGameOption(GAME_OPT_INTERFACE_GROUP, 0);
            return;
        }
        if (s_HudHideStep == HUD_HIDE_CURSOR)
        {
            SetGameOption(GAME_OPT_DRAW_MOUSE, 0);
            return;
        }
        SetGameOption(GAME_OPT_HUD, s_SavedHudOption);
        SetGameOption(GAME_OPT_INTERFACE_GROUP, s_SavedInterfaceOption);
        SetGameOption(GAME_OPT_DRAW_MOUSE, s_SavedDrawMouseOption);
    }

    // Remembers a pressed key with its modifiers. A released key gets the modifiers of its press,
    // so that the command ends when the modifier is released first. Returns true when it changed
    // the modifiers of the record.
    bool TrackHeldKey(HUDCmdRecord* record)
    {
        unsigned const key = record->Key;
        if (key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || record->Repeat)
            return false;

        if (record->KeyDown)
        {
            KeyMapHeldKey held;
            held.Key = key;
            held.Modifiers = record->Modifiers;
            s_HeldKeys.push_back(held);
            return false;
        }

        bool replaced = false;
        std::list<KeyMapHeldKey>::iterator it = s_HeldKeys.begin();
        while (it != s_HeldKeys.end())
        {
            if (it->Key != 0 && it->Key == record->Key)
            {
                record->Modifiers = it->Modifiers;
                it = s_HeldKeys.erase(it);
                replaced = true;
                continue;
            }
            ++it;
        }
        return replaced;
    }

    // Sends the commands of the record's key until one is consumed.
    bool DispatchKeyBindings(HUDCmdRecord const* record, HUDDispatchMode mode)
    {
        for (std::list<KeyMapGroup*>::iterator groupIt = s_ActiveGroups.begin();
             groupIt != s_ActiveGroups.end(); ++groupIt)
        {
            KeyMapGroup* const group = *groupIt;
            for (std::list<KeyCmd*>::iterator cmdIt = group->Commands.begin();
                 cmdIt != group->Commands.end(); ++cmdIt)
            {
                KeyCmd* const cmd = *cmdIt;
                unsigned bindIndex = 0;
                for (; bindIndex < cmd->Bindings.size(); ++bindIndex)
                {
                    KeyBinding const* binding = &cmd->Bindings[bindIndex];
                    if ((unsigned)binding->VirtualKey != record->Key)
                        continue;
                    if (!cmd->BindingMatchesState(binding, record))
                        continue;
                    if (DispatchKeyCommand(cmd->NicknameID, mode))
                        return true;
                }
            }
        }
        return false;
    }

    // IDS_DASHES when Windows has no name. outName must be empty.
    void GetKeyboardKeyName(unsigned vk, wchar_t (&outName)[256])
    {
        UINT const scan = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
        LONG lParam = (LONG)(scan << KEY_DATA_HIGH_WORD_SHIFT);
        bool extended = false;
        if (vk == VK_UP || vk == VK_END || vk == VK_HOME || vk == VK_LEFT || vk == VK_RIGHT ||
            vk == VK_DOWN || vk == VK_INSERT || vk == VK_DELETE || vk == VK_PRIOR || vk == VK_NEXT)
            extended = true;

        if (scan != 0)
        {
            if (extended || GetKeyNameTextW(lParam, outName, (int)_countof(outName)) == 0)
            {
                lParam |= KF_EXTENDED << KEY_DATA_HIGH_WORD_SHIFT;
                if (GetKeyNameTextW(lParam, outName, (int)_countof(outName)) == 0)
                    outName[0] = L'\0';
            }
        }
        if (outName[0] == L'\0')
            GetIDsStringWWithRawFallback(IDS_DASHES, outName, (int)_countof(outName));
    }

    unsigned GetMouseKeyNameIDs(int key)
    {
        switch (key)
        {
        case MOUSE_KEY_WHEEL:
            return IDS_MOUSE_WHEEL;
        case MOUSE_KEY_BUTTON7:
            return IDS_MOUSE_BUTTON7;
        case MOUSE_KEY_BUTTON6:
            return IDS_MOUSE_BUTTON6;
        case MOUSE_KEY_BUTTON5:
            return IDS_MOUSE_BUTTON5;
        case MOUSE_KEY_BUTTON4:
            return IDS_MOUSE_BUTTON4;
        case MOUSE_KEY_BUTTON3:
            return IDS_MOUSE_BUTTON3;
        case MOUSE_KEY_BUTTON2:
            return IDS_MOUSE_BUTTON2;
        case MOUSE_KEY_BUTTON1:
            return IDS_MOUSE_BUTTON1;
        case MOUSE_KEY_BUTTON0:
            return IDS_MOUSE_BUTTON0;
        default:
            return IDS_DASHES;
        }
    }

    // When Windows has no name, the string fallbackIDs is used.
    void AppendModifierName(wchar_t (&prefix)[256], int key, unsigned fallbackIDs)
    {
        size_t const len = wcslen(prefix);
        UINT const scan = MapVirtualKeyA(key, MAPVK_VK_TO_VSC);
        if (GetKeyNameTextW((LONG)(scan << KEY_DATA_HIGH_WORD_SHIFT), prefix + len,
                            (int)(_countof(prefix) - len))
            == 0)
            GetIDsStringWWithRawFallback(fallbackIDs, prefix + len, (unsigned)(_countof(prefix) - len));
        else
            wcscat(prefix, L" + ");
    }
} // namespace

// Retail: 0x00577490
bool RegisterAcceleratorGroup(char const* groupNickname)
{
    EnsureKeyMapLoaded();

    KeyMapGroup* const group = FindKeyMapGroup(groupNickname);
    if (group == nullptr)
    {
        MessageBoxA(nullptr, "Invalid accelerator", "Error:", MB_OK);
        return false;
    }

    for (KeyMapGroup* const active : s_ActiveGroups)
    {
        if (active == group)
            return true;
    }
    s_ActiveGroups.push_front(group);
    return true;
}

// Retail: 0x00577590
void UnregisterAcceleratorGroup(char const* groupNickname)
{
    if (s_ActiveGroups.empty())
        return;
    EnsureKeyMapLoaded();

    KeyMapGroup* const group = FindKeyMapGroup(groupNickname);
    if (group == nullptr)
    {
        MessageBoxA(nullptr, "Invalid accelerator", "Error:", MB_OK);
        return;
    }

    for (std::list<KeyMapGroup*>::iterator it = s_ActiveGroups.begin();
         it != s_ActiveGroups.end(); ++it)
    {
        if (*it != group)
            continue;
        s_ActiveGroups.erase(it);
        return;
    }
}

// Retail: 0x00577850
bool KeyMapRouteInputMessage(unsigned message, unsigned wparam, unsigned lparam)
{
    HUDCmdRecord* const record = HUDCommandRecord();

    HUDDispatchMode mode = HUD_DISPATCH_KEY;
    record->Repeat = false;

    unsigned kind = USER_NONE;
    switch (message)
    {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        // The key was down before and is not released.
        record->Key = wparam;
        record->Repeat = (lparam & KEY_DATA_STATE_FLAGS) == KEY_DATA_REPEAT;
        kind = USER_KEY;
        record->KeyDown = true;
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        record->Key = wparam;
        record->KeyDown = false;
        record->Repeat = (lparam & KEY_DATA_STATE_FLAGS) == KEY_DATA_REPEAT;
        kind = USER_KEY;
        break;
    case WM_CHAR:
        wparam = WideCharOfTypedByte(wparam, lparam);
        record->Key = 0;
        kind = USER_CHAR;
        record->KeyDown = true;
        break;
    default:
        return false;
    }

    record->WindowMessage = message;
    record->WParam = wparam;
    record->LParam = lparam;

    record->Modifiers = KeyMapGetModifierState();

    if (kind == USER_NONE)
        return false;
    if (kind > USER_CHAR)
        mode = HUD_DISPATCH_MOUSE;

    if (HUDDispatchCommand(kind, mode))
        return true;

    // Not while a text box or a modal dialog has the input focus.
    if (s_HudHideKey != 0 && kind == USER_KEY && record->KeyDown && !record->Repeat &&
        record->Modifiers == 0 && record->Key == (unsigned)s_HudHideKey &&
        HUDGetInputFocus() == nullptr)
    {
        AdvanceHudHideStep();
        return true;
    }

    // Not for characters.
    if (record->Key != 0)
    {
        unsigned const liveModifiers = record->Modifiers;
        bool const restoreModifiers = kind == USER_KEY && TrackHeldKey(record);

        // The modifiers of the press stay in the record here.
        if (DispatchKeyBindings(record, mode))
            return true;

        if (restoreModifiers)
            record->Modifiers = liveModifiers;
    }

    // Windows would open the window menu.
    if (kind == USER_KEY && wparam == VK_MENU)
        return true;
    return false;
}

// The input focus does not apply to the mouse.
// Retail: 0x00577680
bool KeyMapRouteMouseEvent(HUDCmdRecord const* event)
{
    HUDCmdRecord* const record = HUDCommandRecord();

    unsigned kind = USER_NONE;
    switch ((int)event->Key)
    {
    case MOUSE_KEY_WHEEL:
        kind = USER_WHEEL;
        break;
    case MOUSE_KEY_BUTTON7:
        kind = USER_BUTTON7;
        break;
    case MOUSE_KEY_BUTTON6:
        kind = USER_BUTTON6;
        break;
    case MOUSE_KEY_BUTTON5:
        kind = USER_BUTTON5;
        break;
    case MOUSE_KEY_BUTTON4:
        kind = USER_BUTTON4;
        break;
    case MOUSE_KEY_BUTTON3:
        kind = USER_BUTTON3;
        break;
    case MOUSE_KEY_BUTTON2:
        kind = USER_BUTTON2;
        break;
    case MOUSE_KEY_BUTTON1:
        kind = USER_BUTTON1;
        break;
    case MOUSE_KEY_BUTTON0:
        kind = USER_BUTTON0;
        break;
    default:
        break;
    }

    *record = *event;
    record->WindowMessage = 0;
    record->WParam = 0;
    record->LParam = 0;

    record->Modifiers = KeyMapGetModifierState();

    if (DispatchKeyCommand(kind, HUD_DISPATCH_MOUSE))
        return true;

    if (record->Key == 0)
        return false;

    return DispatchKeyBindings(record, HUD_DISPATCH_MOUSE);
}

// Retail: 0x00577dd0
bool KeyMapFindActiveBinding(unsigned nicknameID, KeyBindingLookup* out)
{
    for (KeyMapGroup* const group : s_ActiveGroups)
    {
        for (KeyCmd* const cmd : group->Commands)
        {
            if (cmd->NicknameID != nicknameID)
                continue;
            out->NicknameID = nicknameID;
            if (cmd->Bindings.empty())
                continue;

            KeyBinding const& binding = cmd->Bindings[0];
            out->VirtualKey = binding.VirtualKey;
            out->Modifiers = binding.Modifiers;
            return true;
        }
    }
    return false;
}

// Other modifiers can be down too.
// Retail: 0x005784a0
bool KeyMapIsCommandHeld(unsigned nicknameID)
{
    KeyCmd* const cmd = FindKeyCmdByNicknameID(nicknameID);
    if (cmd == nullptr)
        return false;

    for (KeyBinding const& binding : cmd->Bindings)
    {
        unsigned const modifiers = KeyMapGetModifierState();
        if ((modifiers & binding.Modifiers) != binding.Modifiers)
            continue;

        if (binding.VirtualKey >= 0)
        {
            if ((GetKeyState(binding.VirtualKey) & 0x8000) != 0)
                return true;
            continue;
        }

        // Other mouse buttons never match.
        unsigned mask = 0;
        if (binding.VirtualKey == MOUSE_KEY_BUTTON2)
            mask = MOUSE_BUTTON2_HELD;
        else if (binding.VirtualKey == MOUSE_KEY_BUTTON1)
            mask = MOUSE_BUTTON1_HELD;
        else if (binding.VirtualKey == MOUSE_KEY_BUTTON0)
            mask = MOUSE_BUTTON0_HELD;
        if ((GetClientMouseButtons() & mask) != 0)
            return true;
    }
    return false;
}

// Retail: 0x00577f50
void KeyMapFormatBindingName(KeyBindingLookup const* binding, wchar_t* dest, unsigned destChars)
{
    if (binding == nullptr || dest == nullptr || destChars == 0)
        return;
    dest[0] = L'\0';

    unsigned const vk = (unsigned)binding->VirtualKey;
    wchar_t keyName[256];
    keyName[0] = L'\0';

    if (vk < KEYBOARD_CODE_LIMIT)
    {
        GetKeyboardKeyName(vk, keyName);
    }
    else
    {
        GetIDsStringWWithRawFallback(GetMouseKeyNameIDs(binding->VirtualKey), keyName, (int)_countof(keyName));
    }

    if (binding->Modifiers == 0)
    {
        wcsncpy(dest, keyName, destChars - 1);
        dest[destChars - 1] = L'\0';
        return;
    }

    wchar_t prefix[256];
    prefix[0] = L'\0';
    if ((binding->Modifiers & KEY_MOD_SHIFT) != 0)
        AppendModifierName(prefix, VK_SHIFT, IDS_SHIFT);
    if ((binding->Modifiers & KEY_MOD_CONTROL) != 0)
        AppendModifierName(prefix, VK_CONTROL, IDS_CTRL);
    if ((binding->Modifiers & KEY_MOD_ALT) != 0)
        AppendModifierName(prefix, VK_MENU, IDS_ALT);

    size_t const prefixLen = wcslen(prefix);
    size_t const keyLen = wcslen(keyName);
    if (prefixLen + keyLen < destChars)
    {
        wcscpy(dest, prefix);
        wcscat(dest, keyName);
    }
    else
        GetIDsStringWWithRawFallback(IDS_DASHES, dest, destChars);
}
