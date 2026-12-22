// The NeuroNet bar: the icons for nav map, inventory, mission log, player info, help and, in
// multiplayer, chat and group. An icon slides out and opens its panel. There is one instance,
// g_NNMainButton (NNModal.h).
//
// Retail: freelancer.exe, Client\nn\NN_MainButton.cpp, class NN_MainButton.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

enum NNPanelIndex
{
    NN_PANEL_NAV_MAP,
    NN_PANEL_INVENTORY,
    NN_PANEL_MISSION_LOG,
    NN_PANEL_PLAYER_INFO,
    NN_PANEL_HELP,
    NN_PANEL_CHAT,
    NN_PANEL_GROUP,
    NN_PANEL_COUNT
};

enum GroupButtonMesh
{
    GROUP_BUTTON_MESH_REQUEST = 0,
    GROUP_BUTTON_MESH_TRADE_REQUEST = 1,
    GROUP_BUTTON_MESH_GROUP_REQUEST = 2
};

// retail: NN_MainButton
class CNNMainButton : public CWinControl, public CEventHandler, public CButtonMover, public CButtonScaler
{
public:
    // Sets g_NNMainButton, the destructor clears it.
    CNNMainButton();
    ~CNNMainButton() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // Suppresses tooltips during an animation.
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    bool OnEvent(unsigned msgID) override;

    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // The position of the panel's button while the panel is open.
    void SetPanelOrigin(int panelID, Vector const* origin);
    CWinControl* GetPanelButton(int panelID) const;
    // Does nothing during an animation. Another open panel is closed first.
    void OpenPanel(CWinControl* button, int panelID);
    // Drops the open button without an animation.
    void ResetPanel();
    void ClosePanel();
    void MakeScaledBackground(float scale);
    bool HasActivePanel() const;
    // Red while alert is set.
    void SetGroupButtonAlert(bool alert);
    void SetGroupButtonMesh(GroupButtonMesh mode);
    void FreeScaledBackground();
    void SetInfoCardLayout();
    void SetForceMissionLog(bool force);
    bool GetForceMissionLog() const;

    CWinControl* GetOpenButton() const { return m_OpenButton; }
    CWinControl* GetClosingButton() const { return m_ClosingButton; }

private:
    CWinControl* m_NavmapButton;
    CWinControl* m_InventoryButton;
    CWinControl* m_MissionLogButton;
    CWinControl* m_PlayerInfoButton;
    CWinControl* m_ChatButton;          // multiplayer only
    CWinControl* m_GroupButton;         // multiplayer only
    CWinControl* m_HelpButton;
    CWinControl* m_NavmapRoot;
    CWinControl* m_InventoryRoot;
    CWinControl* m_MissionLogRoot;
    CWinControl* m_PlayerInfoRoot;
    CWinControl* m_ChatRoot;            // multiplayer only
    CWinControl* m_GroupRoot;           // multiplayer only
    CWinControl* m_HelpRoot;
    CWinControl* m_OpenButton;
    int m_OpenPanelID;
    int m_SavedToolTipIDs;
    CWinControl* m_Buttons[NN_PANEL_COUNT];
    CWinControl* m_Roots[NN_PANEL_COUNT];
    Vector m_OpenTarget[NN_PANEL_COUNT];
    Vector m_PanelOrigin[NN_PANEL_COUNT];
    float m_PanelScale[NN_PANEL_COUNT];
    Vector m_BackgroundPosition[NN_PANEL_COUNT];
    CWinControl* m_ScaledBackground;
    CWinControl* m_ClosingButton;
    int m_ClosingPanelID;
    int m_ClosingToolTipIDs;
    Vector m_ClosingStart;
    CWinControl* m_QueuedButton;
    int m_QueuedPanelID;
    // The next animation uses the info card layout of the inventory.
    bool m_InfoCardLayout;
    // Update opens the inventory when the dealer window is gone.
    bool m_InventoryAfterDealer;
    // Update opens the inventory beside the dealer window when the animation is over.
    bool m_InventoryWithDealer;
    // Set by the story star: in multiplayer Update opens the mission log, and the bar is also drawn
    // under the letterbox.
    bool m_ForceMissionLog;

private:
    // A root is lit while its button is open or closing.
    void UpdateRootHighlights();

    CNNMainButton(CNNMainButton const&) = delete;
    CNNMainButton& operator=(CNNMainButton const&) = delete;
};

// While set, the open panel stays when the HUD stops picking or NN_Exit opens.
extern bool g_NNKeepPanelOpen;
