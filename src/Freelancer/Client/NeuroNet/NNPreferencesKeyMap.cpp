// The key map page of the options window: the list, the capture of a key and conflicts.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#include "NNPreferencesInternal.h"
#include "Decomp/MsvcrtCompat.h"

#include "Common/ClientFileNames.h"
#include "Interface/EventHandler.h"
#include "Interface/KeyMap.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Decomp/TextBuffer.h"
#include "Interface/Win3D.h"
#include "Interface/Controls/WireControls.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <windows.h>

namespace
{
    // Before the group_num line of a [Group] section.
    constexpr int NO_KEY_GROUP = -1;
    // A blank row of the key list, and the ids of a command without texts.
    constexpr int NO_KEY_COMMAND = -1;
    constexpr int NO_KEY_ROW_IDS = -1;
    // The first row of the key map and the distance between its rows.
    constexpr float KEY_ROW_TOP_Y = 0.1745f;
    constexpr float KEY_ROW_PITCH = 0.059f;

    // Keys that cannot be bound.
    int const FORBIDDEN_KEYS[] = {
        VK_SHIFT, VK_CONTROL, VK_MENU, VK_ESCAPE, VK_F1, WIN3D_MOUSE_LEFT, VK_LWIN, VK_RWIN
    };
} // namespace

void KeyRowControls::SetTextsShown(bool shown)
{
    for (CNNTextControl* const control : {Command, Key, AltKey})
        control->SetShown(shown);
}

void KeyRowControls::SetButtonsShown(bool shown)
{
    KeyButton->SetShown(shown);
    AltKeyButton->SetShown(shown);
}

void CNNPreferences::MarkKeyMapDirtyAndReload()
{
    m_Dirty = true;
    m_CancelText->SetTextColour(g_NNPaletteCyan);
    m_CancelButton->SetUseColour(false);
    m_CancelButton->Clickable = true;
    LoadKeyList(KEY_LIST_PATH);
    FillKeyRows((int)m_KeyScroll->GetValue());
}

void CNNPreferences::EndKeyCapture()
{
    m_KeyCapture = false;
    CWin3D::RemoveCapture(this);
    HideDialogControls();
    SetRowsHidden(false);
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyRows[index].SetButtonsShown(true);
        m_StaticRows[index]->ShowAndActivate();
    }
}

void CNNPreferences::HandleKeyConfirmation(CWin3D const* source)
{
    if (source == m_OverwriteButton)
    {
        KeyBindingLookup const& capKey = m_CaptureAlt ? m_CaptureRow.Alt : m_CaptureRow.Primary;
        if (m_ConflictRow != NO_ROW)
        {
            KeyRow const& row = m_KeyGroups[m_ConflictCategory][m_ConflictRow];
            KeyBindingLookup const& rowKey = m_ConflictAlt ? row.Alt : row.Primary;
            UpdateKeyCmdBinding(m_CaptureRow.CommandID, rowKey.VirtualKey, rowKey.Modifiers,
                                capKey.VirtualKey, capKey.Modifiers);
            UpdateKeyCmdBinding(m_ConflictCommand, 0, 0, rowKey.VirtualKey, rowKey.Modifiers);
            EndKeyCapture();
            MarkKeyMapDirtyAndReload();
            return;
        }
        UpdateKeyCmdBinding(m_CaptureRow.CommandID, 0, 0, capKey.VirtualKey, capKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        EndKeyCapture();
    }
    else if (source == m_DialogCancelButton)
    {
        EndKeyCapture();
    }
}

void CNNPreferences::HandleKeyMapClick(CWin3D const* source)
{
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        if (source == m_GroupButtons[index])
            SelectGroup(index);
    }
    char const* const userPath = EnsureUserKeyMapPath();
    char const* const defaultPath = GetKeyMapINIRelPath();
    if (source == m_DefaultsButton)
    {
        LoadUserKeyMapINI(defaultPath);
        MarkKeyMapDirtyAndReload();
    }
    else if (source == m_CancelButton)
    {
        if (!LoadUserKeyMapINI(userPath))
            LoadUserKeyMapINI(defaultPath);
        ClearDirty();
        LoadKeyList(KEY_LIST_PATH);
        FillKeyRows((int)m_KeyScroll->GetValue());
    }
    else
    {
        for (int index = 0; index < PREF_KEY_ROWS; ++index)
        {
            if (source == m_KeyRows[index].KeyButton)
                BeginKeyCapture((int)m_KeyScroll->GetValue() + index, false);
            else if (source == m_KeyRows[index].AltKeyButton)
                BeginKeyCapture((int)m_KeyScroll->GetValue() + index, true);
        }
    }
}

