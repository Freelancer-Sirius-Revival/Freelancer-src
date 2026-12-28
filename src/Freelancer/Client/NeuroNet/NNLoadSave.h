// The window for loading and saving a game: the saves with their date, the details of the selected
// one and, in save mode, the box for its description.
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
    CharacterSet::CharacterInfo* Info = nullptr;    // the g_LoginMgr record
    std::wstring Time;                              // the timestamp of the record
    std::wstring Name;                              // NNLoadSaveEntryText(Info)
};

// The data of Create points at the mode. NN_LOAD_SAVE_MODE_STORY_STAR has no way back: Delete,
// Resume and the close box are hidden and USER_CANCEL is ignored.
enum NNLoadSaveMode : int
{
    NN_LOAD_SAVE_MODE_NONE = 0, // before Create
    NN_LOAD_SAVE_MODE_LOAD = 1,
    NN_LOAD_SAVE_MODE_SAVE = 2,
    NN_LOAD_SAVE_MODE_STORY_STAR = 3,
};

// The question of the open confirm dialog.
enum LoadSaveConfirm : int
{
    LOAD_SAVE_CONFIRM_NONE = 0,
    LOAD_SAVE_CONFIRM_DELETE = 1,
    LOAD_SAVE_CONFIRM_MAIN_MENU = 2,
    LOAD_SAVE_CONFIRM_SAVE_FAILED = 3,  // only an OK
    LOAD_SAVE_CONFIRM_OVERWRITE = 4
};

class CNNLoadSave : public CWinControl, public CEventHandler
{
public:
    CNNLoadSave();
    ~CNNLoadSave() override;

    // data is an NNLoadSaveMode*.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    // Asks before overwriting the selected save. A changed name makes a new save.
    void SaveGame();
    // Reads the saves again and fills the list.
    void RefreshSaveList();
    // -1 clears the selection.
    void SelectSave(int index);
    void LoadSave(int index);
    // Moves the two lists too, which are not children of the window.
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

    // The cursor flag before the window opened.
    bool m_CursorDrawFlag = false;
    NNLoadSaveMode m_Mode = NN_LOAD_SAVE_MODE_NONE;
    LoadSaveConfirm m_ConfirmMode = LOAD_SAVE_CONFIRM_NONE;
    // Update posts USER_EXIT_GAME and closes the window.
    bool m_ExitToMainMenu = false;
    // USER_ENTER saves only when set. Draw sets it once m_ListRefreshed is set.
    bool m_SaveAllowed = true;
    // The list has been filled since the last save.
    bool m_ListRefreshed = true;
    std::vector<NNLoadSaveEntry> m_Entries;
    // IDS_SAVE_LOWERCASE, the start of the generated names.
    std::wstring m_SaveNamePrefix;
    int m_SaveNamePrefixLength = 0;
    int m_NextSaveNumber = 0;
    // The save to overwrite; a first byte of 0 makes a new save.
    CharacterID m_OverwriteID;
    wchar_t m_SaveName[0x20] = {};
    CWinControl* m_Title = nullptr;
    CNNButtonControl* m_Buttons[BUTTON_COUNT] = {};
    CNNTextControl* m_ButtonTexts[BUTTON_COUNT] = {};
    bool m_ButtonEnabled[BUTTON_COUNT] = {};
    CUIListBoxBase m_NameList;
    float m_NameListOffset[3] = {};
    CUIListBoxBase m_TimeList;
    float m_TimeListOffset[3] = {};
    int m_VisibleRows = 0;
    CUIScroll* m_Scroll = nullptr;
    // These three exist only in save mode.
    CWinControl* m_DescripText = nullptr;
    CNNButtonControl* m_DescripButton = nullptr;
    CRichTextEditWin* m_DescripEdit = nullptr;
    CWinControl* m_InfoTitles[INFO_COUNT] = {};
    CWinControl* m_InfoValues[INFO_COUNT] = {};
    CNNButtonControl* m_CloseButton = nullptr;

private:
    // The parts of Create.
    void CreatePageButtons();
    void CreateSaveInfo();
    void CreateLists();
    void CreateDescriptionEdit();
    void CreateListScroll();
    void LoadSaveNamePrefix();
    void ShowControlsOfMode();
    void HidePageButton(ButtonSlot button);

    // Restores the cursor flag, releases the mouse and deletes this object.
    void ResumeAndDelete();
    void ClearListsAndSelection();
    // Selects row in both lists and shows it. Returns the row that is selected then.
    int SelectListRow(int row);
    void HandleConfirmAnswer(bool yes);
    // Overwrites m_OverwriteID or makes a new save, then fills the list again.
    void StoreSave();
    void SetButtonEnabled(int button, bool enabled);
    void HandleButtonClick(CWinControl const* button);
    // Null when button is another control.
    CWinControl* ButtonTextFor(CWinControl const* button) const;
};

// Does nothing while the window is open.
void OpenNNLoadSave(NNLoadSaveMode mode);

// Call it after filling the lists and before the first draw.
void FitSaveListColumns(CUIListBoxBase& names, CUIListBoxBase& times, float depth);

// The string of DescripStrID, or else the description of the record.
std::wstring NNLoadSaveEntryText(CharacterSet::CharacterInfo const* info);
