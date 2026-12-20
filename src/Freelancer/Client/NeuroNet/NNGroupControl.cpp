// The group and trade request window: its Create, update, request list and the handling of
// incoming invite and trade messages. See NNGroupControl.h.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class NN_GroupControl.

#include "Interface/Controls/NNButtonControl.h"
#include "NNGroupControl.h"

#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Space/HUD/HUD_Maneuvers.h"
#include "Common/Fonts/IDsRdl.h"
#include "Network/LoginMgr.h"
#include "NNMainButton.h"
#include "NNModal.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"

#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Server/Pub.h"
#include "Server/GroupChat.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <ctime>

CWinfactory<CNNGroupControl> g_NNGroupControlFactory("NN_GroupControl");

// Types and helpers local to this file.
namespace
{
    // The low word of a player's connection id, which the chat ids and the group records carry.
    constexpr unsigned PLAYER_ID_WORD_MASK = 0xffff;
    // A hidden request older than this expires.
    constexpr unsigned REQUEST_EXPIRY_MS = 20000u;

    // The group channel's record: HandleInviteMessage reads it, SetProperty and
    // NNGroupSendWireMessage build it for SubmitChat.
    struct NNGroupWireMessage
    {
        unsigned Opcode;
        unsigned Payload;   // a player id (low word) or a connection id
    };

    // m_BtnLeave's X is 0.0f. The other button coordinates are constants.
    float s_GroupBtnLeaveX = 0.0f;

    // clock() in milliseconds, rounded down to whole seconds.
    int GroupNowMsRounded()
    {
        int const ticks = (int)clock();
        return (ticks / CLOCKS_PER_SEC) * CLOCKS_PER_SEC;
    }

    void GroupNotice(int line, char const* message)
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, line, message);
    }

    // One text of Create's table: an optional CStyleNode clone pushed first, then the IDS text
    // through LoadIDsTextIntoRdl with the debug text.
    void LoadGroupText(RenderDisplayList& text, unsigned short style, unsigned ids,
                       wchar_t const* debugText)
    {
        if (style != 0)
        {
            CStyleNode styleCell(style);
            RdlAppendNode(text, styleCell.Clone());
        }
        LoadIDsTextIntoRdl(ids, text, debugText);
    }

    // The discard every HandleInviteMessage exit that built nothing takes, and AddTradeRequest's
    // no-name exit.
    void DiscardEntry(ChatMessageEntry* entry)
    {
        if (g_ChatMessageStore != nullptr)
            g_ChatMessageStore->Discard(entry);
    }

    // A CRDLRefNode clone for prefix, then a clone of every node of name.
    void AppendPrefixAndName(ChatMessageEntry* entry, RenderDisplayList& prefix,
                             RenderDisplayList const* name)
    {
        CRDLRefNode ref(prefix);
        RdlAppendNode(entry->Body, ref.Clone());
        if (name != nullptr)
            RdlAppendCopy(entry->Body, *name);
    }

    // The g_ChatChannelTable lookup every "name" case uses: key {word's low word, 0, 0}, a hit
    // only when the node exists and its RDL pointer is non-null.
    RenderDisplayList* FindChatNameForWord(unsigned word)
    {
        return g_ChatChannelTable->FindName(ChatIDForPlayer(word & PLAYER_ID_WORD_MASK));
    }
} // namespace

// Retail: 0x0045e360
void NNGroupSendWireMessage(unsigned opcode, ChatID player)
{
    IChatServer* const chatServer = g_ChatServer;
    if (chatServer == nullptr)
        return;
    NNGroupWireMessage message;
    message.Opcode = opcode;
    message.Payload = player.ID & PLAYER_ID_WORD_MASK;
    chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & PLAYER_ID_WORD_MASK), sizeof(message),
                           &message, CHAT_ID_GROUP_INVITE, -1);
}

// ---------------------------------------------------------------------------------------------