// Fills m_ConflictRow and its companions with the first row that has the key.
void CNNPreferences::FindKeyConflict(int vk, unsigned mods)
{
    m_ConflictRow = NO_ROW;
    m_ConflictAlt = false;
    for (int category = 0; category < KEY_GROUP_COUNT; ++category)
    {
        std::vector<KeyRow> const& rows = m_KeyGroups[category];
        for (int index = 0; index < (int)rows.size(); ++index)
        {
            KeyRow const& row = rows[index];
            bool const primary = vk == row.Primary.VirtualKey && row.Primary.Modifiers == mods;
            bool const alt = vk == row.Alt.VirtualKey && row.Alt.Modifiers == mods;
            if (!primary && !alt)
                continue;
            m_ConflictRow = index;
            m_ConflictCategory = category;
            m_ConflictCommand = row.CommandID;
            m_ConflictAlt = !primary;
            return;
        }
    }
}

// True when the key is used, also when it only starts the question about a conflict.
// Retail: 0x004ad600
bool CNNPreferences::TryBindKey(int vk, unsigned mods)
{
    for (int const forbidden : FORBIDDEN_KEYS)
    {
        if (vk == forbidden)
            return false;
    }

    KeyBindingLookup const& capKey = m_CaptureAlt ? m_CaptureRow.Alt : m_CaptureRow.Primary;
    if (vk == capKey.VirtualKey && mods == capKey.Modifiers)
    {
        EndKeyCapture();
        return true;
    }

    FindKeyConflict(vk, mods);
    if (m_ConflictRow == NO_ROW)
    {
        UpdateKeyCmdBinding(m_CaptureRow.CommandID, vk, mods, capKey.VirtualKey, capKey.Modifiers);
        MarkKeyMapDirtyAndReload();
        EndKeyCapture();
        return true;
    }

    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        m_KeyRows[index].SetButtonsShown(false);
        m_StaticRows[index]->HideAndDeactivate();
    }
    KeyRow const& row = m_KeyGroups[m_ConflictCategory][m_ConflictRow];
    wchar_t name[0x100];
    KeyBindingLookup const& key = m_ConflictAlt ? row.Alt : row.Primary;
    KeyMapFormatBindingName(&key, name, _countof(name));
    m_DialogText[0]->SetText(name);
    m_DialogText[1]->SetTextIDs(IDS_IS_ALREADY_MAPPED_TO);
    m_DialogText[2]->SetTextIDs((unsigned)row.NameIDs);
    m_DialogButtonText[0]->SetTextIDs(IDS_CONTINUE);
    ShowKeyDialog();
    return true;
}

// During the capture, the left button is ignored and the other mouse buttons are bound on press.
// Retail: 0x004ada40
bool CNNPreferences::MouseEvent(Win3DMouseEvent const* event)
{
    char text[0x100];
    FormatToBuffer(text, "OnButton = %d\n", event->Button);
    OutputDebugStringA(text);
    if (!m_KeyCapture)
        return false;
    if (event->Button == WIN3D_MOUSE_LEFT)
        return true;
    if (event->Action != WIN3D_MOUSE_PRESS)
        return true;
    return TryBindKey(event->Button, KEY_MOD_NONE);
}

