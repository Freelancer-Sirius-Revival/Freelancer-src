// The trade window of two players in multiplayer.
//
// Retail: freelancer.exe, Client\NeuroNet\NN_Trade.cpp, class NN_Trade.

#pragma once

#include "Interface/EventHandler.h"
#include "TradeEquipList.h"
#include "Interface/WinControl.h"

#include <memory>
#include <stddef.h>
#include <stdint.h>

class CShip;
class CNNStaticControl;
class CNNTextControl;
class CRichTextWin;
class CScrollControl;
class CShipViewControl;

// What the middle of the window shows.
enum NNTradePanel : int
{
    TRADE_PANEL_NONE = 0,
    TRADE_PANEL_LISTS_ONLY = 1,       // the middle is empty
    TRADE_PANEL_OFFERS = 2,          // the offer of the player
    TRADE_PANEL_QUANTITY = 3         // how many of an item to offer or take back
};

// The card that lies over a list and shows one of its items.
struct TradeItemCard
{
    CWinControl* Frame = nullptr;
    CWinControl* Close = nullptr;
    CShipViewControl* Model = nullptr;
    CWinControl* Title = nullptr;
    CRichTextWin* Info = nullptr;
};

// The lists show the player's cargo, what the player offers and what the other player offers. Every
// change of the offer is sent to the server.
// SelectedItem of the window and of the lists points to an entry of a list and stays valid while
// other entries are added or removed.
class CNNTrade : public CWinControl, public CEventHandler
{
public:
    CNNTrade();
    ~CNNTrade() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    // Digits and backspace change the quantity.
    bool KeyEvent(unsigned key, unsigned char const* modifiers) override;
    // Adds Offset. A missing hardpoint gives the identity without Offset.
    bool GetHardpointTransform(char const* name, Transform* outXform) override;
    // WIN_MSG_HIDE deletes this object.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    // Limits newQuantity to the range of the bar.
    void SetQuantity(int newQuantity);
    void SetMode(NNTradePanel newMode);
    // The other player has offered item.
    void AddTargetItem(EquipDesc const* item);
    // The other player has taken item back.
    void RemoveTargetItem(EquipDesc const* item);
    void SetTarget(WorldObjectID objectID);
    void SetTargetAccepted(bool accepted);
    void SetPlayerAccepted(bool accepted);
    void SetTargetMoney(int money);
    // list is m_PlayerList or m_TargetList.
    void ShowInfoCard(CTradeEquipList* list, bool show);

private:
    std::unique_ptr<CTradeEquipList> m_TargetList;  // what the other player offers
    std::unique_ptr<CTradeEquipList> m_CenterList;  // what the player offers
    std::unique_ptr<CTradeEquipList> m_PlayerList;  // the player's cargo
    std::unique_ptr<CTradeEquipListLine> m_QuantityLine;
    CWinControl* m_TradeClose = nullptr;
    CWinControl* m_QuantityTitle = nullptr;
    CScrollControl* m_QuantityBar = nullptr;
    CWinControl* m_QuantityFrame = nullptr;
    CWinControl* m_QuantityAccept = nullptr;
    CWinControl* m_QuantityReject = nullptr;
    CNNTextControl* m_QuantityText = nullptr;
    bool m_QuantityTyped = false; // a key was used since the panel opened
    int m_Quantity = 0;
    TradeItemCard m_PlayerCard;
    TradeItemCard m_TargetCard;
    NNTradePanel m_Mode = TRADE_PANEL_NONE;
    CWinControl* m_PlayerName = nullptr;
    CWinControl* m_TargetName = nullptr;
    CWinControl* m_TitleFrame = nullptr;
    CWinControl* m_TitleArrow = nullptr;
    CWinControl* m_TitleText = nullptr;
    CNNStaticControl* m_PlayerCargoFull = nullptr;
    double m_PlayerCargoUsed = 0.0;
    int m_PlayerNanobotLimit = 0;
    int m_PlayerBatteryLimit = 0;
    CNNStaticControl* m_TargetCargoFull = nullptr;
    double m_TargetCargoUsed = 0.0;
    double m_TargetHoldSize = 0.0;
    int m_TargetNanobots = 0;
    int m_TargetNanobotLimit = 0;
    int m_TargetBatteries = 0;
    int m_TargetBatteryLimit = 0;
    int m_NanobotsOffered = 0;
    int m_BatteriesOffered = 0;
    CNNTextControl* m_PlayerAcceptedText = nullptr;
    CNNTextControl* m_TargetAcceptedText = nullptr;
    CWinControl* m_AcceptTradeFrame = nullptr;
    CWinControl* m_AcceptTradeText = nullptr;
    CTradeEquipListLine* m_SelectedLine = nullptr; // the row of m_SelectedItem
    EquipDesc* m_SelectedItem = nullptr; // the item of the quantity panel, null without one
    WorldObjectID m_TargetObjectID = NO_OBJECT_ID;
    bool m_HUDTargetWasExpanded = false; // restored when the window closes
    bool m_HUDStatusWasExpanded = false; // restored when the window closes
    CShip* m_PlayerShip = nullptr; // null while the player has no ship
    CShip* m_TargetShip = nullptr; // null when the ship is gone

private:
    // The parts of Create.
    void ReadPlayerShip();
    void CreateTitle();
    void CreatePlayerTexts();
    void CreateQuantityPanel();
    void CreateItemCard(TradeItemCard& card, struct TradeCardLayout const& layout);
    void CreateLists();
    void CollapseHUDPanels();

    void HideOfferList();
    void HideQuantityPanel();
    int FindQuantityLimit();
    // Sets the bar to the limit. Closes the panel when nothing can be moved.
    void ApplyQuantityLimit();
    // The other player has changed the offer, so the limit can be another one.
    void RecheckQuantity();
    void CloseQuantityPanel(EquipDesc* unmark);
    void UpdateCargoUsed();
    EquipDesc* MoveCredits();
    EquipDesc* TakeBackItem();
    EquipDesc* OfferItem();
    void AcceptQuantity();
    void ClickRow(CTradeEquipListLine* line, CWinControl const* control);
    void OnClick(CWinControl const* sender);
    void OnScroll(CWinControl const* sender, int value);
    // The frames of a row are highlighted together.
    void HighlightRowOf(CWinControl* sender, bool highlighted);
    // Clears the selection of the list whose card this is.
    void CloseItemCard(CTradeEquipList* list);

    CNNTrade(CNNTrade const&) = delete;
    CNNTrade& operator=(CNNTrade const&) = delete;
};

// Null while no trade is open.
extern CNNTrade* g_NNTrade;

bool NNTradeIsOpen();
