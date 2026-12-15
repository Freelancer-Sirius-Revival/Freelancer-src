// The options window: the key map, the three option pages built from interface/optlist.ini, the
// credits, and the in-game close box.
//
// A CWinControl, opened through the "NN_Preferences" factory by CNNPause and by CPageOptions
// (the main menu).
//
// Retail: freelancer.exe, Client\nn\NN_Preferences.cpp, class NN_Preferences.

#pragma once

// Openers: CNNPause's options action (payload 0 -> in game) and CPageOptions::Create
// (payload 1 -> main menu); CPageOptions polls IsClosed.
//
// Pages (m_CurPage / m_ReqPage): PrefPage below; the video mode cycle lives on the interface
// page.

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

// CNNPreferences::m_CurPage / m_ReqPage. PREF_PAGE_CLOSE (the close button or main menu
// button) and PREF_PAGE_ESCAPE only ever occur as the requested page.
enum PrefPage
{
    PREF_PAGE_KEY_MAP = 0,
    PREF_PAGE_INTERFACE = 1,  // m_InterfaceOptions
    PREF_PAGE_VIDEO = 2,      // m_VideoOptions
    PREF_PAGE_AUDIO = 3,      // m_AudioOptions
    PREF_PAGE_CREDITS = 4,
    PREF_PAGE_CLOSE = 5,
    PREF_PAGE_ESCAPE = 6
};

constexpr int PREF_PAGE_BUTTON_COUNT = 6;
constexpr int PREF_KEY_ROWS = 13;
constexpr int PREF_KEY_SEPARATORS = PREF_KEY_ROWS + 1;
constexpr int PREF_OPTION_ROWS = 14;

// One optlist.ini row; LoadOptList initialises every int to -1 and every byte to 0.
struct PrefOption
{
    int ID;                 // ids of the caption, also the option's key
    int InfoIDs;            // the rollover text
    int DefaultValue;            // -1: none
    int Minimum;
    int Maximum;
    unsigned char Slider;  // slider (else toggle)
    unsigned char DisabledInGame;
    unsigned char Header;  // caption only

    // One optlist.ini "option" line into the row; seed also seeds the matching perf option.
    void ParseLine(INIReader& reader, bool seed);
};

// KeyRow::BindingKind.
enum KeyBindingKind
{
    KEY_BINDING_NONE = 0,           // no command
    KEY_BINDING_PRIMARY_ONLY = 1,
    KEY_BINDING_PRIMARY_AND_ALT = 2,  // has an alternate binding
    KEY_BINDING_NO_PRIMARY = 3       // no primary binding found
};

// One key map row -- the primary and the alternate binding and the command data.
struct KeyRow
{
    KeyBindingLookup Primary;
    KeyBindingLookup Alt;
    int NameIDs;
    int InfoIDs;
    unsigned CommandID;
    int BindingKind;      // KeyBindingKind
    unsigned char Editable;
};

// One entry of m_Modes: the resolutions at 16 bpp, then at 32.
struct PrefVideoMode
{
    int Width;
    int Height;
    int Bpp;
};

// The record IRenderPipeline::GetDisplayModeEnum fills (Index through Format).
struct PipelineDisplayMode
{
    int Index;
    int Width;
    int Height;
    int RefreshRate;
    int Format;      // PixelFormatFromD3D(0) before the call
    // Seeded with PixelFormatFromD3D(0) before the call; the pipeline does not write it; never
    // read.
    int Field14;
};

// The resolutions come from the device instead of the original's fixed five, so the table
// grows (the original has 5). At most 32 resolutions in all: those of the desktop's shape (up to all 32 on a 4:3 desktop,
// where the original's five are among them), the original's five not among them and the
// running mode (see BuildWidescreenModeTable, Core/Widescreen.h).
constexpr int PREF_VIDEO_RESOLUTION_COUNT = 32;
constexpr int PREF_VIDEO_MODE_COUNT = PREF_VIDEO_RESOLUTION_COUNT * 2;

class CNNPreferences : public CWinControl
{
public:
    CNNPreferences();
    ~CNNPreferences() override;