// Only one modifier is used: Shift before Ctrl before Alt. Escape ends the capture.
// Retail: 0x004adac0
bool CNNPreferences::KeyEvent(unsigned key, unsigned char const* modifiers)
{
    char text[0x100];
    FormatToBuffer(text, "OnKey = %d\n", key);
    OutputDebugStringA(text);

    if (m_KeyCapture)
    {
        if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0)
            return false;
        unsigned const state = KeyMapGetModifierState();
        if (key == VK_F4)
        {
            if (state == KEY_MOD_ALT)
                return false; // Alt+F4 passes through
        }
        else
        {
            if (key == VK_PRINT)
                return false;
            if (key == VK_ESCAPE)
            {
                EndKeyCapture();
                return true;
            }
        }
        unsigned mods = KEY_MOD_NONE;
        if (GetKeyState(VK_SHIFT) < 0)
            mods = KEY_MOD_SHIFT;
        else if (GetKeyState(VK_CONTROL) < 0)
            mods = KEY_MOD_CONTROL;
        else if (GetKeyState(VK_MENU) < 0)
            mods = KEY_MOD_ALT;
        TryBindKey((int)key, mods);
        return true;
    }

    if ((modifiers[0] & WIN3D_KEY_PRESSED) == 0 || key != VK_ESCAPE)
        return false;
    if (m_ConfirmMode)
    {
        CancelChanges();
        return true;
    }
    if (m_VideoConfirm)
    {
        RestoreVideoMode();
        return true;
    }
    RequestPage(PREF_PAGE_ESCAPE);
    StopPreviewSounds();
    return true;
}

// Retail: 0x004ae030
std::vector<KeyRow> const& CNNPreferences::CurrentKeyGroup() const
{
    return m_KeyGroups[m_CurGroup];
}

// Retail: 0x004ae260
void CNNPreferences::SelectGroup(int group)
{
    m_CurGroup = group;
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    int const count = (int)rows.size();
    m_KeyScroll->SetScrollValue(0);
    // The bar itself subtracts its page of PREF_KEY_ROWS.
    m_KeyScroll->SetScrollRange(0, count - 1);
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        bool const used = index < count;
        m_KeyRows[index].KeyButton->Clickable = used;
        m_KeyRows[index].AltKeyButton->Clickable = used;
        m_KeyRows[index].SetTextsShown(used);
    }
    FillKeyRows(0);
    if (count > PREF_KEY_ROWS)
        m_KeyScroll->ShowAndActivate();
    else
        m_KeyScroll->HideAndDeactivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        if (index != group)
            m_GroupTexts[index]->SetTextColour(g_NNPaletteCyan);
    }
    m_GroupTexts[group]->SetTextColour(g_NNPaletteAmber);
}

// Retail: 0x004ae4b0
void CNNPreferences::ShowKeyMapPage()
{
    SelectGroup(0);
    for (KeyRowControls& controls : m_KeyRows)
    {
        controls.SetTextsShown(true);
        controls.SetButtonsShown(true);
    }
    for (int index = 0; index < PREF_KEY_SEPARATORS; ++index)
        m_StaticRows[index]->ShowAndActivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        m_GroupTexts[index]->ShowAndActivate();
        m_GroupButtons[index]->ShowAndActivate();
    }
    m_PrimaryKeyHeading->ShowAndActivate();
    m_SecondaryKeyHeading->ShowAndActivate();
    m_CancelButton->ShowAndActivate();
    m_CancelText->ShowAndActivate();
    m_DefaultsButton->ShowAndActivate();
    m_DefaultsText->ShowAndActivate();
    m_Title->ShowAndActivate();
    m_Title->SetTextIDs(IDS_CONTROL_OPTIONS);
    SetRowsHidden(false);
    m_CreditsText->HideAndDeactivate();
}

// Retail: 0x004aeab0
void CNNPreferences::LeaveKeyMapPage()
{
    if (m_Dirty)
    {
        ShowConfirmDialog(true);
        return;
    }
    for (KeyRowControls& controls : m_KeyRows)
    {
        controls.SetTextsShown(false);
        controls.SetButtonsShown(false);
    }
    for (int index = 0; index < PREF_KEY_SEPARATORS; ++index)
        m_StaticRows[index]->HideAndDeactivate();
    for (int index = 0; index < KEY_GROUP_COUNT; ++index)
    {
        m_GroupTexts[index]->HideAndDeactivate();
        m_GroupButtons[index]->HideAndDeactivate();
    }
    m_PrimaryKeyHeading->HideAndDeactivate();
    m_SecondaryKeyHeading->HideAndDeactivate();
    m_KeyScroll->HideAndDeactivate();
    m_CancelButton->HideAndDeactivate();
    m_CancelText->HideAndDeactivate();
    m_DefaultsButton->HideAndDeactivate();
    m_DefaultsText->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_PageTexts[PREF_PAGE_KEY_MAP]->SetTextColour(g_NNPaletteCyan);
}