// Retail: 0x0045fd70
CNNGroupControl::CNNGroupControl()
    : m_ChannelTable(nullptr)
    , m_ChannelTableGeneration(0)
    , m_ShownFrom(CHAT_ID_NONE)
    , m_ShownShipID(0)
    , m_BtnClose(nullptr)
    , m_BtnLeave(nullptr)
    , m_BtnAccept(nullptr)
    , m_BtnDecline(nullptr)
    , m_RequestDisplay(nullptr)
    , m_AttentionTitle(nullptr)
{
}

// Retail: 0x00460170
CNNGroupControl::~CNNGroupControl()
{
    // g_ChatGroupControl is cleared when it is this; the members and CWinControl follow.
    if (g_ChatGroupControl == this)
        g_ChatGroupControl = nullptr;
}

// Retail: 0x00460520
void CNNGroupControl::SetChannelTable(ChatChannelTable* table)
{
    m_ChannelTable = table;
    RefreshRequestDisplay();
}

// Retail: 0x00462a30
void CNNGroupControl::ShowControl(CWin3D* control)
{
    control->ShowAndActivate();
}

// Retail: 0x00460550
bool CNNGroupControl::Create(CWin3D* newParent, void* data)
{
    // data is not passed on to CWin3D::Create.
    (void)data;
    if (!CWin3D::Create(newParent, nullptr))
        return false;

    Offset = {0.0f, 0.052f, 0.0f};
    SetMesh("Interface\\intro\\objects\\MULTI_attentionreq'd.cmp", 0);

    // The 25 texts.
    LoadGroupText(m_Texts[NN_GROUP_TEXT_INVITE_FROM], 0, IDS_RECEIVED_GROUP_INVITATION,
                  L"DEBUG - You have received a group invitation from:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_TRADE_FROM], 0, IDS_RECEIVED_TRADE_REQUEST,
                  L"DEBUG - You have received a trade request from:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_LEAVE_GROUP], TEXT_STYLE_BUTTON, IDS_LEAVE_GROUP, L"DEBUG - Leave Group");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ACCEPT], TEXT_STYLE_BUTTON, IDS_ACCEPT_INVITATION, L"DEBUG - Accept");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_DECLINE], TEXT_STYLE_BUTTON, IDS_DECLINE_INVITATION, L"DEBUG - Decline");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ACCEPT_TRADE], TEXT_STYLE_BUTTON, IDS_ACCEPT_REQUEST, L"DEBUG - Accept Trade");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_DECLINE_TRADE], TEXT_STYLE_BUTTON, IDS_DECLINE_REQUEST, L"DEBUG - Decline Trade");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NO_INVITATIONS], TEXT_STYLE_BODY, IDS_THERE_NO_OUTSTANDING_TRADE_REQUESTS,
                  L"DEBUG - There are no outstanding group invitations.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_INVITE_SENT], TEXT_STYLE_NOTICE, IDS_GROUP_INVITATION_SENT_TO,
                  L"DEBUG - Group invitation sent to:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_JOINED_GROUP], TEXT_STYLE_NOTICE, IDS_JOINED_INTO_GROUP,
                  L"DEBUG - You have joined into a group with:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NEW_MEMBER], TEXT_STYLE_NOTICE, IDS_NEW_GROUP_MEMBER, L"DEBUG - New group member:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_LEFT_GROUP], TEXT_STYLE_NOTICE, IDS_LEFT_GROUP,
                  L"DEBUG - You have left your group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_MEMBER_LEFT], TEXT_STYLE_NOTICE, IDS_GROUP_MEMBER_LEFT,
                  L"DEBUG - A group member has left:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ABORT_MISSION], TEXT_STYLE_NOTICE, IDS_MUST_ABORT_COMPLETE_CURRENT_MISSION,
                  L"DEBUG - You must abort or complete your mission.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_JOIN_FAILED_MISSION], TEXT_STYLE_NOTICE, IDS_FOLLOWING_PLAYER_MISSION_CANNOT_INVITED,
                  L"DEBUG - A player failed to join your group due to already being involved "
                  L"in a mission: ");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_CANNOT_INVITE_SELF], TEXT_STYLE_NOTICE, IDS_CANNOT_INVITE_YOURSELF_JOIN_GROUP,
                  L"DEBUG - You cannot invite yourself to join a group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_GROUP_FULL], TEXT_STYLE_NOTICE, IDS_GROUP_FULL_CANNOT_INVITE_ANYONE, L"DEBUG - Your group is full.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_INVITE_PLAYER_ALREADY_GROUP,
                  L"DEBUG - You cannot invite a player already in your group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_JOIN_OWN_GROUP,
                  L"DEBUG - You cannot join your own group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NOT_INVITED], TEXT_STYLE_NOTICE, IDS_NOT_RECEIVED_INVITATION,
                  L"DEBUG - You have not received an invitation to this group:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ALREADY_MEMBER], TEXT_STYLE_NOTICE, IDS_ALREADY_MEMBER_GROUP,
                  L"DEBUG - You are already a member of this group:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_GROUP_NOW_FULL], TEXT_STYLE_NOTICE, IDS_SORRY_BUT_GROUP_NOW_FULL,
                  L"DEBUG - Sorry, but this group is now full:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_NOT_IN_GROUP], TEXT_STYLE_NOTICE, IDS_CANNOT_LEAVE_GROUP_SINCE_NOT,
                  L"DEBUG - You cannot leave your group because you are not in a group.");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_PLAYER_DIED], TEXT_STYLE_NOTICE, IDS_A_PLAYER_HAS_DIED, L"DEBUG - A player has died:");
    LoadGroupText(m_Texts[NN_GROUP_TEXT_ATTENTION_REQUIRED], 0, IDS_ATTENTION_REQUIRED,
                  L"DEBUG - ATTENTION REQUIRED");

    m_RequestDisplay = static_cast<CRichTextWin*>(
        WinFactoryCreate("RequestDisplay", "RichTextWin", this, nullptr));
    if (m_RequestDisplay != nullptr)
    {
        Vector const attachOffset = {-0.23f, 0.2f, 0.0f};
        m_RequestDisplay->SetAttachOffset(&attachOffset);
        m_RequestDisplay->SetNormSize(0.46f, 0.15f);
        m_RequestDisplay->SetAutoScrollbar(true);
        m_RequestDisplay->SetFrameColor(g_HUDChromeColorRGBA);
        m_RequestDisplay->SetAlignMode(RICH_ALIGN_MIDDLE);
        m_RequestDisplay->GetToolTipHoverInfo()->IDsAlt = 0x1b83;
        m_RequestDisplay->SetToolTipEnabled(true);
    }

    // m_BtnAccept: half extents {0.089, 0.021} at {-0.11, -0.03}.
    {
        Vector const position = {-0.11f, -0.03f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        m_BtnAccept = CreateRichTextWireButtonControl(
            WIRE_FLAGS_NONE, "BtnAccept", "ui_select_item", &position, &half,
            IDS_TIP_GROUP_OFFER_ACCEPT, NO_TEXT, NO_COMMAND, WIRE_EDGE_DEFAULT);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_ACCEPT]);
        (*m_BtnAccept->GetTextWinRef())->AppendNode(ref);
    }
    // m_BtnDecline: half extents {0.089, 0.021} at {0.12, -0.03}.
    {
        Vector const position = {0.12f, -0.03f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        m_BtnDecline = CreateRichTextWireButtonControl(
            WIRE_FLAGS_NONE, "BtnDecline", "ui_select_item", &position, &half,
            IDS_TIP_GROUP_OFFER_DECLINE, NO_TEXT, NO_COMMAND, WIRE_EDGE_DEFAULT);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_DECLINE]);
        (*m_BtnDecline->GetTextWinRef())->AppendNode(ref);
    }
    // m_BtnLeave: half extents {0.089, 0.021} at {s_GroupBtnLeaveX, -0.1}.
    {
        Vector const position = {s_GroupBtnLeaveX, -0.1f, 0.0f};
        Vector const half = {0.089f, 0.021f, 0.0f};
        CRichTextWireButtonControl* const leave = CreateRichTextWireButtonControl(
            WIRE_FLAGS_NONE, "BtnLeave", "ui_select_item", &position, &half,
            IDS_TIP_LEAVE_YOUR_CURRENT_GROUP, NO_TEXT, NO_COMMAND, WIRE_EDGE_DEFAULT);
        m_BtnLeave = leave;
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_LEAVE_GROUP]);
        (*leave->GetTextWinRef())->AppendNode(ref);
    }
    {
        Vector const position = {0.23f, 0.23f, 0.0f};
        Vector const half = {0.02f, 0.02f, 0.0f};
        m_BtnClose = CreateButtonControl(BUTTON_FLAGS_NONE, "BtnClose",
                                         "Interface\\NeuroNet\\Inventory\\X.3db", nullptr,
                                         "ui_select_item", nullptr, &position, nullptr, &half,
                                         IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
    }
    // m_AttentionTitle, 0.46 x 0.035 at {-0.23, 0.035 + 0.2, 0}.
    {
        Vector const attachOffset = {-0.23f, 0.035f + 0.2f, 0.0f};
        m_AttentionTitle = CreateRichTextWin("AttentionTitle", 0.46f, 0.035f, &attachOffset,
                                             RICH_TEXT_NO_AUTO_SCROLLBAR);
        CStyleNode bodyStyle(TEXT_STYLE_BODY);
        m_AttentionTitle->AppendNode(bodyStyle);
        CStyleNode titleStyle(TEXT_STYLE_SCREEN_TITLE);
        m_AttentionTitle->AppendNode(titleStyle);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_ATTENTION_REQUIRED]);
        m_AttentionTitle->AppendNode(ref);
    }

    m_BtnLeave->ShowAndActivate();
    m_BtnAccept->ShowAndActivate();
    ShowControl(m_BtnDecline);

    if (g_ChatChannelTable != nullptr)
        SetChannelTable(g_ChatChannelTable);

    RefreshRequestDisplay();
    m_ShownFrom = CHAT_ID_NONE;
    m_ShownShipID = 0;
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);
    return true;
}

