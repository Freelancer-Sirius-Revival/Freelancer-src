// CPageCharacterSelectSingle: the single player page with the saved games
// (PAGE_CharSelectSingle.page).
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelectSingle.

#pragma once

// Call BuildStatics before Create.

#include "Common/RenderDisplayList.h"
#include "Server/CharacterSet.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

#include <string>
#include <vector>

enum MenuState : int;
class CUIListBox;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

struct CharSelectSingleEntry
{
    CharacterSet::CharacterInfo* Info = nullptr; // owned by g_LoginMgr
    std::wstring Name;
    std::wstring Time;
};

// value of WIN_MSG_COMMAND.
enum CharSelectSingleCommand
{
    CHAR_SELECT_SINGLE_CMD_DELETE = 0x3002,
    CHAR_SELECT_SINGLE_CMD_LOAD = 0x3003,
    CHAR_SELECT_SINGLE_CMD_MAIN_MENU = 0x300c,
    // The player does not confirm the deletion.
    CHAR_SELECT_SINGLE_CMD_CONFIRM_NO = 0xf003
};

// Where the page goes after it has moved out.
enum CharacterSelectSingleLeave : int
{
    CHAR_SELECT_SINGLE_LEAVE_NONE = -1,
    CHAR_SELECT_SINGLE_LEAVE_MAIN_MENU = 0,
    CHAR_SELECT_SINGLE_LEAVE_LOAD = 1,      // loads the selected game
};

class CPageCharacterSelectSingle : public UIPage::CMasterWin  // retail: PageCharacterSelectSingle
{
public:
    // Slots for BuildStatics: the images of the buttons, the big box and the small box.
    static constexpr int BUTTON_IMAGE_COUNT = 3;
    static constexpr int BIG_BOX_SLOT = BUTTON_IMAGE_COUNT;
    static constexpr int STATIC_COUNT = BIG_BOX_SLOT + 2;
    // Start value for SetSlideT.
    static constexpr double SLIDE_IN_START = -2.0;

    CPageCharacterSelectSingle();
    ~CPageCharacterSelectSingle() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    // USER_CANCEL goes back to the main menu.
    bool OnEvent(unsigned msgID) override;

    const UIPageDesc& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }
    MenuState GetResult() const { return m_Result; }
    const CharacterID& GetSelectedCharacter() const { return m_SelectedCharacter; }
    bool GetLoadRequested() const { return m_LoadRequested; }
    void SetIntroBaseLeft(bool value) { m_IntroBaseLeft = value; }
    void SetSlideT(double value) { m_SlideT = value; }
    // Creates the images of the buttons and the boxes, which belong to the page.
    void BuildStatics();

private:
    UIPageDesc m_Desc;
    MenuState m_Result;                     // MENU_STATE_NONE until the page is left
    CUIRichTextWin* m_CharacterMoney;
    CUIRichTextWin* m_CharacterRank;
    CUIRichTextWin* m_CharacterLocation;
    CUIRichTextWin* m_CharacterShip;
    CUITextMsgButton* m_LoadCharacter;
    CUITextMsgButton* m_DeleteCharacter;
    CUITextMsgButton* m_MainMenu;
    CUIScroll* m_CharScroll;
    CUIListBox* m_CharSelDesc;               // names of the saved games
    CUIListBox* m_CharSelTime;               // their times
    CUIRichTextWin* m_MoneyLabel;
    CUIRichTextWin* m_RankLabel;
    CUIRichTextWin* m_LocationLabel;
    CUIRichTextWin* m_ShipLabel;
    CUIRichTextWin* m_ScreenTitle;
    // Shown in place of the buttons while the page moves.
    CWin3D* m_ButtonImages[BUTTON_IMAGE_COUNT];
    CWin3D* m_BigBox;
    CWin3D* m_SmallBox;
    double m_SlideT;                        // time of the movement, see SLIDE_IN_END
    bool m_Leaving;
    CharacterSelectSingleLeave m_LeaveDirection;
    CharacterID m_SelectedCharacter;       // the character to load
    bool m_DeletePending;                  // the player is asked to confirm a deletion
    bool m_CharacterChosen;                // the selected game is being loaded
    RenderDisplayList m_MoneyLabelText;
    RenderDisplayList m_RankLabelText;
    RenderDisplayList m_LocationLabelText;
    RenderDisplayList m_ShipLabelText;
    RenderDisplayList m_TitleText;
    std::vector<CharSelectSingleEntry> m_Entries;
    bool m_LoadRequested;         // asks MenuNavState::Update to leave the intro base
    bool m_IntroBaseLeft;         // answer to m_LoadRequested

private:
    void UpdateScrollVisibility();
    // Null shows "-" and disables Load and Delete.
    void ShowDetails(const CharacterSet::CharacterInfo* info);
    // Fills both lists without Restart.fl.
    void RefillLists();
    void DeleteSelectedCharacter();
    // While the page moves, only the images of the buttons and the boxes are shown.
    void SetMoving(bool moving);
    void ShowButtonImages(bool show);
    void SetControlsActive(bool active);
    void PlaceBoxes();
    // Starts the movement out.
    void BeginLeave(CharacterSelectSingleLeave direction);
    // index is below STATIC_COUNT.
    CWin3D*& StaticSlot(int index);

    CPageCharacterSelectSingle(const CPageCharacterSelectSingle&) = delete;
    CPageCharacterSelectSingle& operator=(const CPageCharacterSelectSingle&) = delete;
};

CPageCharacterSelectSingle& GetPageCharacterSelectSingle();
