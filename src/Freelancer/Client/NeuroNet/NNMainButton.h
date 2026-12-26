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
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // The position of the panel's button while the panel is open.
    void SetPanelOrigin(int panelID, const Vector* origin);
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
    CWinControl* m_OpenButton = nullptr;
    int m_OpenPanelID = 0;
    int m_SavedToolTipIDs = 0;
    // By NNPanelIndex. Null for the panels of multiplayer in single player.
    CWinControl* m_Buttons[NN_PANEL_COUNT] = {};
    CWinControl* m_Roots[NN_PANEL_COUNT] = {};
    Vector m_PanelOrigin[NN_PANEL_COUNT] = {};
    CWinControl* m_ScaledBackground = nullptr;
    CWinControl* m_ClosingButton = nullptr;
    int m_ClosingToolTipIDs = 0;
    Vector m_ClosingStart = {0.0f, 0.0f, 0.0f};
    CWinControl* m_QueuedButton = nullptr;
    int m_QueuedPanelID = 0;
    // The next animation uses the info card layout of the inventory.
    bool m_InfoCardLayout = false;
    // Update opens the inventory when the dealer window is gone.
    bool m_InventoryAfterDealer = false;
    // Update opens the inventory beside the dealer window when the animation is over.
    bool m_InventoryWithDealer = false;
    // Set by the story star: in multiplayer Update opens the mission log, and the bar is also drawn
    // under the letterbox.
    bool m_ForceMissionLog = false;

private:
    void CreatePanelButtons(NNPanelIndex slot);
    bool IsAnimating() const;
    // Of the background and the button of a panel in the current layout.
    float GetPanelScale(int panelID) const;
    Vector GetOpenTarget(int panelID) const;
    // A root is lit while its button is open or closing.
    void UpdateRootHighlights();

    CNNMainButton(const CNNMainButton&) = delete;
    CNNMainButton& operator=(const CNNMainButton&) = delete;
};

// While set, the open panel stays when the HUD stops picking or NN_Exit opens.
extern bool g_NNKeepPanelOpen;
