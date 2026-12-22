// The options window: the key map, the option pages of interface/optlist.ini and the credits. It is
// opened by CNNPause and, in the main menu, by CPageOptions.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#pragma once

#include "Interface/KeyMap.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <vector>

class CNNButtonControl;
class CNNTextControl;
class CRichTextWin;
class CUIScroll;
class CWireButtonControl;
class CWireStaticControl;
class INIReader;
struct PerfOption;

// PREF_PAGE_CLOSE (the close or main menu button) and PREF_PAGE_ESCAPE are only requested, never
// entered.
enum PrefPage : int
{
    PREF_PAGE_KEY_MAP = 0,
    PREF_PAGE_INTERFACE = 1,
    PREF_PAGE_VIDEO = 2,
    PREF_PAGE_AUDIO = 3,
    PREF_PAGE_CREDITS = 4,
    PREF_PAGE_CLOSE = 5,
    PREF_PAGE_ESCAPE = 6
};

constexpr int PREF_PAGE_BUTTON_COUNT = 6;
constexpr int PREF_KEY_ROWS = 13;
constexpr int PREF_KEY_SEPARATORS = PREF_KEY_ROWS + 1;
constexpr int PREF_OPTION_ROWS = 14;

// A line of optlist.ini. A number that is not given is -1.
struct PrefOption
{
    int ID;                 // string id of the caption, also the key of the option
    int InfoIDs;            // string id of the tooltip
    int DefaultValue;
    int Minimum;
    int Maximum;
    bool Slider;           // else a toggle
    bool DisabledInGame;
    bool Header;           // caption only

    // seed also sets the value of the option.
    void ParseLine(INIReader& reader, bool seed);
};

enum KeyBindingKind : int
{
    KEY_BINDING_NONE = 0,           // no command
    KEY_BINDING_PRIMARY_ONLY = 1,
    KEY_BINDING_PRIMARY_AND_ALT = 2,
    KEY_BINDING_NO_PRIMARY = 3       // the command has no key
};

struct KeyRow
{
    KeyBindingLookup Primary;
    KeyBindingLookup Alt;
    int NameIDs;
    int InfoIDs;
    unsigned CommandID;
    KeyBindingKind BindingKind;
    bool Editable;
};

// m_Modes holds the resolutions with 16 bits, then those with 32 bits.
struct PrefVideoMode
{
    int Width;
    int Height;
    int Bpp;
};

// The resolutions of the device, at most 32 (see BuildWidescreenModeTable, Core/Widescreen.h).
constexpr int PREF_VIDEO_RESOLUTION_COUNT = 32;
constexpr int PREF_VIDEO_MODE_COUNT = PREF_VIDEO_RESOLUTION_COUNT * 2;

class CNNPreferences : public CWinControl
{
public:
    CNNPreferences();
    ~CNNPreferences() override;

    // data is null when the window opens in the game.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // Sets the graphics options from the score of the machine.
    static bool SeedGraphicsDefaults();

    bool IsClosed() const { return m_Closed; }

private:
    // The groups of keylist.ini (group_num 0 to 2), one tab each.
    static constexpr int KEY_GROUP_COUNT = 3;