// Retail: 0x004af230
void CNNPreferences::LoadKeyList(char const* path)
{
    for (std::vector<KeyRow>& group : m_KeyGroups)
        group.clear();
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Could not open %s",
              __FILE__, __LINE__, path);
        return;
    }
    reader.WarnUnknownNames(KEY_LIST_NAMES);
    int group = 0;
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Group"))
        {
            group = NO_KEY_GROUP;
            while (reader.ReadValue())
            {
                if (reader.IsValue("group_num"))
                    group = reader.GetValueInt(0);
            }
            if (group == 1)
            {
                // Group 1 starts with the fixed row of the left mouse button, "SELECT / MOVE".
                KeyRow caption = KeyRow();
                caption.Primary.NicknameID = 0;
                caption.Primary.VirtualKey = MOUSE_KEY_BUTTON0;
                caption.Primary.Modifiers = 0;
                caption.NameIDs = IDS_SELECT_MOVE;
                caption.InfoIDs = IDS_SELECTS_TARGET_TURNS_SHIP;
                caption.CommandID = 0;
                caption.BindingKind = KEY_BINDING_PRIMARY_ONLY;
                caption.Editable = false;
                m_KeyGroups[1].push_back(caption);
            }
        }
        if (!reader.IsHeader("Key"))
            continue;

        int commandID = NO_KEY_COMMAND;
        while (reader.ReadValue())
        {
            if (reader.IsValue("id"))
            {
                char const* const nickname = reader.GetValueString();
                if (MsvcrtAtoi(nickname) == NO_KEY_COMMAND)
                {
                    commandID = NO_KEY_COMMAND;
                }
                else
                {
                    KeyCmd const* const cmd = FindKeyCmdByNickname(nickname);
                    if (cmd != nullptr)
                        commandID = (int)cmd->NicknameID;
                }
            }
            else if (reader.IsValue("name"))
            {
                reader.GetValueInt(0);
            }
        }
        AddKeyRow(commandID, group);
    }
    reader.Close();
}

// A command id of NO_KEY_COMMAND makes a blank row. The Pause command cannot be bound again.
// Retail: 0x004af5c0
void CNNPreferences::AddKeyRow(int commandID, int category)
{
    if (category < 0 || category >= KEY_GROUP_COUNT)
        return;
    KeyRow row = KeyRow();
    row.Editable = true;
    row.NameIDs = NO_KEY_ROW_IDS;
    row.InfoIDs = NO_KEY_ROW_IDS;
    if (commandID >= 0)
    {
        row.CommandID = (unsigned)commandID;
        if (!KeyMapFindPrimaryBinding(row.CommandID, &row.Primary))
            row.BindingKind = KEY_BINDING_NO_PRIMARY;
        else if (KeyMapFindAltBinding(row.CommandID, &row.Alt))
            row.BindingKind = KEY_BINDING_PRIMARY_AND_ALT;
        else
            row.BindingKind = KEY_BINDING_PRIMARY_ONLY;

        KeyCmd const* const command = FindKeyCmdByID(row.CommandID);
        if (command != nullptr && command->IDsName != 0)
        {
            row.NameIDs = (int)command->IDsName;
            row.Editable = row.CommandID != USER_PAUSE;
        }
        if (command != nullptr && command->IDsInfo != 0)
            row.InfoIDs = (int)command->IDsInfo;
    }
    m_KeyGroups[category].push_back(row);
}