// Hide detaches the window. Both transitions refresh the request display.
// Retail: 0x00462a40
bool CNNGroupControl::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->Placement.translation);
        RefreshRequestDisplay();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        if (m_Parent != nullptr)
            CWin3D::Reparent(this, nullptr);
        HideAndDeactivate();
        RefreshRequestDisplay();
        return true;
    }
    return CWinControl::ProcessMessage(msg, param2, param3);
}

// Expire hidden requests oldest first and tell the server about expired trades.
// Retail: 0x00462ab0
void CNNGroupControl::UpdateInactive()
{
    if (m_ChannelTable != nullptr && !HasFlag(WIN3D_VISIBLE))
    {
        bool changed = false;
        int const nowMs = GroupNowMsRounded();
        std::list<NNGroupRequest>::iterator it = m_Requests.begin();
        while (it != m_Requests.end())
        {
            // At exactly 20 seconds the request is still valid.
            if ((unsigned)(nowMs - it->TimestampMs) <= REQUEST_EXPIRY_MS)
                break;
            if (it->From.ID != CHAT_ID_NONE.ID && it->ShipID != 0)
                g_Server->StopTradeRequest(it->From.ID & PLAYER_ID_WORD_MASK);
            it = m_Requests.erase(it);
            changed = true;
        }
        // Refresh when the list ran out or stopped with a change.
        if (changed)
            RefreshRequestDisplay();
    }
    // CWin3D's child walk.
    CWin3D::UpdateInactive();
}

