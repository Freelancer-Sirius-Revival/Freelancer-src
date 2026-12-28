// The chat panel of the main bar: the history, the lists of channels and players and the close
// button.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class ChatControl.

#pragma once

#include "ChatInit.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/WinControl.h"

class CMsgWin;
class CRichTextWin;

// A row of the channel or player list.
struct ChatControlEntry
{
    unsigned Key;
    RenderDisplayList* Name;    // owned by ChatChannelTable
    ChatPlayerInfo* Info;      // never null
};

class CChatControl : public CWinControl  // retail: ChatControl
{
public:
    // The target that a row selects.
    class CRowData : public UIFastTableRowData  // retail: RowData
    {
    public:
        CRowData()
            : ChatChannel(CHAT_ID_SYSTEM)
        {
        }

        ChatID ChatChannel;
    };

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
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void RefreshCounts();
    void FillBroadcast(int firstItem, unsigned visibleRows);
    void FillPrivate(int firstItem, unsigned visibleRows);
    void RenderPrivateRow(unsigned row, ChatControlEntry const* entry, bool enabled);

private:
    int m_TableGeneration;               // ChatChannelTable::Generation at the last refresh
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
    bool m_SortAscending[PRIVATE_COLUMNS]; // separate for each column
    ChatChannelTable* m_Table;
    CMsgWin* m_HistoryDisplay;
    CRichTextWin* m_PrivateTitle;
    CUIScrollTable* m_BroadcastList;
    CUIScrollTable* m_PrivateList;
    CWinControl* m_BtnCCClose;

private:
    void CreateHistoryDisplay();
    void CreateBroadcastList();
    void CreatePrivateList();
    void RefreshAll();
    CRichTextWin* CreatePaneTitle(char const* name, float x, float paneY, RenderDisplayList& text);
    void RenderBroadcastRow(unsigned row, ChatControlEntry const& entry, ChatID const& current);
    void RenderPrivateHeader();

    CChatControl(CChatControl const&) = delete;
    CChatControl& operator=(CChatControl const&) = delete;
};
