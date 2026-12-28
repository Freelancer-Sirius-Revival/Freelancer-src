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
    CWinControl* m_TradeClose;
    CWinControl* m_QuantityTitle;
    CScrollControl* m_QuantityBar;
    CWinControl* m_QuantityFrame;
    CWinControl* m_QuantityAccept;
    CWinControl* m_QuantityReject;
    CNNTextControl* m_QuantityText;
    bool m_QuantityTyped;               // a key was used since the panel opened
    int m_Quantity;
    TradeItemCard m_PlayerCard;
    TradeItemCard m_TargetCard;
    NNTradePanel m_Mode;
    CWinControl* m_PlayerName;
    CWinControl* m_TargetName;
    CWinControl* m_TitleFrame;
    CWinControl* m_TitleArrow;
    CWinControl* m_TitleText;
    CNNStaticControl* m_PlayerCargoFull;
    double m_PlayerCargoUsed;
    int m_PlayerNanobotLimit;
    int m_PlayerBatteryLimit;
    CNNStaticControl* m_TargetCargoFull;
    double m_TargetCargoUsed;
    double m_TargetHoldSize;
    int m_TargetNanobots;
    int m_TargetNanobotLimit;
    int m_TargetBatteries;
    int m_TargetBatteryLimit;
    int m_NanobotsOffered;
    int m_BatteriesOffered;
    CNNTextControl* m_PlayerAcceptedText;
    CNNTextControl* m_TargetAcceptedText;
    CWinControl* m_AcceptTradeFrame;
    CWinControl* m_AcceptTradeText;
    CTradeEquipListLine* m_SelectedLine; // the row of m_SelectedItem
    EquipDesc* m_SelectedItem;           // the item of the quantity panel, null without one
    WorldObjectID m_TargetObjectID;
    bool m_HUDTargetWasExpanded;        // restored when the window closes
    bool m_HUDStatusWasExpanded;        // restored when the window closes
    CShip* m_PlayerShip;                 // null while the player has no ship
    CShip* m_TargetShip;                 // null when the ship is gone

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