// Refresh the displayed name when the chat channel table changes.
// Retail: 0x00462ba0
void CNNGroupControl::Update()
{
    if (m_ChannelTable != nullptr && m_ChannelTableGeneration != m_ChannelTable->Generation)
    {
        m_ChannelTableGeneration = m_ChannelTable->Generation;
        RefreshRequestDisplay();
    }
    CWin3D::Update();
}

// Accept and decline consume the displayed request. Closing leaves it pending.
// Retail: 0x00462bd0
intptr_t CNNGroupControl::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    if (msg != WIN_NOTIFY_CLICK)
        return CWinControl::SetProperty(msg, control, param3);

    CWinControl* const clicked = reinterpret_cast<CWinControl*>(control);
    if (clicked == m_BtnAccept)
    {
        if (m_ShownFrom.ID == CHAT_ID_NONE.ID)
            return 0;
        if (m_ShownShipID == 0)
        {
            // Accept the group invitation.
            IChatServer* const chatServer = g_ChatServer;
            if (chatServer != nullptr)
            {
                NNGroupWireMessage message;
                message.Opcode = BaseGroupMessage::JOIN;
                message.Payload = m_ShownFrom.ID & PLAYER_ID_WORD_MASK;
                chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & PLAYER_ID_WORD_MASK),
                                       sizeof(message), &message, CHAT_ID_GROUP_INVITE, -1);
            }
        }
        else
        {
            // Accept the trade -- target the trader, then RequestTrade.
            CClientGameobj* const self = ClientObjDB_FindObject(GetPlayerCharacterID(), (int)ClientGameobjKind::SHIP);
            CClientGameobj* const trader = ClientObjDB_FindObject(m_ShownShipID, (int)ClientGameobjKind::SHIP);
            if (self != nullptr && trader != nullptr)
            {
                // The player's gameobj when it is a ship (null otherwise, used anyway), its
                // object narrowed to CShip.
                CClientGameobj* const shipGo = (self->GetManagerKind() == ClientGameobjKind::SHIP) ? self : nullptr;
                CObject* const obj = const_cast<CObject*>(shipGo->Cobject());
                CShip* const ship = ObjectCast<CShip>(obj, CObject::CLASS_SHIP);
                ship->SetTarget(static_cast<IObjRW*>(trader));
                g_Server->RequestTrade(GetPlayerConnectionID(), m_ShownFrom.ID & PLAYER_ID_WORD_MASK);
            }
        }
        m_Requests.erase(m_Requests.begin());
        RefreshRequestDisplay();
        if (m_Requests.empty())
            NNMainButtonOnModalOpen();
        return 0;
    }

    if (clicked == m_BtnDecline)
    {
        if (m_ShownFrom.ID == CHAT_ID_NONE.ID)
            return CWinControl::SetProperty(msg, control, param3);
        if (m_ShownShipID != 0)
            g_Server->StopTradeRequest(m_ShownFrom.ID & PLAYER_ID_WORD_MASK);
        m_Requests.erase(m_Requests.begin());
        RefreshRequestDisplay();
        if (m_Requests.empty())
            NNMainButtonOnModalOpen();
        return CWinControl::SetProperty(msg, control, param3);
    }

    if (clicked == m_BtnLeave)
    {
        // Leave the group (own connection id).
        IChatServer* const chatServer = g_ChatServer;
        if (chatServer == nullptr)
            return 0;

        unsigned const connWord = GetPlayerConnectionID() & PLAYER_ID_WORD_MASK;
        NNGroupWireMessage message;
        message.Opcode = BaseGroupMessage::LEAVE;
        message.Payload = connWord;
        chatServer->SubmitChat(ChatID(connWord), sizeof(message), &message,
                               CHAT_ID_GROUP_INVITE, -1);
        return 0;
    }

    if (clicked == m_BtnClose)
        NNMainButtonOnModalOpen();
    return CWinControl::SetProperty(msg, control, param3);
}

