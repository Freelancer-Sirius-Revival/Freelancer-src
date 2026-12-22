// The commands and command groups of keymap.ini, and functions that find, change, load and save
// their keys.
//
// Retail: freelancer.exe, Client\Interface\KeyMap.cpp.

#pragma once

#include <list>
#include <string>
#include <vector>

struct HUDCmdRecord;

enum KeyCmdState : unsigned
{
    KEY_CMD_STATE_KEY_DOWN = 1,
    KEY_CMD_STATE_KEY_UP = 2,
    KEY_CMD_STATE_REPEAT = 4,
    KEY_CMD_STATE_SHIFT_IGNORE = 8,
};

enum KeyModifier : unsigned
{
    KEY_MOD_NONE = 0,
    KEY_MOD_SHIFT = 1,
    KEY_MOD_CONTROL = 4,
    KEY_MOD_ALT = 0x10,
};

// Codes of the mouse in place of a virtual-key code: -1 minus the index of the button.
enum MouseKey : int
{
    MOUSE_KEY_BUTTON0 = -1,
    MOUSE_KEY_BUTTON1 = -2,
    MOUSE_KEY_BUTTON2 = -3,
    MOUSE_KEY_BUTTON3 = -4,
    MOUSE_KEY_BUTTON4 = -5,
    MOUSE_KEY_BUTTON5 = -6,
    MOUSE_KEY_BUTTON6 = -7,
    MOUSE_KEY_BUTTON7 = -8,
    MOUSE_KEY_WHEEL = -9,
};

struct KeyBinding
{
    int VirtualKey;
    unsigned Modifiers;
};

// A [KeyCmd] section: a command and its keys.
struct KeyCmd
{
    unsigned NicknameID;               // UserCmd
    unsigned IDsName;
    unsigned IDsInfo;
    unsigned StateMask;                // KeyCmdState bits of the `state` key
    std::vector<KeyBinding> Bindings;

    // Whether the event is one that the command accepts for this key.
    bool BindingMatchesState(KeyBinding const* binding, HUDCmdRecord const* record) const;
};

// A [KeyMap] section: a group of commands.
struct KeyMapGroup
{
    std::string Nickname;
    std::list<KeyCmd*> Commands;
};

// Loads the commands and groups of a file in addition to those present. Returns true when it has a
// [KeyMap] section.
bool LoadKeyMapINI(char const* relPath, bool fatal);

// Replaces the keys of all commands with those of the player's file. Returns true when it has a
// [KeyCmd] section.
bool LoadUserKeyMapINI(char const* fullPath);

bool SaveUserKeyMapINI(char const* fullPath);

char const* GetKeyMapINIRelPath();

// Empty when the path is too long.
char const* EnsureUserKeyMapPath();

// Null for an unknown nickname.
KeyCmd* FindKeyCmdByNickname(char const* nickname);

// Changes, adds or removes a key of a command. The key to change is oldVirtualKey with
// oldModifiers; newVirtualKey 0 removes it. Returns true for a change or removal, false when the
// key is added or nothing happens.
bool UpdateKeyCmdBinding(unsigned nicknameID, int newVirtualKey, unsigned newModifiers,
                         int oldVirtualKey, unsigned oldModifiers);

// Null when there is none.
KeyMapGroup* FindKeyMapGroup(char const* groupNickname);

// Activates a group. The first call loads the key maps.
bool RegisterAcceleratorGroup(char const* groupNickname);

void UnregisterAcceleratorGroup(char const* groupNickname);

// Sends a keyboard message of Windows to the handlers as USER_KEY or USER_CHAR, then the commands
// of its key in the active groups. Returns true when it was consumed.
bool KeyMapRouteInputMessage(unsigned message, unsigned wparam, unsigned lparam);

// The same for a mouse button or the wheel.
bool KeyMapRouteMouseEvent(HUDCmdRecord const* event);

// A command and one of its keys.
struct KeyBindingLookup
{
    unsigned NicknameID;
    int VirtualKey;
    unsigned Modifiers;
};

// Returns false when the command has no key with this index.
bool KeyMapFindCommandBinding(unsigned nicknameID, KeyBindingLookup* out, unsigned bindingIndex);
bool KeyMapFindPrimaryBinding(unsigned nicknameID, KeyBindingLookup* out);
bool KeyMapFindAltBinding(unsigned nicknameID, KeyBindingLookup* out);
KeyCmd* FindKeyCmdByID(unsigned nicknameID);
// KeyModifier bits of the keys that are down now.
unsigned KeyMapGetModifierState();

// The first key of the command in an active group.
bool KeyMapFindActiveBinding(unsigned nicknameID, KeyBindingLookup* out);

// Whether one of the keys is down now. Works for keys and the first three mouse buttons.
bool KeyMapIsCommandHeld(unsigned nicknameID);

// The text of a key for the player, with its modifiers.
void KeyMapFormatBindingName(KeyBindingLookup const* binding, wchar_t* dest, unsigned destChars);
