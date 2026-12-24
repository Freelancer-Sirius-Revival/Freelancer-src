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
#include <vector>

struct CGoodInfo;
class CRichTextWin;
class CShipViewControl;

enum ShipOfferStatus
{
    SHIP_OFFER_BUYABLE = 0,
    SHIP_OFFER_RANK_TOO_LOW = 1,
    SHIP_OFFER_REPUTATION_TOO_LOW = 2
};

struct ShipOffer
{
    unsigned GoodID;
    CGoodInfo const* Package;   // null when the ship is unknown
    int Price;                  // with the addons
    int NameIDs;
    int ShipClass;
    char const* MeshPath;       // "" without an icon
    int RequiredLevel;
    ShipOfferStatus Status;
    int MarketIndex;            // the position in the list of ships that the base sells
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
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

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
    CWinControl* m_ShipClassTexts[MAX_SHIP_ROWS];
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
    std::vector<ShipOffer> m_Offers;    // by row, at most MAX_SHIP_ROWS
    int m_Selected;                     // can be CURRENT_SHIP_ROW
    int m_Hovered;
    CWinControl* m_CurrentShipButton;   // null without a ship
    CWinControl* m_CurrentShipFrame;
    CWinControl* m_CurrentShipMesh;
    bool m_DragStart;
    int m_CurrentShipClass;
    float m_BaseFeeling;                // -1 to 1
    int m_RankLevel;                    // at the latest RefreshRows

private:
    void CreateShipRow(int row, ShipOffer const& offer);
    void CreateCurrentShipControls();
    void CreatePreviewControls();
    void CreateWelcomeControls();
    void CloseWindow();
    int FindRow(CWinControl const* sender) const;
    void OnClick(CWinControl const* sender);
    // Opens the dealer when the player can buy the ship of the row. Returns true then.
    bool OnDoubleClick(CWinControl const* sender);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(CWinControl const* sender, bool highlighted);
    // Sets m_Selected and lights its frames.
    void MarkSelectedRow(int row);
    void ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs);
    void UpdateBuyControls();

    CNNShipTrader(CNNShipTrader const&) = delete;
    CNNShipTrader& operator=(CNNShipTrader const&) = delete;
};
