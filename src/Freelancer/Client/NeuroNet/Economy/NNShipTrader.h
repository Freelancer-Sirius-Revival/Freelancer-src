// The ship dealer of a base: up to three ships and the player's own. The selected one is shown in
// 3D with its data.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "BaseMarket.h"

#include <stddef.h>
#include <stdint.h>

struct CGoodInfo;
class CRichTextWin;
class CShipViewControl;

enum ShipTraderRowStatus
{
    SHIP_ROW_BUYABLE = 0,
    SHIP_ROW_RANK_TOO_LOW = 1,
    SHIP_ROW_REPUTATION_TOO_LOW = 2
};

// Create fails when the base sells no ship.
class CNNShipTrader : public CWinControl, public CEventHandler
{
public:
    CNNShipTrader();
    ~CNNShipTrader() override;

    bool Create(CWin3D* newParent, void* data) override;
    // A new rank can unlock ships.
    void Update() override;
    void Draw() override;
    // Returns false, also for Escape, which closes the window.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t extra) override;

    bool OnEvent(unsigned msgID) override;

    // row can be CURRENT_SHIP_ROW.
    void SelectRow(int row);
    // Tests rank and reputation again and sorts the rows. The selected ship stays selected.
    void RefreshRows();

private:
    static int const MAX_SHIP_ROWS = 3;
    static int const CURRENT_SHIP_ROW = -2;
    static int const NO_ROW = -1;

    CWinControl* m_CancelButton;
    CWinControl* m_NameFrames[MAX_SHIP_ROWS];
    CWinControl* m_NameIconFrames[MAX_SHIP_ROWS];
    CWinControl* m_ShipMeshes[MAX_SHIP_ROWS];
    CWinControl* m_ShipNames[MAX_SHIP_ROWS];
    CWinControl* m_ShipPrices[MAX_SHIP_ROWS];
    CShipViewControl* m_ShipView;
    CRichTextWin* m_InfoFacts;
    CRichTextWin* m_InfoStats;
    CRichTextWin* m_InfoValues;
    CWinControl* m_BuyButton;
    CWinControl* m_ViewName;
    CWinControl* m_ViewClass;
    CWinControl* m_BuyText;
    CWinControl* m_PlayerCash;
    CWinControl* m_WelcomeText;
    CWinControl* m_WelcomeLine;
    CWinControl* m_WelcomeHelp;
    CWinControl* m_ErrorHelp;
    int m_PlayerWorth;                  // credits and the value of ship and loadout
    int m_RowPrices[MAX_SHIP_ROWS];               // with the addons
    CGoodInfo const* m_RowPackages[MAX_SHIP_ROWS];  // null when the ship is unknown
    unsigned m_RowGoodIDs[MAX_SHIP_ROWS];
    int m_RowCount;                     // at most MAX_SHIP_ROWS
    int m_Selected;                     // can be CURRENT_SHIP_ROW
    int m_Hovered;
    CWinControl* m_CurrentShipButton;   // null without a ship
    CWinControl* m_CurrentShipFrame;
    CWinControl* m_CurrentShipMesh;
    bool m_DragStart;
    int m_CurrentShipClass;
    int m_RowShipClasses[MAX_SHIP_ROWS];
    float m_BaseFeeling;                // -1 to 1
    ShipTraderRowStatus m_RowStatus[MAX_SHIP_ROWS];
    int m_RowRequiredLevels[MAX_SHIP_ROWS];
    int m_RowIndices[MAX_SHIP_ROWS];              // the position in the list of ships that the base sells
    int m_RankLevel;                    // at the latest RefreshRows
    char const* m_RowMeshPaths[MAX_SHIP_ROWS];    // "" without an icon
    int m_RowNameIDs[MAX_SHIP_ROWS];
    CWinControl* m_RowClassTexts[MAX_SHIP_ROWS];

private:
    void CreateShipRow(int row, ClientMarket const* market, unsigned goodID);
    void CreateCurrentShipControls();
    void CloseWindow();
    int FindRow(CWinControl const* sender) const;
    // Sets m_Selected and lights its frames.
    void MarkSelectedRow(int row);
    void ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs);
    void UpdateBuyControls();

    CNNShipTrader(CNNShipTrader const&) = delete;
    CNNShipTrader& operator=(CNNShipTrader const&) = delete;
};