    // data == null -> opened in game.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The machine-score seeding of the graphics defaults.
    static bool SeedGraphicsDefaults();

    bool IsClosed() const { return m_Closed != 0; }

private:
    // The unused members of the original are left out, as noted below.
    unsigned char m_Closed;
    unsigned char m_InGame;
    unsigned char m_SeedMode;
    int m_SelWidth;
    unsigned char m_SelColor32;      // the chosen mode is 32-bit colour
    CWinControl* m_BigBox;             // "big box" (main menu only)
    // The original has two pointers here that nothing writes or reads.
    CNNTextControl* m_Title;           // "Screen Title"
    CWinControl* m_CloseButton;        // "PreferencesCloseButton" (in game only)
    CNNButtonControl* m_PageButtons[PREF_PAGE_BUTTON_COUNT]; // keymap, interface, Video, Audio, Credits, MainMenu
    CNNTextControl* m_PageTexts[PREF_PAGE_BUTTON_COUNT];    // the same order
    CNNTextControl* m_CommandRows[PREF_KEY_ROWS]; // "ICommand_Row%d"
    CNNTextControl* m_KeyRows[PREF_KEY_ROWS];     // "IKey_Row%d"
    CNNTextControl* m_KeyAltRows[PREF_KEY_ROWS];  // "IKey_alt_Row%d"
    CWireStaticControl* m_StaticRows[PREF_KEY_SEPARATORS]; // "Istatics_Row%d"
    CWireButtonControl* m_KeyBtnRows[PREF_KEY_ROWS];    // "IBtn_Row%d"
    CWireButtonControl* m_KeyAltBtnRows[PREF_KEY_ROWS]; // "IBtn_alt_Row%d"
    CUIScroll* m_KeyScroll;            // "keymap_scroll"
    CNNTextControl* m_PrimaryKeyHeading;
    CNNTextControl* m_SecondaryKeyHeading;
    // The group tabs: two arrays of four of which three are used (the original walks both with
    // one pointer).
    CWireButtonControl* m_GroupButtons[4]; // "IGroup_Btn_Row%d"
    CNNTextControl* m_GroupTexts[4];   // "IGroup_Txt_Row%d"
    CWinControl* m_SetKeyFrame;        // "SetKeyFrame"
    CNNTextControl* m_DialogText[3];   // Text1..3
    CWireButtonControl* m_OverwriteButton;
    CWireButtonControl* m_DialogCancelButton;
    CNNTextControl* m_DialogButtonText[2];
    std::vector<PrefOption> m_InterfaceOptions;  // PREF_PAGE_INTERFACE
    // The original has a vector here that is constructed and destroyed only.
    std::vector<PrefOption> m_AudioOptions;  // PREF_PAGE_AUDIO
    // The original has a vector here that is constructed and destroyed only.
    std::vector<PrefOption> m_VideoOptions;  // PREF_PAGE_VIDEO
    // The original has a vector here that is constructed and destroyed only.
    CUIScroll* m_VideoModeCycle;       // "video_mode_cycle"
    CWireStaticControl* m_VideoTextFrame;
    CWireStaticControl* m_VideoCycleFrame;   // "video_mode_box2"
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
    int m_CurPage;
    int m_ReqPage;
    std::vector<KeyRow> m_KeyGroups[3];
    int m_GroupNameIDs[3];
    int m_CurGroup;
    double m_Anim;                    // -2.0 from Create
    unsigned char m_Dirty;
    unsigned char m_Creating;
    unsigned char m_ConfirmMode;     // the "apply changes?" dialog
    unsigned char m_CursorDrawFlag;   // restored on closing the in-game window
    unsigned char m_KeyCapture;
    unsigned char m_VideoConfirm;
    KeyRow m_CaptureRow;
    unsigned char m_CaptureAlt;
    unsigned char m_ConflictAlt;
    unsigned char m_Conflict;
    int m_ConflictRow;
    int m_ConflictCategory;
    unsigned m_ConflictCommand;
    double m_FlipAngle;
    double m_FlipSpeed;
    unsigned char m_Flipping;
    unsigned char m_FlipHalf;
    unsigned char m_ClosingAnim;
    double m_CreditsScroll;
    double m_CreditsSpeed;
    int m_CurWidth;
    unsigned char m_CurColor32;      // the current mode is 32-bit colour
    double m_ConfirmCountdown;
    unsigned char m_ApplyingPreset;
    PrefVideoMode m_Modes[PREF_VIDEO_MODE_COUNT];
    unsigned char m_ModeAvail[PREF_VIDEO_MODE_COUNT];
    int m_ModeCount;
    int m_CycleIndex[PREF_VIDEO_MODE_COUNT];
    unsigned char m_BigVram;
    // The heights belonging to m_SelWidth and m_CurWidth. The original identifies a mode by its
    // width and the 32-bit flag, since its list has one height per width; this list can hold
    // two heights of one width (1280x720 and 1280x960), so the page compares the height as
    // well.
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
    void RequestPage(int page);

