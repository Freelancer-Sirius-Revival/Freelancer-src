// The ship dealer of a base: up to three ships and the player's own. The selected one is shown in
// 3D with its data.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"
#include "BaseMarket.h"

#include <stdint.h>
#include <vector>

struct CGoodInfo;
class CRichTextWin;
class CShipViewControl;

enum ShipOfferStatus
{
    SHIP_OFFER_BUYABLE = 0,
    SHIP_OFFER_RANK_TOO_LOW = 1,
    SHIP_OFFER_REPUTATION_TOO_LOW = 2,
    SHIP_OFFER_REPUTATION_PENDING = 3   // the server has not sent the reputations yet
};

struct ShipOffer
{
    TradeGoodID GoodID = NO_GOOD_ID;
    const CGoodInfo* Package = nullptr; // null when the ship is unknown
    int Price = 0;                      // with the addons
    int NameIDs = 0;
    int ClassIDs = 0;                   // of the class name, 0 for none
    const char* MeshPath = "";          // "" without an icon
    int RequiredLevel = 0;
    ShipOfferStatus Status = SHIP_OFFER_BUYABLE;
    int MarketIndex = 0;                // the position in the list of ships that the base sells
};

struct ShipRow : ListRow
{
    CWinControl* Icon = nullptr;
    CWinControl* Name = nullptr;
    CWinControl* Class = nullptr;
    CWinControl* Price = nullptr;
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
    bool KeyEvent(unsigned key, const unsigned char* modifiers) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

    bool OnEvent(unsigned msgID) override;

    // row can be CURRENT_SHIP_ROW.
    void SelectRow(int row);
    // Tests rank and reputation again and sorts the rows. The selected ship stays selected.
    void RefreshRows();

private:
    static const int MAX_SHIP_ROWS = 3;
    static const int CURRENT_SHIP_ROW = -2;
    static const int NO_ROW = -1;

    CWinControl* m_CancelButton = nullptr;
    ShipRow m_Rows[MAX_SHIP_ROWS];      // one for each entry of m_Offers
    CShipViewControl* m_ShipView = nullptr;
    CRichTextWin* m_InfoFacts = nullptr;
    CRichTextWin* m_InfoStats = nullptr;
    CRichTextWin* m_InfoValues = nullptr;
    CWinControl* m_BuyButton = nullptr;
    CWinControl* m_ViewName = nullptr;
    CWinControl* m_ViewClass = nullptr;
    CWinControl* m_BuyText = nullptr;
    CWinControl* m_PlayerCash = nullptr;
    CWinControl* m_WelcomeText = nullptr;
    CWinControl* m_WelcomeLine = nullptr;
    CWinControl* m_WelcomeHelp = nullptr;
    CWinControl* m_ErrorHelp = nullptr;
    int m_PlayerWorth = 0;              // credits and the value of ship and loadout
    std::vector<ShipOffer> m_Offers;    // at most MAX_SHIP_ROWS
    int m_Selected = NO_ROW;            // can be CURRENT_SHIP_ROW
    int m_HoveredRow = NO_ROW;
    ListRow m_CurrentShipRow;           // without controls when the player has no ship
    CWinControl* m_CurrentShipMesh = nullptr;
    bool m_DragStart = false;
    int m_CurrentClassIDs = 0;          // of the class name of the player's ship
    int m_RankLevel = 0;                // at the latest RefreshRows
    unsigned m_ReputationRevision = 0;  // at the latest RefreshRows

private:
    void CreateShipRow(int index, const ShipOffer& offer);
    void CreateCurrentShipControls();
    void CreatePreviewControls();
    void CreateWelcomeControls();
    void CloseWindow();
    static void ShowOffer(ShipRow& row, const ShipOffer& offer);
    // The row of a frame, NO_ROW for another control and for a row whose ship is unknown.
    int FindRow(const CWinControl* sender) const;
    void OnClick(const CWinControl* sender);
    // Opens the dealer when the player can buy the ship of the row. Returns true then.
    bool OnDoubleClick(const CWinControl* sender);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(const CWinControl* sender, bool highlighted);
    // Sets m_Selected and lights its frames.
    void MarkSelectedRow(int row);
    void ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs);
    void UpdateBuyControls();

    CNNShipTrader(const CNNShipTrader&) = delete;
    CNNShipTrader& operator=(const CNNShipTrader&) = delete;
};
