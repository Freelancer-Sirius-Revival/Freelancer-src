// The options window: the key map, the option pages of interface/optlist.ini and the credits. It is
// opened by CNNPause and, in the main menu, by CPageOptions.
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#pragma once

#include "Core/RenderMgr.h"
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
    static constexpr int UNSET = -1;

    // String id of the caption, also the key of the option. The options for the display mode have
    // ids of their own (NNPreferencesInternal.h).
    int ID = UNSET;
    int InfoIDs = UNSET;    // string id of the tooltip
    int DefaultValue = UNSET;
    int Minimum = UNSET;
    int Maximum = UNSET;
    bool Slider = false;    // else a toggle
    bool DisabledInGame = false;
    bool Header = false;    // caption only

    // seed also sets the value of the option.
    void ParseLine(INIReader const& reader, bool seed);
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

// The controls of a line of the key map.
struct KeyRowControls
{
    CNNTextControl* Command = nullptr;
    CNNTextControl* Key = nullptr;
    CNNTextControl* AltKey = nullptr;
    CWireButtonControl* KeyButton = nullptr;
    CWireButtonControl* AltKeyButton = nullptr;

    void SetTextsShown(bool shown);
    void SetButtonsShown(bool shown);
};

// The controls of a line of an option page. Each option uses only some of them.
struct OptionRowControls
{
    CNNTextControl* Title = nullptr;       // instead of the caption in a line that is a header
    CNNTextControl* Caption = nullptr;
    CNNButtonControl* Toggle = nullptr;
    CNNTextControl* ToggleText = nullptr;
    CUIScroll* Slider = nullptr;
    CNNTextControl* SliderTextLeft = nullptr;
    CNNTextControl* SliderTextRight = nullptr;
    CNNTextControl* Value = nullptr;       // of the slider
    CWireButtonControl* Button = nullptr;  // applies the selected resolution
    CNNTextControl* ButtonText = nullptr;

    void Hide();
    void HideAllButCaption();
    void ShowToggle(bool on);
    void SetGreyed(bool greyed);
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
    ~CNNPreferences() override;

    // data is null when the window opens in the game.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char const* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // Sets the graphics options from the score of the machine.
    static bool SeedGraphicsDefaults();

    bool IsClosed() const { return m_Closed; }

private:
    // The groups of keylist.ini (group_num 0 to 2), one tab each.
    static constexpr int KEY_GROUP_COUNT = 3;

    bool m_Closed = false;
    bool m_InGame = false;
    bool m_SeedMode = false;
    // The mode of the resolution control, and the one that Cancel restores.
    PrefVideoMode m_SelectedMode = {};
    PrefVideoMode m_CurrentMode = {};
    // What the display had when m_Modes was filled.
    PrefVideoMode m_ListedDisplay = {};
    DisplayModeOptions m_ListedOptions = {};
    bool m_DisplayListed = false;   // else the next Update lists the modes again
    CWinControl* m_BigBox = nullptr;   // main menu only
    CNNTextControl* m_Title = nullptr;
    CWinControl* m_CloseButton = nullptr; // in game only
    CNNButtonControl* m_PageButtons[PREF_PAGE_BUTTON_COUNT] = {}; // by PrefPage
    CNNTextControl* m_PageTexts[PREF_PAGE_BUTTON_COUNT] = {}; // by PrefPage
    KeyRowControls m_KeyRows[PREF_KEY_ROWS];
    CWireStaticControl* m_StaticRows[PREF_KEY_SEPARATORS] = {};
    CUIScroll* m_KeyScroll = nullptr;
    CNNTextControl* m_PrimaryKeyHeading = nullptr;
    CNNTextControl* m_SecondaryKeyHeading = nullptr;
    CWireButtonControl* m_GroupButtons[KEY_GROUP_COUNT] = {};
    CNNTextControl* m_GroupTexts[KEY_GROUP_COUNT] = {};
    CWinControl* m_SetKeyFrame = nullptr;
    CNNTextControl* m_DialogText[3] = {};
    CWireButtonControl* m_OverwriteButton = nullptr;
    CWireButtonControl* m_DialogCancelButton = nullptr;
    CNNTextControl* m_DialogButtonText[2] = {};
    std::vector<PrefOption> m_InterfaceOptions;
    std::vector<PrefOption> m_AudioOptions;
    std::vector<PrefOption> m_VideoOptions;
    CUIScroll* m_VideoModeCycle = nullptr;
    CWireStaticControl* m_VideoTextFrame = nullptr;
    CWireStaticControl* m_VideoCycleFrame = nullptr;
    CNNTextControl* m_VideoModeText = nullptr;
    OptionRowControls m_OptionRows[PREF_OPTION_ROWS];
    CWireStaticControl* m_StaticBar = nullptr;
    CWireButtonControl* m_CancelButton = nullptr;
    CNNTextControl* m_CancelText = nullptr;
    CWireButtonControl* m_DefaultsButton = nullptr;
    CNNTextControl* m_DefaultsText = nullptr;
    float m_Snapshot[PREF_OPTION_ROWS] = {};
    CRichTextWin* m_CreditsText = nullptr;
    PrefPage m_CurPage = PREF_PAGE_KEY_MAP;
    PrefPage m_ReqPage = PREF_PAGE_KEY_MAP;
    std::vector<KeyRow> m_KeyGroups[KEY_GROUP_COUNT];
    int m_CurGroup = 0;
    double m_Anim = -2.0;             // the position of the slide; 1 when the window is open
    bool m_Dirty = false;
    bool m_Creating = false;
    bool m_ConfirmMode = false;
    bool m_CursorDrawFlag = false;    // the cursor flag before the window opened
    bool m_KeyCapture = false;
    bool m_VideoConfirm = false;
    KeyRow m_CaptureRow = {};
    bool m_CaptureAlt = false;
    bool m_ConflictAlt = false;
    int m_ConflictRow = -1;           // -1 without a conflict
    int m_ConflictCategory = 0;
    unsigned m_ConflictCommand = 0;
    double m_FlipAngle = 0.0;
    bool m_Flipping = false;
    bool m_FlipHalf = false;
    bool m_ClosingAnim = false;
    double m_CreditsScroll = 0.0;
    double m_ConfirmCountdown = 0.0;
    bool m_ApplyingPreset = false;
    PrefVideoMode m_Modes[PREF_VIDEO_MODE_COUNT] = {};
    bool m_ModeAvail[PREF_VIDEO_MODE_COUNT] = {};
    int m_ModeCount = 0;
    int m_CycleIndex[PREF_VIDEO_MODE_COUNT] = {};
    bool m_BigVram = false;

private:
    void SlidePageColumn();
    void SlideOpen(double dt);
    void SlideClosed(double dt);
    void TurnPage(double dt);
    void CountDownVideoConfirmation(double dt);
    void HideDialogControls();
    void EndKeyCapture();
    void ClearDirty();
    void FinishPageConfirmation();
    void ShowControlTip(CWin3D const* source);
    void HandlePageConfirmation(CWin3D const* source);
    void HandleVideoConfirmation(CWin3D const* source);
    void KeepVideoMode();
    void RestoreVideoMode();
    void CloseVideoConfirmation();
    void HandleKeyConfirmation(CWin3D const* source);

