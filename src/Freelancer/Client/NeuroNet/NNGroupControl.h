// The window for group invitations and trade requests. ChatInit creates the only one and keeps it
// in ChatState::GroupControl.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class NN_GroupControl.

#pragma once

#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/WinControl.h"

#include <list>
#include <set>

class CRichTextWin;
class CRichTextWireButtonControl;

struct NNGroupRequest
{
    int TimestampMs;    // clock() in milliseconds, cut to whole seconds
    ChatID From;
    WorldObjectID ShipID;  // 0 for a group invitation, else the id of the trading ship
};

enum NNGroupText
{
    NN_GROUP_TEXT_LEAVE_GROUP = 0,
    NN_GROUP_TEXT_INVITE_FROM,
    NN_GROUP_TEXT_TRADE_FROM,
    NN_GROUP_TEXT_ACCEPT,
    NN_GROUP_TEXT_DECLINE,
    NN_GROUP_TEXT_ACCEPT_TRADE,
    NN_GROUP_TEXT_DECLINE_TRADE,
    NN_GROUP_TEXT_NO_INVITATIONS,
    NN_GROUP_TEXT_INVITE_SENT,
    NN_GROUP_TEXT_JOINED_GROUP,
    NN_GROUP_TEXT_NEW_MEMBER,
    NN_GROUP_TEXT_LEFT_GROUP,
    NN_GROUP_TEXT_MEMBER_LEFT,
    NN_GROUP_TEXT_ABORT_MISSION,
    NN_GROUP_TEXT_JOIN_FAILED_MISSION,
    NN_GROUP_TEXT_CANNOT_INVITE_SELF,
    NN_GROUP_TEXT_GROUP_FULL,
    NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP,
    NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP,
    NN_GROUP_TEXT_NOT_INVITED,
    NN_GROUP_TEXT_ALREADY_MEMBER,
    NN_GROUP_TEXT_GROUP_NOW_FULL,
    NN_GROUP_TEXT_NOT_IN_GROUP,
    NN_GROUP_TEXT_PLAYER_DIED,
    NN_GROUP_TEXT_ATTENTION_REQUIRED,
    NN_GROUP_TEXT_COUNT
};

class CNNGroupControl : public CWinControl
{
public:
    CNNGroupControl();
    ~CNNGroupControl() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void SetChannelTable(ChatChannelTable* table);
    static void ShowControl(CWin3D* control);
    // Shows the oldest request.
    void RefreshRequestDisplay();
    void AddTradeRequest(WorldObjectID shipID);
    void HandleInviteMessage(void const* buffer, unsigned sizeBytes);

    std::set<GameClientID> const& GetGroupMembers() const { return m_GroupMembers; }
    void ClearMembersAndRequests();
    // Does nothing without a request of the ship.
    void RemoveTradeRequest(WorldObjectID shipID);

private:
    ChatChannelTable* m_ChannelTable;
    // The generation that is shown.
    int m_ChannelTableGeneration;
    // CHAT_ID_NONE without a request.
    ChatID m_ShownFrom;
    // 0 for a group invitation.
    WorldObjectID m_ShownShipID;
    // ChatID::ID of each group member.
    std::set<GameClientID> m_GroupMembers;
    // The oldest first.
    std::list<NNGroupRequest> m_Requests;
    RenderDisplayList m_Texts[NN_GROUP_TEXT_COUNT];
    CWinControl* m_BtnClose;
    CWinControl* m_BtnLeave;
    CRichTextWireButtonControl* m_BtnAccept;
    CRichTextWireButtonControl* m_BtnDecline;
    CRichTextWin* m_RequestDisplay;
    CRichTextWin* m_AttentionTitle;

    void ReceiveInvitation(ChatMessageEntry* entry, GameClientID playerID);
    void RemoveAllInvitations();
    void RemoveInvitation(ChatID from);
    // Joins the group or starts the trade.
    void AcceptShownRequest();
    void DeclineShownRequest();
    // Shows the next request. After the last one the window closes.
    void RemoveShownRequest();
    void LeaveGroup();

    CNNGroupControl(CNNGroupControl const&) = delete;
    CNNGroupControl& operator=(CNNGroupControl const&) = delete;
};

// Sends a BaseGroupMessage opcode about player to the server. Does nothing without a chat server.
void NNGroupSendWireMessage(unsigned opcode, ChatID player);