// A row that is not editable shows its key in both columns.
// Retail: 0x004af900
void CNNPreferences::FillKeyRows(int first)
{
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    if ((unsigned)first > (unsigned)((int)rows.size() - PREF_KEY_ROWS))
        return;
    wchar_t name[0x100];
    for (int index = 0; index < PREF_KEY_ROWS; ++index)
    {
        if ((unsigned)(first + index) >= (unsigned)rows.size())
            continue;
        KeyRow const& row = rows[first + index];
        KeyRowControls& controls = m_KeyRows[index];
        controls.Command->SetTextColour(g_NNPaletteCyan);
        controls.KeyButton->SetEdgeMask(WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
        ColorRGBA8 const keyColour = row.Editable ? g_NNPaletteCyan : g_NNPaletteGrey;
        controls.Key->SetTextColour(keyColour);
        controls.AltKey->SetTextColour(keyColour);
        if (row.BindingKind == KEY_BINDING_PRIMARY_ONLY)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            controls.Key->SetText(name);
            controls.AltKey->SetText(row.Editable ? L"" : name);
        }
        else if (row.BindingKind == KEY_BINDING_PRIMARY_AND_ALT)
        {
            KeyMapFormatBindingName(&row.Primary, name, _countof(name));
            controls.Key->SetText(name);
            KeyMapFormatBindingName(&row.Alt, name, _countof(name));
            controls.AltKey->SetText(name);
        }
        else
        {
            controls.Key->SetText(L"");
            controls.AltKey->SetText(L"");
        }
        if (row.NameIDs > 0)
            controls.Command->SetTextIDs((unsigned)row.NameIDs);
        else
            controls.Command->SetText(L"");
    }
}

// Clear is offered only when the binding exists.
// Retail: 0x004afb80
void CNNPreferences::BeginKeyCapture(int row, bool alt)
{
    std::vector<KeyRow> const& rows = CurrentKeyGroup();
    KeyRow const& entry = rows[row];
    if (entry.BindingKind == KEY_BINDING_NONE || !entry.Editable)
        return;
    m_KeyCapture = true;
    CWin3D::PushCapture(this);
    m_CaptureRow = entry;
    m_ConflictRow = NO_ROW;
    m_DialogText[0]->SetTextIDs(IDS_PRESS_NEW_KEY_FOR);
    m_DialogText[1]->SetTextIDs((unsigned)entry.NameIDs);
    m_DialogButtonText[0]->SetTextIDs(IDS_CLEAR);
    m_DialogButtonText[1]->SetTextIDs(IDS_DIALOG_CANCEL);
    SetRowsHidden(true);
    m_SetKeyFrame->ShowAndActivate();
    m_DialogText[0]->ShowAndActivate();
    m_DialogText[1]->ShowAndActivate();
    m_DialogCancelButton->ShowAndActivate();
    m_DialogButtonText[1]->ShowAndActivate();
    bool overwrite = false;
    if (alt)
    {
        m_CaptureAlt = true;
        overwrite = entry.BindingKind == KEY_BINDING_PRIMARY_AND_ALT;
    }
    else
    {
        m_CaptureAlt = false;
        overwrite = entry.BindingKind != KEY_BINDING_NO_PRIMARY;
    }
    if (overwrite)
    {
        m_OverwriteButton->ShowAndActivate();
        m_DialogButtonText[0]->ShowAndActivate();
    }
}

