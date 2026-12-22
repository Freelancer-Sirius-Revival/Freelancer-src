// The load / save game window: a list of the saved characters (name and date columns), the info
// panel of the selected one, the description edit box (save mode) and the Save, Load, Delete,
// Main Menu and Resume buttons.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_LoadSave.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/Controls/UIListBoxBase.h"
#include "Interface/WinControl.h"

#include "Server/IServerTypes.h"
#include "Server/CharacterSet.h"

#include <stddef.h>

#include <string>
#include <vector>

class CNNButtonControl;
class CNNTextControl;
class CRichTextEditWin;
class CUIScroll;

// One row of the list.
struct NNLoadSaveEntry
{
    CharacterSet::CharacterInfo* Info; // the g_LoginMgr record
    std::wstring Time;                  // FiletimeToWstring of the record's timestamp
    std::wstring Name;                  // NNLoadSaveEntryText(Info)
};

// The window's mode, the value the factory payload points at. NN_LOAD_SAVE_MODE_STORY_STAR is a
// load with no way back (from the story star): Delete, Resume and the close box are hidden and
// USER_CANCEL is ignored.
enum NNLoadSaveMode : int
{
    NN_LOAD_SAVE_MODE_NONE = 0, // before Create
    NN_LOAD_SAVE_MODE_LOAD = 1,
    NN_LOAD_SAVE_MODE_SAVE = 2,
    NN_LOAD_SAVE_MODE_STORY_STAR = 3,
};

// CNNLoadSave::m_ConfirmMode: which question the confirm dialog is asking (the answer comes back
// through WIN_MSG_CONFIRM_ANSWER).
enum LoadSaveConfirm : int
{
    LOAD_SAVE_CONFIRM_NONE = 0,
    LOAD_SAVE_CONFIRM_DELETE = 1,      // "Delete <name>?"
    LOAD_SAVE_CONFIRM_MAIN_MENU = 2,    // "Quit to the main menu?"
    LOAD_SAVE_CONFIRM_SAVE_FAILED = 3,  // saves failed while away (only an OK)
    LOAD_SAVE_CONFIRM_OVERWRITE = 4    // "Overwrite?"
};

class CNNLoadSave : public CWinControl, public CEventHandler
{
public:
    CNNLoadSave();
    // The members and the bases go in reverse order.
    ~CNNLoadSave() override;

    // data points at the mode.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // USER_CANCEL closes the window except in NN_LOAD_SAVE_MODE_STORY_STAR.
    bool OnEvent(unsigned msgID) override;

    // Ask before overwriting the selected save. Editing its name creates a new save.
    void SaveGame();
    // Rebuild the list from a fresh character list.
    void RefreshSaveList();
    // Show row index in the info panel and set the buttons; -1 clears.
    void SelectSave(int index);
    // Load row index: queue the character, close, fade in.
    void LoadSave(int index);
    // PlaceAtOffset, then the name and the time list, which are no children, with the window.
    void PlaceWithLists(Vector const& offset);

private:
    enum ButtonSlot
    {
        BUTTON_SAVE,
        BUTTON_LOAD,
        BUTTON_DELETE,
        BUTTON_MAIN_MENU,
        BUTTON_RESUME,
        BUTTON_COUNT
    };

    enum InfoRow
    {
        INFO_LOCATION,
        INFO_CREDITS,
        INFO_RANK,
        INFO_SHIP,
        INFO_COUNT
    };

    // The software-cursor draw flag saved when the window opened.
    bool m_CursorDrawFlag;
    NNLoadSaveMode m_Mode;
    // The question the open confirm dialog asks.
    LoadSaveConfirm m_ConfirmMode;
    // Main menu confirmed: Update posts USER_EXIT_GAME and closes the window.
    bool m_ExitToMainMenu;
    // USER_ENTER saves only when set; Draw sets it once m_ListRefreshed is.
    bool m_SaveAllowed;
    // The list has been refilled since the last save.
    bool m_ListRefreshed;
    std::vector<NNLoadSaveEntry> m_Entries;
    // IDS_SAVE_LOWERCASE, the prefix of generated save names.
    std::wstring m_SaveNamePrefix;
    int m_SaveNamePrefixLength;
    // The number the next generated name gets.
    int m_NextSaveNumber;
    // The character the save overwrites (first byte 0 = a new save).
    CharacterID m_OverwriteID;
    // The name the save is made under.
    wchar_t m_SaveName[0x20];
    CWinControl* m_Title;
    CNNButtonControl* m_Buttons[BUTTON_COUNT];
    CNNTextControl* m_ButtonTexts[BUTTON_COUNT];
    bool m_ButtonEnabled[BUTTON_COUNT];
    CUIListBoxBase m_NameList;
    float m_NameListOffset[3];
    CUIListBoxBase m_TimeList;
    float m_TimeListOffset[3];
    int m_VisibleRows;
    CUIScroll* m_Scroll;
    // The description text, button and edit box exist in save mode only, else they are null.
    CWinControl* m_DescripText;
    CNNButtonControl* m_DescripButton;
    CRichTextEditWin* m_DescripEdit;
    CWinControl* m_InfoTitles[INFO_COUNT];
    CWinControl* m_InfoValues[INFO_COUNT];
    CNNButtonControl* m_CloseButton;

private:
    // The close every path takes: restore the cursor flag, release the mouse, delete the window.
    void ResumeAndDelete();
    // Both lists emptied and unselected, then SelectSave(-1).
    void ClearListsAndSelection();
    // Selects row in both lists, the date list following the name list, and shows it. Returns the
    // row then selected.
    int SelectListRow(int row);
    // Carries out the action m_ConfirmMode asked about when the answer is yes.
    void HandleConfirmAnswer(bool yes);
    // A click on the control button.
    void HandleButtonClick(uintptr_t button);
    // For WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT: the caption of the button, or null for
    // another sender.
    CWinControl* ButtonTextFor(uintptr_t button) const;
};

// Unless an NN_LoadSave exists, builds one with mode as its payload, places it at {0, 0, 0}
// and captures the mouse.
void OpenNNLoadSave(NNLoadSaveMode mode);

// Fit both columns after filling the list, before the first draw.
void FitSaveListColumns(CUIListBoxBase& names, CUIListBoxBase& times, float depth);

// The text a save is listed under: the DescripStrID string loaded into g_NNLoadSaveText (an
// error logged on a miss, the buffer returned either way), else the Description string.
wchar_t const* NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info);

// The string-resource buffer of NNLoadSaveEntryText and SelectSave.
extern wchar_t g_NNLoadSaveText[0x100];