// Show the oldest request here or signal it on the main button while hidden.
// Retail: 0x00462e30
void CNNGroupControl::RefreshRequestDisplay()
{
    m_ShownFrom = CHAT_ID_NONE;
    m_ShownShipID = 0;
    if (!m_Requests.empty())
    {
        m_ShownFrom = m_Requests.front().From;
        m_ShownShipID = m_Requests.front().ShipID;
    }

    if (m_ShownFrom.ID == CHAT_ID_NONE.ID)
    {
        m_BtnAccept->Flags &= ~WIN3D_ACTIVE;
        m_BtnDecline->Flags &= ~WIN3D_ACTIVE;
        m_RequestDisplay->ClearContent();
        CJustifyNode justify(TEXT_JUSTIFY_CENTER);
        m_RequestDisplay->AppendNode(justify);
        CStyleNode style(TEXT_STYLE_BODY);
        m_RequestDisplay->AppendNode(style);
        CRDLRefNode ref(m_Texts[NN_GROUP_TEXT_NO_INVITATIONS]);
        m_RequestDisplay->AppendNode(ref);

        // While this window is hidden, the main button shows the plain request icon, no alert
        // colour.
        if (g_NNMainButton != nullptr && !HasFlag(WIN3D_VISIBLE))
        {
            g_NNMainButton->SetGroupButtonAlert(false);
            g_NNMainButton->SetGroupButtonMesh(GROUP_BUTTON_MESH_REQUEST);
        }
    }
    else
    {
        m_BtnAccept->Flags |= WIN3D_ACTIVE;
        m_BtnDecline->Flags |= WIN3D_ACTIVE;
        m_RequestDisplay->ClearContent();
        {
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            m_RequestDisplay->AppendNode(justify);
            CStyleNode style(TEXT_STYLE_BODY);
            m_RequestDisplay->AppendNode(style);
        }

        CRichTextWin* const acceptCaption = *m_BtnAccept->GetTextWinRef();
        CRichTextWin* const declineCaption = *m_BtnDecline->GetTextWinRef();
        if (m_ShownShipID == 0)
        {
            // A group invitation.
            CRDLRefNode what(m_Texts[NN_GROUP_TEXT_INVITE_FROM]);
            m_RequestDisplay->AppendNode(what);
            acceptCaption->ClearContent();
            CRDLRefNode acceptRef(m_Texts[NN_GROUP_TEXT_ACCEPT]);
            acceptCaption->AppendNode(acceptRef);
            declineCaption->ClearContent();
            CRDLRefNode declineRef(m_Texts[NN_GROUP_TEXT_DECLINE]);
            declineCaption->AppendNode(declineRef);
        }
        else
        {
            // A trade request.
            CRDLRefNode what(m_Texts[NN_GROUP_TEXT_TRADE_FROM]);
            m_RequestDisplay->AppendNode(what);
            acceptCaption->ClearContent();
            CRDLRefNode acceptRef(m_Texts[NN_GROUP_TEXT_ACCEPT_TRADE]);
            acceptCaption->AppendNode(acceptRef);
            declineCaption->ClearContent();
            CRDLRefNode declineRef(m_Texts[NN_GROUP_TEXT_DECLINE_TRADE]);
            declineCaption->AppendNode(declineRef);
        }

        {
            CParagraphNode para;
            m_RequestDisplay->AppendNode(para);
            CJustifyNode justify(TEXT_JUSTIFY_CENTER);
            m_RequestDisplay->AppendNode(justify);
            CStyleNode style(0xd5ec);
            m_RequestDisplay->AppendNode(style);
        }

        // A non-null name list from the channel table is appended.
        if (m_ChannelTable != nullptr)
        {
            RenderDisplayList* const name = m_ChannelTable->FindName(m_ShownFrom);
            if (name != nullptr)
                m_RequestDisplay->AppendContent(*name);
        }

        // While this window is hidden, the main button shows the alert colour and the group or
        // the trade request icon.
        if (g_NNMainButton != nullptr && !HasFlag(WIN3D_VISIBLE))
        {
            g_NNMainButton->SetGroupButtonAlert(true);
            g_NNMainButton->SetGroupButtonMesh(m_ShownShipID == 0 ? GROUP_BUTTON_MESH_GROUP_REQUEST : GROUP_BUTTON_MESH_TRADE_REQUEST);
        }
    }

    // Enable Leave while the group has members.
    if (!m_GroupMembers.empty())
        m_BtnLeave->Flags |= WIN3D_ACTIVE;
    else
        m_BtnLeave->Flags &= ~WIN3D_ACTIVE;
}

