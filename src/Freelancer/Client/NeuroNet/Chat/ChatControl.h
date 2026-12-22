// The chat panel of the NeuroNet bar: the history display, the Broadcast and Private lists with
// their titles and sort headers, and the close button.
//
// NN_MainButton opens it by class name for panel 0x68.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#pragma once

#include "ChatInit.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/WinControl.h"

class CMsgWin;
class CRichTextWin;

// One entry of the lists FillBroadcast and FillPrivate build.
struct ChatControlEntry
{
    unsigned Key;               // ChatID::ID
    RenderDisplayList* Name;    // the name-map value
    ChatPlayerInfo* Info;      // the player-info value, or the shared zero record
};

class CChatControl : public CWinControl  // retail: ChatControl
{
public:
    // The payload of a list row: the chat target the row selects.
    class CRowData : public CUIFastTableRefCounter  // retail: RowData
    {
    public:
        CRowData()
            : ChatChannel(CHAT_ID_SYSTEM)
        {
        }

        ChatID ChatChannel;     // the row's chat target
    };

    // The private list's columns, which are also its sort columns.
    enum PrivateColumn : unsigned
    {
        PRIVATE_COLUMN_NAME = 0,
        PRIVATE_COLUMN_GROUP = 1,
        PRIVATE_COLUMN_RANK = 2,
        PRIVATE_COLUMN_SYSTEM = 3,
        PRIVATE_COLUMNS = 4
    };

    CChatControl();
    ~CChatControl() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    // Handles WIN_NOTIFY_CLICK from m_BtnCCClose.
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t param3) override;

    // The two lists' item counts from the name table.
    void RefreshCounts();
    // The broadcast channel rows from firstItem.
    void FillBroadcast(int firstItem, unsigned visibleRows);
    // The private list: header row, then two rows per player.
    void FillPrivate(int firstItem, unsigned visibleRows);
    // One player's two rows of the private list.
    void RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled);

private:
    int m_TableGeneration;               // m_Table's generation the lists were last filled for
    RenderDisplayList m_HistoryTitleText;
    RenderDisplayList m_BroadcastTitleText;
    RenderDisplayList m_PrivateTitleText;
    RenderDisplayList m_NoneText;
    RenderDisplayList m_Headers[PRIVATE_COLUMNS];
    CTextRenderContext::CTextImage* m_GroupColorImage;
    CTextRenderContext::CTextImage* m_SystemColorImage;
    CTextRenderContext::CTextImage* m_InactiveColorImage;
    CTextRenderContext::CTextImage* m_UpPipImage;
    CTextRenderContext::CTextImage* m_DownPipImage;
    unsigned m_SortColumn;
    bool m_SortAscending[PRIVATE_COLUMNS]; // the ascending comparators
    ChatChannelTable* m_Table;
    CMsgWin* m_HistoryDisplay;
    CRichTextWin* m_HistoryTitle;
    CRichTextWin* m_BroadcastTitle;
    CRichTextWin* m_PrivateTitle;
    CUIScrollTable* m_BroadcastList;
    CUIScrollTable* m_PrivateList;
    CWinControl* m_BtnCCClose;

private:
    // RefreshCounts, then both lists filled from their first item over their row count.
    void RefreshAll();
    // Creates the title of the pane at (x, paneY).
    CRichTextWin* CreatePaneTitle(char const* name, float x, float paneY, RenderDisplayList& text);
    // One channel's row of the broadcast list; current is the chat target.
    void RenderBroadcastRow(unsigned row, ChatControlEntry const& entry, ChatID const& current);
    // The private list's header row.
    void RenderPrivateHeader();

    CChatControl(CChatControl const&) = delete;
    CChatControl& operator=(CChatControl const&) = delete;
};
