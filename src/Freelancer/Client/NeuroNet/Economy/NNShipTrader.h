// The ship dealer of a base: up to three ships the base market sells, each with its icon, name,
// class and price, and the player's current ship; picking one shows it in the 3D view with its
// three info panes.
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

// CNNShipTrader::m_RowStatus values.
enum ShipTraderRowStatus
{
    SHIP_ROW_BUYABLE = 0,
    SHIP_ROW_RANK_TOO_LOW = 1,        // IDS_ERR_LEVEL_TOO_LOW_TO_BUY with the level
    SHIP_ROW_REPUTATION_TOO_LOW = 2   // IDS_ERR_REPUTATION_TOO_LOW_TO_BUY
};

// Create fills the rows for the ship packages in stock.
class CNNShipTrader : public CWinControl, public CEventHandler
{
public:
    CNNShipTrader();
    ~CNNShipTrader() override;

    // The market's ships and every control; CWin3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // The children, then RefreshRows when the player's rank level moved.
    void Update() override;
    // The row frames' layers, the two frame columns, CWinControl's Draw and
    // the drag rotation of the 3D ship.
    void Draw() override;
    // Escape closes the window; returns false.
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // Clicks and double clicks, hover, close (WIN_PROP_CLOSE_FROM_OUTSIDE).
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

    // Select a row (0..m_RowCount-1), CURRENT_SHIP_ROW for the current ship.
    void SelectRow(int row);
    // Every row's rank / reputation status, the rows sorted by status, the row
    // controls refilled.
    void RefreshRows();

private:
    static int const MAX_SHIP_ROWS = 3;
    static int const CURRENT_SHIP_ROW = -2;
    // m_Selected and m_Hovered with no row.
    static int const NO_ROW = -1;

    CWinControl* m_CancelButton;        // "ShipTraderCancelButton"
    CWinControl* m_NameFrames[MAX_SHIP_ROWS];     // "ShipTraderShipNameFrame%d"
    CWinControl* m_NameIconFrames[MAX_SHIP_ROWS]; // "ShipTraderShipNameIconFrame%d"
    CWinControl* m_ShipMeshes[MAX_SHIP_ROWS];     // "ShipTraderShipMesh%d" (only with a ship good)
    CWinControl* m_ShipNames[MAX_SHIP_ROWS];      // "ShipTraderShipName%d"
    CWinControl* m_ShipPrices[MAX_SHIP_ROWS];     // "ShipTraderShipPrice%d"
    CShipViewControl* m_ShipView;       // "ShipTrader3DShip"
    CRichTextWin* m_InfoFacts;          // "ShipInfoCard_Facts"
    CRichTextWin* m_InfoStats;          // "ShipInfoCard_Stats"
    CRichTextWin* m_InfoValues;         // "ShipInfoCard_Values"
    CWinControl* m_BuyButton;           // "ShipTraderBuyButton"
    CWinControl* m_ViewName;            // "ShipTraderViewName"
    CWinControl* m_ViewClass;           // "ShipTraderViewClass"
    CWinControl* m_BuyText;             // "ShipTraderBuytext"
    CWinControl* m_PlayerCash;          // "PlayerCash"
    CWinControl* m_WelcomeText;         // "WelcomeText"
    CWinControl* m_WelcomeLine;         // "WelcomeLine"
    CWinControl* m_WelcomeHelp;         // "WelcomeHelp"
    CWinControl* m_ErrorHelp;           // "ErrorHelp"
    int m_PlayerWorth;                  // credits + loadout resale + ship resale
    int m_RowPrices[MAX_SHIP_ROWS];               // hull price + addon prices
    CGoodInfo const* m_RowPackages[MAX_SHIP_ROWS];  // the package good (null when unknown)
    unsigned m_RowGoodIDs[MAX_SHIP_ROWS];         // the market entry's good id
    int m_RowCount;                     // market ships, at most 3
    int m_Selected;                     // NO_ROW, a row or CURRENT_SHIP_ROW
    int m_Hovered;                      // NO_ROW or a row
    CWinControl* m_CurrentShipButton;   // "ShipTraderCurrentShip" (null without a ship)
    CWinControl* m_CurrentShipFrame;    // "ShipTraderCurrentShipFrame"
    CWinControl* m_CurrentShipMesh;     // "ShipTraderCurrentShipMesh"
    bool m_DragStart;                   // the next drag starts a rotation
    int m_CurrentShipClass;             // Archetype::CShipArchetype::ShipClass, 0..3
    int m_RowShipClasses[MAX_SHIP_ROWS];
    float m_BaseFeeling;                // CNNDealer::GetBaseFactionFeeling
    ShipTraderRowStatus m_RowStatus[MAX_SHIP_ROWS];
    int m_RowRequiredLevels[MAX_SHIP_ROWS];       // the market's minimum level, as int
    int m_RowIndices[MAX_SHIP_ROWS];              // index before the latest sort
    int m_RankLevel;                    // the rank level RefreshRows used
    char const* m_RowMeshPaths[MAX_SHIP_ROWS];    // the ship good's ItemIcon
    int m_RowNameIDs[MAX_SHIP_ROWS];              // Archetype::CShipArchetype::IDsName
    CWinControl* m_RowClassTexts[MAX_SHIP_ROWS];  // "ShipTraderShipClass%d"

private:
    // The steps of Create, SetProperty and SelectRow.
    void CreateShipRow(int row, ClientMarket const* market, unsigned goodID);
    void CreateCurrentShipControls();
    void CloseWindow();
    int FindRow(CWinControl const* sender) const;
    void ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs);
    void UpdateBuyControls();

    CNNShipTrader(CNNShipTrader const&) = delete;
    CNNShipTrader& operator=(CNNShipTrader const&) = delete;
};