// Queue one request per ship even when the sender has no name for the chat notice.
// Retail: 0x004632f0
void CNNGroupControl::AddTradeRequest(unsigned shipID)
{
    // Nothing when a pending request from this ship already exists.
    for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end(); ++it)
    {
        if (it->ShipID != 0 && it->ShipID == shipID)
            return;
    }

    // The sender is the ship's owning player when its object is a CSimple, else the local
    // player's connection id; no object leaves CHAT_ID_NONE.
    NNGroupRequest request;
    request.TimestampMs = 0;
    request.From = CHAT_ID_NONE;
    request.ShipID = shipID;
    CClientGameobj* const go = ClientObjDB_FindObject(shipID, (int)ClientGameobjKind::SHIP);
    if (go != nullptr)
    {
        CObject* const obj = go->GetObject();
        unsigned owner;
        if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            owner = static_cast<CSimple*>(obj)->GetOwnerPlayer();
        else
            owner = GetPlayerConnectionID();
        request.From = ChatIDForPlayer(owner & PLAYER_ID_WORD_MASK);
    }

    request.TimestampMs = GroupNowMsRounded();
    m_Requests.push_back(request);
    RefreshRequestDisplay();

    // "Trade request from" + the sender's name, or the entry discarded.
    ChatMessageEntry* const entry = ChatAcquireEntry();
    RenderDisplayList* const name = g_ChatChannelTable->FindName(request.From);
    if (name == nullptr)
    {
        DiscardEntry(entry);
        return;
    }
    CStyleNode style(TEXT_STYLE_NOTICE);
    RdlAppendNode(entry->Body, style.Clone());
    AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_TRADE_FROM], name);
    ChatCommitEntries();
}