    void EnterOptionPage(PrefPage page, unsigned titleIDs);

    void CreatePageColumn();
    void CreateOptionRows();
    void CreateOptionButtons();
    void CreateResolutionControl();
    void CreateKeyMapControls();
    void CreateConfirmationDialog();

    // Hide / show the current page's row widgets.
    void SetRowsHidden(bool hide);
    // Show the set-key / confirm dialog.
    void ShowKeyDialog();
    // Try to bind the captured command to (vk, mods).
    bool TryBindKey(int vk, unsigned mods);
    // A copy of m_KeyGroups[category] (3: the empty static).
    std::vector<KeyRow> GetCategoryRows(int category) const;
    // Every widget of option row index hidden.
    void HideOptionRow(int index);
    // The video confirm dialog hidden, the rows shown and the option texts clickable again.
    void HideVideoConfirmDialog();
    // The toggle text of row; a negative row reaches back into the toggle buttons.
    CWinControl* ToggleTextSlot(int row);
    // The colours and enabled states of option row index, greyed or live.
    void SetOptionRowGreyed(int index, bool greyed);
    // The same for m_CurGroup.
    std::vector<KeyRow> GetCurGroupRows() const;
    void SelectGroup(int group);
    void EnterKeyMapPage();
    void EnterInterfacePage();
    void EnterVideoPage();
    void EnterAudioPage();
    void EnterCreditsPage();
    void LeaveKeyMapPage();
    void LeaveInterfacePage();
    void LeaveVideoPage();
    void LeaveAudioPage();
    void LeaveCreditsPage();
    // The five-way switch every page change uses.
    void LeaveCurrentPage();
    void GotoRequestedPage();
    bool FindVideoMode(struct RenderMode* out, int width, int height, int bpp) const;
    void LoadKeyList(char const* path);
    void AddKeyRow(int commandID, int category);
    void FillKeyRows(int first);
    void BeginKeyCapture(int row, bool alt);
    // Each option line through PrefOption::ParseLine.
    bool LoadOptList(char const* path);
    // The default of every row of options that has one.
    void ApplyDefaults(std::vector<PrefOption> const& options, bool skipHeaders);
    void ApplyPercent(int percent);
    void TakeSnapshot();
    void Revert(bool apply);
    // The rows of RefreshRows that show more than their option's value.
    void MoveVideoModeCycleToRow(int index);
    void ShowApplyResolutionButton(int index);
    void ShowDifficultyRow(int index, PerfOption const* option);
    void ShowSoundElementsRow(int index);
    void ShowDetailPresetRow(int index);
    void RefreshRows(int id);
    void SetSliderOption(int id, int value, int row);
    // The original takes no height.
    bool TryApplyVideoMode(int width, int height, unsigned char color32);
    void SetToggleOption(int id, int value, int row);
    void UpdateDirty(int id, float value);
    void ShowRowTip(int row);
    void ProbeModes(int unused);
    void ShowConfirmDialog(bool show);
    void CancelChanges();
    // Dirty, cancel enabled, reload the keylist, refill.
    void MarkKeyMapDirtyAndReload();
};