void CNNPreferences::CreateKeyGroupTabs()
{
    char name[0x100];
    for (int group = 0; group < KEY_GROUP_COUNT; ++group)
    {
        FormatToBuffer(name, "IGroup_Btn_Row%d", group);
        Vector const tabPosition = {(float)group * 0.175f - 0.03f, 0.19f, 0.0f};
        Vector const tabExtents = {0.07f, 0.015f, 0.0f};
        m_GroupButtons[group] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &tabPosition, &tabExtents, NO_TOOL_TIP,
                                                        NO_COMMAND, WIRE_EDGE_ALL);
        m_GroupButtons[group]->PulseWhileHovered = false;
    }

    float const tabTextWidth = 0.125f;
    float const tabTextHeight = 0.0295f;
    Vector position = {-0.028f, 0.1875f, 0.0f};
    m_GroupTexts[0] = CreateTextControl(
        "IGroup_Txt_Row1", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
        IDS_SHIP_CONTROLS, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    position.x = 0.148f;
    m_GroupTexts[1] = CreateTextControl(
        "IGroup_Txt_Row2", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
        IDS_USER_INTERFACE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    position.x = 0.324f;
    m_GroupTexts[2] = CreateTextControl(
        "IGroup_Txt_Row3", "ItemName", &position, nullptr, tabTextWidth, tabTextHeight,
        IDS_MULTIPLAYER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    for (int group = 0; group < KEY_GROUP_COUNT; ++group)
        m_GroupTexts[group]->SetClickable(true);
}

void CNNPreferences::CreateKeyRow(int row)
{
    char name[0x100];
    KeyRowControls& controls = m_KeyRows[row];
    float const buttonY = KEY_ROW_TOP_Y - (float)(row - 1) * KEY_ROW_PITCH;
    Vector const rowExtents = {0.15f, 0.0295f, 0.0f};

    FormatToBuffer(name, "IBtn_Row%d", row);
    Vector const buttonPosition = {0.34f, buttonY, -1.0f};
    controls.KeyButton = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                 &buttonPosition, &rowExtents, NO_TOOL_TIP,
                                                 NO_COMMAND, WIRE_EDGE_RIGHT | WIRE_EDGE_LEFT);
    controls.KeyButton->PulseWhileHovered = false;

    FormatToBuffer(name, "IBtn_alt_Row%d", row);
    Vector const altPosition = {0.64f, buttonY, -1.0f};
    controls.AltKeyButton = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                    &altPosition, &rowExtents, NO_TOOL_TIP,
                                                    NO_COMMAND, WIRE_EDGE_DEFAULT);
    controls.AltKeyButton->SetEdgeMask(0);

    float const captionOffset = ((float)row + 0.5f) * 0.0295f;

    FormatToBuffer(name, "ICommand_Row%d", row);
    Vector const commandPosition = {
        -0.014f,
        0.128f - captionOffset,
        0.0f};
    controls.Command = CreateTextControl(name, "ItemName", &commandPosition, nullptr, 0.196f,
                                         0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                         TEXT_ANCHOR_CENTER);
    controls.Command->SetClickable(true);
    controls.Command->SetHoverPulse(false);

    float const keyY = 0.133f - captionOffset;
    FormatToBuffer(name, "IKey_Row%d", row);
    Vector const keyPosition = {0.17f, keyY, 0.0f};
    controls.Key = CreateTextControl(name, "ItemName", &keyPosition, nullptr, 0.145f, 0.017f,
                                     NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                     TEXT_ANCHOR_CENTER);
    FormatToBuffer(name, "IKey_alt_Row%d", row);
    Vector const keyAltPosition = {0.316f, keyY, 0.0f};
    controls.AltKey = CreateTextControl(name, "ItemName", &keyAltPosition, nullptr, 0.145f,
                                        0.017f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);
    controls.Key->SetClickable(true);
    controls.AltKey->SetClickable(true);
}

void CNNPreferences::CreateKeyMapHeadings()
{
    Vector position = {0.17f, 0.153f, 0.0f};
    m_PrimaryKeyHeading = CreateTextControl("keymap_col1", "ItemName", &position, nullptr,
                                     0.145f, 0.017f, IDS_PRIMARY, FONT_ALIGN_CENTER,
                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    position.x = 0.316f;
    m_SecondaryKeyHeading = CreateTextControl("keymap_col2", "ItemName", &position, nullptr,
                                     0.145f, 0.017f, IDS_SECONDARY, FONT_ALIGN_CENTER,
                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
}

void CNNPreferences::CreateKeyMapControls()
{
    LoadKeyList(KEY_LIST_PATH);
    Vector const scrollPosition = {0.415f, 0.135f, -1.0f};
    m_KeyScroll = CreateUIScroll("keymap_scroll", &scrollPosition, 0.015f, 0.39f, 0,
                                 (int)m_KeyGroups[0].size(), PREF_KEY_ROWS, WIN_VERTICAL);

    CreateKeyGroupTabs();
    for (int row = 0; row < PREF_KEY_ROWS; ++row)
        CreateKeyRow(row);
    CreateKeyMapHeadings();

    char name[0x100];
    for (int row = 0; row < PREF_KEY_SEPARATORS; ++row)
    {
        FormatToBuffer(name, "Istatics_Row%d", row);
        Vector const staticPosition = {
            0.287f,
            KEY_ROW_TOP_Y - (float)(row - 1) * KEY_ROW_PITCH, -1.0f};
        Vector const staticExtents = {0.53f, 0.0295f, 0.0f};
        m_StaticRows[row] = CreateWireStaticControl(WIRE_FLAGS_NONE, name, &staticPosition,
                                                    &staticExtents, NO_TOOL_TIP, WIRE_EDGE_TOP);
    }

    m_StaticRows[PREF_KEY_ROWS]->FlushLines = true;
    FillKeyRows(0);
    LeaveKeyMapPage();
}
