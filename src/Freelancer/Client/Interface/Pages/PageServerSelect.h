// CPageServerSelect: the multiplayer page with the list of servers (PAGE_ServerSelect.page).
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageServerSelect.

#pragma once

// The rows are the servers of g_LoginMgr that pass m_Filter. Each row keeps a copy of its server as
// payload, a CServerRowData.

#include "Network/LoginMgr.h"
#include "Interface/ServerFilter.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"

enum MenuState : int;
class CUIFastTable;
class CUIRichTextWin;
class CUIScroll;
class CUITextMsgButton;

// param2 of WIN_MSG_COMMAND.
enum ServerSelectCommand
{
    SERVER_CMD_MAIN_MENU = 0x3e9,
    SERVER_CMD_SET_FILTER = 0x3ea,
    SERVER_CMD_REFRESH = 0x3eb,
    SERVER_CMD_CONNECT = 0x3003
};

// Where the page goes after it has moved out.
enum ServerSelectLeave : int
{
    SERVER_SELECT_LEAVE_BACK = -1,     // to the main menu
    SERVER_SELECT_LEAVE_NONE = 0,
    SERVER_SELECT_LEAVE_CONNECT = 1,   // to MENU_STATE_LOGIN
};

enum ServerSelectColumn : int
{
    SERVER_COLUMN_NAME = 0,
    SERVER_COLUMN_ADDRESS = 1,
    SERVER_COLUMN_KNOWN_LOGIN = 2,
    SERVER_COLUMN_PING = 3,
    SERVER_COLUMN_PLAYERS = 4,
    SERVER_COLUMN_VERSION = 5,
    SERVER_COLUMN_LAN = 6,
    SERVER_COLUMN_FLAGS = 7,
    SERVER_COLUMN_COUNT = 8,
};


class CPageServerSelect : public UIPage::CMasterWin  // retail: PageServerSelect
{
public:
    class CServerRowData : public CUIFastTableRefCounter  // retail: ServerRowData
    {
    public:
        explicit CServerRowData(ServerInfo const& source);
        ~CServerRowData() override;

        ServerInfo Info;
    };

    CPageServerSelect();
    ~CPageServerSelect() override;

    bool Create(CWin3D* newParent, void* payload) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    // USER_CANCEL goes back to the main menu.
    bool OnEvent(unsigned msgID) override;

    UIPageDesc const& GetDesc() const { return m_Desc; }
    UIPageDesc& GetDesc() { return m_Desc; }

private:
    UIPageDesc m_Desc;
public:
    MenuState Result;                        // MENU_STATE_NONE until the page is left
private:
    CUITextMsgButton* m_Connect;
    CUITextMsgButton* m_MainMenu;
    CUITextMsgButton* m_SetFilter;
    CUIFastTable* m_ServerTable;
    CUIScroll* m_ServerScroll;
    CUIRichTextWin* m_ListServerStatus;
    CUIRichTextWin* m_ServerDetails;
    CUITextMsgButton* m_Refresh;
    CUIRichTextWin* m_Title;
    CUIRichTextWin* m_SubTitle;
    CWin3D* m_ServerInfoBox;
    CWin3D* m_ServerSelectBox;
    CUIRichTextWin* m_Legend;
    CWin3D* m_Version;                          // created by CreateVersionText, deleted by Destroy
    Vector m_InfoBoxHome;                    // position at rest
    Vector m_SelectBoxHome;                  // position at rest
    double m_SlideT;                           // time of the movement, see SLIDE_IN_START
    bool m_Leaving;
    ServerSelectLeave m_LeaveDirection;
    int m_FirstVisible;                        // first shown server of the sorted list
    RenderDisplayList m_ColumnHeaders[SERVER_COLUMN_COUNT];
    RenderDisplayList m_DetailsHeader;
    RenderDisplayList m_DetailsRestricted;
    RenderDisplayList m_PingUnknown;           // for a ping that is not known yet
    RenderDisplayList m_PingNone;              // for a server that does not answer
    RenderDisplayList m_TextYes;
    RenderDisplayList m_TextNo;
    // The server needs a password.
    RenderDisplayList m_DetailsPassword;
    // The server takes no new players.
    RenderDisplayList m_DetailsNoNewPlayers;
    RenderDisplayList m_TitleText;
    RenderDisplayList m_SubTitleText;
    RenderDisplayList m_LegendSkullText;
    RenderDisplayList m_LegendLockText;
    RenderDisplayList m_StatusDisconnected;
    // Also shown for a failed connection.
    RenderDisplayList m_StatusConnecting;
    RenderDisplayList m_StatusConnected;
    RenderDisplayList m_SubTitleLan;
    RenderDisplayList m_SubTitleInternet;
    CTextRenderContext::CTextImage* m_UpPip;         // sort arrow, descending
    CTextRenderContext::CTextImage* m_DownPip;       // sort arrow, ascending
    CTextRenderContext::CTextImage* m_Locked;        // for the selected row
    CTextRenderContext::CTextImage* m_Skull;         // for the selected row
    CTextRenderContext::CTextImage* m_GrayLock;      // for a server of another version
    CTextRenderContext::CTextImage* m_GraySkull;     // for a server of another version
    CTextRenderContext::CTextImage* m_BlueLock;
    CTextRenderContext::CTextImage* m_BlueSkull;
    // Loaded but not drawn.
    CTextRenderContext::CTextImage* m_ServerConnectImage;
    CTextRenderContext::CTextImage* m_ServerNoConnectImage;
    bool m_ListRequested;            // g_LoginMgr has accepted the request for the list
    unsigned m_SortColumn;
    bool m_Ascending[SERVER_COLUMN_COUNT];
    CServerFilter m_Filter;
    unsigned m_SelectedServerID;               // -1 = none
    IGunConnection::ConnectStatus m_ListStatus;
    UIFastTableEdges m_Edges;                 // stored in the registry

    // Stores the edges in HKCU\Software\Microsoft\Microsoft Games\Freelancer\1.0\ServerTable.
    bool SaveEdges();
    // Shows the version of the game.
    void CreateVersionText();
    // The stored edges, or the default ones for the columns.
    void RestoreTableEdges();
    // Sets the text of a cell. In row 0, the header, the sorted column gets the arrow.
    void SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                 bool versionMatch, bool selected);
    void FillHeaderRow();
    // Removes the details of a server.
    void RefreshDetailsText();
    void RefreshListStatus();
    // Fills the visible rows with the filtered and sorted servers.
    void RebuildTable();
    void FillRow(unsigned row, ServerInfo const* server);
    void ClearRow(unsigned row);
    void EmptyRowsFrom(int firstRow);
    // Shows the details of the selected server and stores its id.
    void ShowSelectedRow();
    // newServer scrolls to the top.
    void ShowServerDetails(ServerInfo const* server, bool newServer);
    // The legend never has one.
    void SetToolTipsEnabled(bool enabled);
    // Starts the movement out. The caller sets m_LeaveDirection.
    void BeginLeave();
    // Asks for the password if the server needs one. False for a server of another version, when
    // the player cancels, or when the connection fails.
    bool ConnectToServer(ServerInfo const* server);
    // Null when none is selected. The pointer can point into the payload of the row, which FillRow
    // replaces.
    ServerInfo const* GetSelectedServer();
    void ConnectToSelectedServer();
    void UpdateServerList();
    void SlideIn();
    void SlideOut();
    void PlaceSlidingControls();

    CPageServerSelect(CPageServerSelect const&) = delete;
    CPageServerSelect& operator=(CPageServerSelect const&) = delete;
};

CPageServerSelect& GetPageServerSelect();