void CNNGroupControl::RemoveTradeRequest(unsigned shipID)
{
    // Nothing found: no refresh.
    for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end(); ++it)
    {
        if (it->ShipID != 0 && it->ShipID == shipID)
        {
            m_Requests.erase(it);
            RefreshRequestDisplay();
            return;
        }
    }
}

void CNNGroupControl::ClearMembersAndRequests()
{
    m_GroupMembers.clear();
    m_Requests.clear();
}

// Joining a group clears all outstanding invitations. When another player joins, only that
// player's invitation is cleared.
// Retail: 0x00463630
void CNNGroupControl::HandleInviteMessage(void const* buffer, unsigned sizeBytes)
{
    if (sizeBytes != sizeof(NNGroupWireMessage))
    {
        GroupNotice(__LINE__, "Received mis-sized invite message.\n");
        return;
    }

    ChatMessageEntry* const entry = ChatAcquireEntry();
    NNGroupWireMessage const* const message = static_cast<NNGroupWireMessage const*>(buffer);
    unsigned const payload = message->Payload;
    ChatID const key = ChatIDForPlayer(payload & PLAYER_ID_WORD_MASK);

    // Each case either appends to entry and commits it or discards it.
    RenderDisplayList* name = nullptr;
    switch (message->Opcode)
    {
    case BaseGroupMessage::INVITE:
    case BaseGroupMessage::LEAVE:
    case BaseGroupMessage::JOIN:
        // Server-side opcodes.
        GroupNotice(__LINE__, "Received a group command on a client. This is illegal.\n");
        DiscardEntry(entry);
        return;

    case BaseGroupMessage::INVITE_SENT:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_INVITE_SENT], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::INVITE_RECEIVED:
    {
        // An identical pending invitation -> nothing.
        for (std::list<NNGroupRequest>::iterator it = m_Requests.begin(); it != m_Requests.end();
             ++it)
        {
            if (it->From.ID == key.ID && it->ShipID == 0)
            {
                DiscardEntry(entry);
                return;
            }
        }
        NNGroupRequest request;
        request.TimestampMs = GroupNowMsRounded();
        request.From = key;
        request.ShipID = 0;
        m_Requests.push_back(request);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendNode(entry->Body, style.Clone());
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_INVITE_FROM], name);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::JOINED_GROUP:
    {
        // Every pending invitation (ShipID 0, From set) is dropped.
        bool erased = false;
        std::list<NNGroupRequest>::iterator it = m_Requests.begin();
        while (it != m_Requests.end())
        {
            if (it->ShipID == 0 && it->From.ID != CHAT_ID_NONE.ID)
            {
                it = m_Requests.erase(it);
                erased = true;
            }
            else
            {
                ++it;
            }
        }
        if (erased)
            RefreshRequestDisplay();
        m_GroupMembers.insert(key.ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_JOINED_GROUP], name);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::MEMBER_JOINED:
        // The invitation from this player, if pending, is dropped.
        if (key.ID != CHAT_ID_NONE.ID)
        {
            for (std::list<NNGroupRequest>::iterator it = m_Requests.begin();
                 it != m_Requests.end(); ++it)
            {
                if (it->ShipID == 0 && it->From.ID == key.ID)
                {
                    m_Requests.erase(it);
                    RefreshRequestDisplay();
                    break;
                }
            }
        }
        m_GroupMembers.insert(key.ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NEW_MEMBER], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP:
    {
        m_GroupMembers.clear();
        RefreshRequestDisplay();

        // A player ship flying in formation is switched to free flight.
        CHUD_Maneuvers* const hud = GetHUDManeuvers();
        if (hud != nullptr)
        {
            IObjRW* const playerRw = GetPlayerObjRW();
            if (playerRw != nullptr)
            {
                CClientGameobj* const playerGo =
                    static_cast<CClientGameobj*>(playerRw);
                CObject* const obj = playerGo->GetObject();
                if (obj != nullptr &&
                    IsObjectClass(obj, CObject::CLASS_SHIP))
                {
                    IBehaviorManager* const behavior =
                        static_cast<CEqObj*>(obj)->GetBehaviorInterface();
                    if (behavior != nullptr && behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION)
                        hud->RequestManeuver(BEHAVIOR_FREE_FLIGHT, false);
                }
            }
        }

        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_LEFT_GROUP], nullptr);
        ChatCommitEntries();
        return;
    }

    case BaseGroupMessage::MEMBER_LEFT:
        m_GroupMembers.erase(key.ID);
        RefreshRequestDisplay();

        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_MEMBER_LEFT], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::CANNOT_INVITE_SELF:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_CANNOT_INVITE_SELF], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::GROUP_FULL:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_GROUP_FULL], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::ALREADY_IN_YOUR_GROUP:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::CANNOT_JOIN_OWN_GROUP:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::NOT_INVITED:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NOT_INVITED], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::ALREADY_MEMBER:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ALREADY_MEMBER], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::JOIN_FAILED_MISSION:
        // The full payload against the local player's connection id.
        if (payload == GetPlayerConnectionID())
        {
            AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_ABORT_MISSION], nullptr);
            ChatCommitEntries();
            return;
        }
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_JOIN_FAILED_MISSION], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::GROUP_NOW_FULL:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_GROUP_NOW_FULL], name);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::NOT_IN_GROUP:
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_NOT_IN_GROUP], nullptr);
        ChatCommitEntries();
        return;

    case BaseGroupMessage::PLAYER_DIED:
        name = FindChatNameForWord(payload);
        if (name == nullptr)
            break;
        AppendPrefixAndName(entry, m_Texts[NN_GROUP_TEXT_PLAYER_DIED], name);
        ChatCommitEntries();
        return;

    default:
        // 0x11, 0x13 and anything above 0x14.
        break;
    }

    // No name, or an opcode with nothing to say.
    DiscardEntry(entry);
}
