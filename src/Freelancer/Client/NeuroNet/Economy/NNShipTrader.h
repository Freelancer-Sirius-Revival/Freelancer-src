// The ship dealer of a base: a list of the ships that it sells and the player's own. The selected
// one is shown in 3D with its data.
//
// Retail: freelancer.exe, class NN_ShipTrader.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"
#include "BaseMarket.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

struct CGoodInfo;
class CRichTextWin;
class CShipViewControl;
class CUIScroll;

enum ShipOfferStatus
{
    SHIP_OFFER_BUYABLE = 0,
    SHIP_OFFER_RANK_TOO_LOW = 1,
    SHIP_OFFER_REPUTATION_TOO_LOW = 2,
    SHIP_OFFER_REPUTATION_PENDING = 3   // the server has not sent the reputations yet
};

struct ShipOffer
{
    unsigned GoodID;
    const CGoodInfo* Package;   // null when the ship is unknown
    int Price;                  // with the addons
    int NameIDs;
    int ClassIDs;               // of the class name, 0 for none
    const char* MeshPath;       // "" without an icon
    int RequiredLevel;
    ShipOfferStatus Status;
    int MarketIndex;            // the position in the list of ships that the base sells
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

    // An index into m_Offers or CURRENT_SHIP.
    void SelectShip(int index);
    // Tests rank and reputation again and sorts the ships. The selected ship stays selected.
    void RefreshRows();

private:
    // The visible part of the list.
    static const int SHIP_ROWS = 4;
    static const int CURRENT_SHIP = -2;
    static const int NO_SHIP = -1;
    static const int NO_ROW = -1;

    CWinControl* m_CancelButton;
    ShipRow m_Rows[SHIP_ROWS];          // only the first GetRowCount() have controls
    CUIScroll* m_Scroll;                // hidden when every ship has a row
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
    std::vector<ShipOffer> m_Offers;    // every ship of the market, in the order of the list
    int m_FirstRow;                     // the entry of m_Offers in row 0
    int m_Selected;                     // an index into m_Offers, CURRENT_SHIP or NO_SHIP
    int m_HoveredRow;
    ListRow m_CurrentShipRow;           // without controls when the player has no ship
    CWinControl* m_CurrentShipMesh;
    bool m_DragStart;
    int m_CurrentClassIDs;              // of the class name of the player's ship
    int m_RankLevel;                    // at the latest RefreshRows
    unsigned m_ReputationRevision;      // at the latest RefreshRows

private:
    // scrollShift moves the row to the left.
    void CreateShipRow(int index, float scrollShift);
    void CreateCurrentShipControls();
    void CreatePreviewControls();
    void CreateWelcomeControls();
    void CloseWindow();
    int GetRowCount() const;
    // Fills the rows with the ships from m_FirstRow on.
    void ShowRows();
    static void ShowOffer(ShipRow& row, const ShipOffer& offer);
    // The row of a frame, NO_ROW for another control and for a row whose ship is unknown.
    int FindRow(const CWinControl* sender) const;
    void OnClick(const CWinControl* sender);
    // Opens the dealer when the player can buy the ship of the row. Returns true then.
    bool OnDoubleClick(const CWinControl* sender);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(const CWinControl* sender, bool highlighted);
    // NO_ROW while the selected ship is scrolled out of view.
    int GetSelectedRow() const;
    void LightSelectedRow();
    void ShowInfoPanes(int factsIDs, int statsIDs, int valuesIDs);
    void UpdateBuyControls();

    CNNShipTrader(const CNNShipTrader&) = delete;
    CNNShipTrader& operator=(const CNNShipTrader&) = delete;
};
