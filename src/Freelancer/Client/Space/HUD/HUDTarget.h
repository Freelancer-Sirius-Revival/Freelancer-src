// The target panel, section [Target] of hud.ini, and the brackets around the subtarget on its
// view.
//
// Retail: freelancer.exe, Client\space\HUD_Target.cpp.

#pragma once

#include "HUDTargetBase.h"
#include "PanelRowControl.h"
#include "Common/RenderDisplayList.h"

// Brackets that shrink around a new subtarget.
struct HUDSubTargetFlash
{
    unsigned short SubID;
private:
    float m_Timer;
    float m_Duration;
    float m_BaseSize;
    float m_CornerFrac;
    float m_TickFrac;
    float m_TickLenFrac;
    unsigned char m_Color[4];

public:
    HUDSubTargetFlash();


    // Another newSubID starts the brackets again and plays a sound.
    void Update(float deltaSeconds, unsigned short newSubID);

    // screenPos is in pixels of the camera and is rounded.
    void Draw(CSpaceCamera* camera, float* screenPos) const;

    // Pixels.
    void DrawBracket(const float* screenPos, float halfSize) const;
};

// What the open panel shows.
enum TargetPanelMode : int
{
    TARGET_PANEL_CONTACT_LIST = 0,
    TARGET_PANEL_TARGET = 1,
    TARGET_PANEL_FORMATION = 2,
    TARGET_PANEL_NOT_SHOWN = 3,
};

// A view of the player's target with its name and subtarget, buttons for actions, and the contact
// and formation lists. The section [Target] has no keys.
// Retail: freelancer.exe, class HUD_Target.
class CHUDTarget : public CHUDTargetBase, public CButtonScaler
{
public:
    explicit CHUDTarget(INIReader& reader);
    ~CHUDTarget() override;

    // Opens or closes the panel. Nothing happens while it moves.
    void ToggleExpanded() override;
    void HideExpandedControls(bool hide) override;
    void DrawViewObject() override;
    void UpdateLabels() override;
    void OnViewObjectChanged() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(const Win3DMouseEvent* event) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void OnMoveFinished() override;
    void OnScaleFinished() override;

    bool OnEvent(unsigned msgID) override;

    void SetMode(TargetPanelMode newMode);
    // Shows the contact that was double-clicked in the contact list. The list stays open when the
    // panel always shows the view of the target ([TargetPanel] always_show_wireframe).
    void ShowClickedContact();
    // Without raw TARGET_PANEL_NOT_SHOWN while the panel is closed or moves.
    TargetPanelMode GetMode(bool raw) const;
    void OpenScanner();
    // USER_RADIO, from the key and the comm button. Not for the ship of a player.
    void HailFromRadioCommand();
    // The request of the player for a trade is answered or withdrawn. Also without a panel.
    static void OnTradeRequestEnded();

private:
    void OnClick(const CWinControl* sender);
    void ShowFallbackLabels(const CSimple* simple, const CShip* ship, bool show);
    void DropInvalidTarget();
    void FollowPlayerTarget();
    void ShowListModeControls();
    void ShowTargetModeControls();
    void ToggleScanner();
    void OpenPanel(TargetPanelMode mode);
    void SwitchToTarget();
    void UpdateFormationButton();
    void HideTargetDetails();
    void InviteTargetToGroup();
    void RequestTrade();
    void UpdateButtons(bool full);
    void UpdateRankLine(const CShip* viewShip);
    void UpdateScanButton(const CShip* viewShip);
    void UpdateTradeButton();
    // Drops a target that no longer exists. Returns the target of the player's ship.
    IObjRW* SyncPlayerTarget();
    void SelectSubTarget(bool next);
    void SelectNextSubTarget();
    void SelectPreviousSubTarget();
    void StepSubTarget(int step);
    // Returns the number of entries.
    int RebuildSubTargets(std::map<unsigned short, long>* map);
    std::wstring GetSubTargetName() const;
    // Goes on with the first hardpoint after the last one.
    void NextHardpointScreenPos(Vector* outScreen);
    void DrawScanSweep();

public:
    void AddHardpointName(const char* name) { m_HardpointNames.push_back(std::string(name)); }

private:
    // The button of the shown mode is lit.
    void LightModeButtons();
    CNNTextControl* m_ShipName;
    CNNTextControl* m_SubtargetName;
    CWinControl* m_ScanButton;
    CWinControl* m_TractorButton;
    CWinControl* m_TradeButton;
    CWinControl* m_PreviousButton;
    CWinControl* m_NextButton;
    CWinControl* m_CommButton;
    CWinControl* m_RequestGroupButton;
    CWinControl* m_CloseButton;
    // The start of the line in the chat for a trade request.
    RenderDisplayList m_StyleList;
    HUDSubTargetFlash m_SubTargetFlash;
    float m_LabelRefreshTimer;               // Seconds.
    bool m_HadViewObject;
    std::map<unsigned short, long> m_SubTargets; // Subtarget id and root instance of the part.
    int m_SubTargetCursor;
    int m_SubTargetCount;
    std::vector<std::string> m_HardpointNames;
    int m_HardpointCount;
    int m_HardpointCursor;
    bool m_ScannerOpen;
    Vector m_SweepFrom = {0.0f, 0.0f, 0.0f};
    Vector m_SweepTo = {0.0f, 0.0f, 0.0f};
    float m_SweepTime;
    bool m_SweepRestart;
    enum { SWEEP_TRAIL_CAPACITY = 10 };
    Vector m_SweepTrail[SWEEP_TRAIL_CAPACITY];
    int m_SweepTrailCount;
    CWinControl* m_MinimizedFrame;
    CWinControl* m_ContactListButton;
    CWinControl* m_TargetButton;
    CWinControl* m_NextEnemyButton;
    CWinControl* m_FormationButton;
    // The buttons that both the closed and the open panel have.
    std::vector<PanelRowControl> m_RowControls;
    TargetPanelMode m_Mode;
    TargetPanelMode m_ShownMode;
    bool m_FormationAvailable;
    CWinControl* m_RankText;
    float m_ShownRank;
    float m_Rank;
    bool m_ClearPlayerTarget;               // The target is hostile. When it is lost, the closest enemy
                                            // follows.
    IFont* m_SmallFont;
    IFont* m_PlayerNameFont;
    bool m_FirstUpdate;

private:
    CHUDTarget(const CHUDTarget&) = delete;
    CHUDTarget& operator=(const CHUDTarget&) = delete;
};

// Null when there is no panel.
extern CHUDTarget* g_HUDTargetPanel;