    // Null when the current page shows no options.
    std::vector<PrefOption> const* CurrentOptions() const;
    int ResolutionRow() const;
    void SelectDefaultResolution();
    void HandleSliderChange(CWin3D const* source, int value);
    // The test sound of a volume slider plays while the slider moves.
    void StopTestSound(CWin3D const* slider);
    void OnClick(CWin3D const* source);
    void HandleKeyMapClick(CWin3D const* source);
    void HandleOptionClick(CWin3D const* source, std::vector<PrefOption> const& options);
    void RequestPage(PrefPage page);

    void CreateFrame();
    void CreateTitle();
    void CreatePageColumn();
    void CreateOptionRows();
    void CreateOptionButtons();
    void CreateResolutionControl();
    void CreateKeyMapControls();
    void CreateKeyGroupTabs();
    void CreateKeyRow(int row);
    void CreateKeyMapHeadings();
    void CreateCreditsText();
    void CreateConfirmationDialog();

    void SetRowsHidden(bool hide);
    void ShowKeyDialog();
    void FindKeyConflict(int vk, unsigned mods);
    bool TryBindKey(int vk, unsigned mods);
    std::vector<KeyRow> const& CurrentKeyGroup() const;
    void SelectGroup(int group);
    void StartPageChange(PrefPage page);
    void ShowCurrentPage();
    void ShowKeyMapPage();
    void ShowOptionPage(unsigned titleIDs);
    void ShowCreditsPage();
    void LeaveKeyMapPage();
    void LeaveOptionPage(PrefPage page);
    void LeaveCreditsPage();
    void LeaveCurrentPage();
    void GotoRequestedPage();
    bool FindVideoMode(struct RenderMode* out, int width, int height, int bpp) const;
    void LoadKeyList(char const* path);
    void AddKeyRow(int commandID, int category);
    void FillKeyRows(int first);
    void BeginKeyCapture(int row, bool alt);
    bool LoadOptList(char const* path);
    void FillOptionPages();
    void ApplyDefaults(std::vector<PrefOption> const& options, bool skipHeaders);
    void ApplyPercent(int percent);
    void TakeSnapshot();
    void Revert(bool apply);
    // Selects the current video mode again. The control does not change when row is NO_ROW.
    void RevertVideoMode(int row);
    void MoveVideoModeCycleToRow(int index);
    void ShowApplyResolutionButton(OptionRowControls& controls);
    static void ShowDifficultyRow(OptionRowControls& controls, PerfOption const* option);
    static void ShowSoundElementsRow(OptionRowControls& controls);
    void ShowDetailPresetRow(OptionRowControls& controls);
    void RefreshRow(int index, PrefOption const& row);
    void RefreshRows(int id);
    void SetSliderOption(int id, int value, int row);
    // Sets each video option that has a range, and general_graphics.
    void ApplyDetailPreset(int value);
    // value is a position of the mode control. The text does not change when row is NO_ROW.
    void SelectVideoMode(int value, int row);
    // wanted can be m_CurrentMode, which changes here, so it is a copy.
    bool TryApplyVideoMode(PrefVideoMode wanted);
    void SetToggleOption(int id, int value, int row);
    void SetModeOption(int id, bool on);
    void UpdateDirty(int id, float value);
    void ShowRowTip(int row);
    void BuildModeList();
    void ProbeModes();
    // Lists the resolutions again after another program part has changed the display, for example
    // Alt+Enter.
    void FollowDisplayChange();
    void ShowConfirmDialog(bool show);
    void CancelChanges();
    void MarkKeyMapDirtyAndReload();
};