    bool m_Closed;
    bool m_InGame;
    bool m_SeedMode;
    int m_SelWidth;
    bool m_SelColor32;
    CWinControl* m_BigBox;             // main menu only
    CNNTextControl* m_Title;
    CWinControl* m_CloseButton;        // in game only
    CNNButtonControl* m_PageButtons[PREF_PAGE_BUTTON_COUNT]; // by PrefPage
    CNNTextControl* m_PageTexts[PREF_PAGE_BUTTON_COUNT];    // by PrefPage
    CNNTextControl* m_CommandRows[PREF_KEY_ROWS];
    CNNTextControl* m_KeyRows[PREF_KEY_ROWS];
    CNNTextControl* m_KeyAltRows[PREF_KEY_ROWS];
    CWireStaticControl* m_StaticRows[PREF_KEY_SEPARATORS];
    CWireButtonControl* m_KeyBtnRows[PREF_KEY_ROWS];
    CWireButtonControl* m_KeyAltBtnRows[PREF_KEY_ROWS];
    CUIScroll* m_KeyScroll;
    CNNTextControl* m_PrimaryKeyHeading;
    CNNTextControl* m_SecondaryKeyHeading;
    // Only three of the four are used.
    CWireButtonControl* m_GroupButtons[4];
    CNNTextControl* m_GroupTexts[4];
    CWinControl* m_SetKeyFrame;
    CNNTextControl* m_DialogText[3];
    CWireButtonControl* m_OverwriteButton;
    CWireButtonControl* m_DialogCancelButton;
    CNNTextControl* m_DialogButtonText[2];
    std::vector<PrefOption> m_InterfaceOptions;
    std::vector<PrefOption> m_AudioOptions;
    std::vector<PrefOption> m_VideoOptions;
    CUIScroll* m_VideoModeCycle;
    CWireStaticControl* m_VideoTextFrame;
    CWireStaticControl* m_VideoCycleFrame;
    CNNTextControl* m_VideoModeText;
    CNNTextControl* m_OptTitleText[PREF_OPTION_ROWS];
    CNNTextControl* m_OptText[PREF_OPTION_ROWS];
    CNNButtonControl* m_OptToggle[PREF_OPTION_ROWS];
    CNNTextControl* m_OptToggleText[PREF_OPTION_ROWS];
    CUIScroll* m_OptScroll[PREF_OPTION_ROWS];
    CNNTextControl* m_ScrollTextLeft[PREF_OPTION_ROWS];
    CNNTextControl* m_ScrollTextRight[PREF_OPTION_ROWS];
    CNNTextControl* m_SmallText[PREF_OPTION_ROWS];
    CWireButtonControl* m_SmallButton[PREF_OPTION_ROWS];
    CNNTextControl* m_SmallButtonText[PREF_OPTION_ROWS];
    CWireStaticControl* m_StaticBar;
    CWireButtonControl* m_CancelButton;
    CNNTextControl* m_CancelText;
    CWireButtonControl* m_DefaultsButton;
    CNNTextControl* m_DefaultsText;
    float m_Snapshot[PREF_OPTION_ROWS];
    CRichTextWin* m_CreditsText;
    PrefPage m_CurPage;
    PrefPage m_ReqPage;
    std::vector<KeyRow> m_KeyGroups[KEY_GROUP_COUNT];
    int m_CurGroup;
    double m_Anim;                    // the position of the slide; Create sets -2
    bool m_Dirty;
    bool m_Creating;
    bool m_ConfirmMode;
    bool m_CursorDrawFlag;            // the cursor flag before the window opened
    bool m_KeyCapture;
    bool m_VideoConfirm;
    KeyRow m_CaptureRow;
    bool m_CaptureAlt;
    bool m_ConflictAlt;
    bool m_Conflict;
    int m_ConflictRow;
    int m_ConflictCategory;
    unsigned m_ConflictCommand;
    double m_FlipAngle;
    double m_FlipSpeed;
    bool m_Flipping;
    bool m_FlipHalf;
    bool m_ClosingAnim;
    double m_CreditsScroll;
    double m_CreditsSpeed;
    int m_CurWidth;
    bool m_CurColor32;
    double m_ConfirmCountdown;
    bool m_ApplyingPreset;
    PrefVideoMode m_Modes[PREF_VIDEO_MODE_COUNT];
    bool m_ModeAvail[PREF_VIDEO_MODE_COUNT];
    int m_ModeCount;
    int m_CycleIndex[PREF_VIDEO_MODE_COUNT];
    bool m_BigVram;
    // The list can hold two heights of one width, for example 1280x720 and 1280x960, so a mode is
    // identified by width, height and colour depth.
    int m_SelHeight;
    int m_CurHeight;

private:
    void HideDialogControls();
    void EndKeyCapture();
    void ClearDirty();
    void FinishPageConfirmation();
    void ShowControlTip(CWin3D* source);
    bool HandlePageConfirmation(CWin3D* source);
    bool HandleVideoConfirmation(CWin3D* source);
    bool HandleKeyConfirmation(CWin3D* source);

    int ResolutionRow() const;
    void SelectDefaultResolution();
    void HandleSliderChange(CWin3D* source, int value);
    void HandleKeyMapClick(CWin3D* source);
    void HandleOptionClick(CWin3D* source, std::vector<PrefOption> const& options);
    void RequestPage(PrefPage page);

    void EnterOptionPage(PrefPage page, unsigned titleIDs);

    void CreatePageColumn();
    void CreateOptionRows();
    void CreateOptionButtons();
    void CreateResolutionControl();
    void CreateKeyMapControls();
    void CreateConfirmationDialog();

    void SetRowsHidden(bool hide);
    void ShowKeyDialog();
    bool TryBindKey(int vk, unsigned mods);
    std::vector<KeyRow> GetCategoryRows(int category) const;
    void HideOptionRow(int index);
    void HideVideoConfirmDialog();
    CWinControl* ToggleTextSlot(int row);
    void SetOptionRowGreyed(int index, bool greyed);
    std::vector<KeyRow> GetCurGroupRows() const;
    void SelectGroup(int group);
    void EnterKeyMapPage();
    void EnterInterfacePage();
    void EnterVideoPage();
    void EnterAudioPage();
    void EnterCreditsPage();
    // Does nothing for PREF_PAGE_CLOSE and PREF_PAGE_ESCAPE.
    void EnterPage(PrefPage page);
    void LeaveKeyMapPage();
    void LeaveInterfacePage();
    void LeaveVideoPage();
    void LeaveAudioPage();
    void LeaveCreditsPage();
    void LeaveCurrentPage();
    void GotoRequestedPage();
    bool FindVideoMode(struct RenderMode* out, int width, int height, int bpp) const;
    void LoadKeyList(char const* path);
    void AddKeyRow(int commandID, int category);
    void FillKeyRows(int first);
    void BeginKeyCapture(int row, bool alt);
    bool LoadOptList(char const* path);
    void ApplyDefaults(std::vector<PrefOption> const& options, bool skipHeaders);
    void ApplyPercent(int percent);
    void TakeSnapshot();
    void Revert(bool apply);
    // Selects the current video mode again. The control does not change when row is NO_ROW.
    void RevertVideoMode(int row);
    void MoveVideoModeCycleToRow(int index);
    void ShowApplyResolutionButton(int index);
    void ShowDifficultyRow(int index, PerfOption const* option);
    void ShowSoundElementsRow(int index);
    void ShowDetailPresetRow(int index);
    void RefreshRows(int id);
    void SetSliderOption(int id, int value, int row);
    // Sets each video option that has a range, and general_graphics.
    void ApplyDetailPreset(int value);
    // value is a position of the mode control. The text does not change when row is NO_ROW.
    void SelectVideoMode(int value, int row);
    bool TryApplyVideoMode(int width, int height, bool color32);
    void SetToggleOption(int id, int value, int row);
    void UpdateDirty(int id, float value);
    void ShowRowTip(int row);
    void ProbeModes(int param1);
    void ShowConfirmDialog(bool show);
    void CancelChanges();
    void MarkKeyMapDirtyAndReload();
};
