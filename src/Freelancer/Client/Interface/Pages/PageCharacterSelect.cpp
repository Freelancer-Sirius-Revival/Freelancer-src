// CPageCharacterSelect.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class PageCharacterSelect.

#include "PageCharacterSelect.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Network/ConnectFlow.h"
#include "Common/AccountLimits.h"
#include "Common/ClientMath.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsRdl.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/LoadingScreen.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "NeuroNet/Dialogs/NNConfirm.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "Network/ServerConnect.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/UIPage/UIFastTable.h"
#include "Interface/UIPage/UIRichTextWin.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/UIPage/UITextMsgButton.h"
#include "Common/Graphics/OpenGL.h"
#include "MenuNavState.h"

#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

CharacterID g_NoCharacterID;

CharacterCreateSelection g_CharacterCreateSelection;

namespace
{
    CPageCharacterSelect s_PageCharacterSelect;

    char const CHARACTER_TABLE_KEY[] = "CharacterTable"; // also the name of the widget

    unsigned const COLUMN_HEADER_IDS[CHARACTER_COLUMN_COUNT] = {
        IDS_COLUMN_CHARACTER_NAME, IDS_COLUMN_RANK, IDS_COLUMN_FUNDS, IDS_COLUMN_SHIP_TYPE,
        IDS_COLUMN_LOCATION};
    unsigned const COLUMN_HEADER_TIP_IDS[CHARACTER_COLUMN_COUNT] = {
        IDS_TIP_CHARACTER_NAME_COLUMN, IDS_TIP_CHARACTER_RANK, IDS_TIP_CHARACTER_FUNDS,
        IDS_TIP_CHARACTER_SHIP_TYPE, IDS_TIP_CHARACTER_LOCATION};
    // Used when the registry has none.
    float const DEFAULT_COLUMN_EDGES[CHARACTER_COLUMN_COUNT] = {0.0f, 0.228489995f, 0.316978991f, 0.413801998f,
                                          0.640625f};

    // m_SlideT goes from SLIDE_IN_START past 0 while the page moves in, stays at SLIDE_SETTLED, and
    // goes from 0 to SLIDE_OUT_HIDDEN while it moves out.
    constexpr double SLIDE_IN_START = -1.0;
    constexpr double SLIDE_IN_END = 1.0;
    constexpr double SLIDE_SETTLED = 2.0;
    constexpr double SLIDE_IN_SPEED = 1.3;
    constexpr double SLIDE_OUT_SPEED = 1.5;
    constexpr double SLIDE_IN_MAX_FRAME_SECONDS = 0.5;
    constexpr double SLIDE_OUT_HIDDEN = -0.9;
    // The sound plays between these times.
    constexpr double SLIDE_IN_SWISH_FROM = -0.5;
    constexpr double SLIDE_IN_SWISH_TO = -0.1;
    // The boxes for the characters and the server details move further than the buttons.
    constexpr float BOX_SLIDE_FACTOR = 1.20000005f;

    // qsort functions for CharacterInfo*.

    CharacterSet::CharacterInfo const* ElementOf(void const* element)
    {
        return *static_cast<CharacterSet::CharacterInfo* const*>(element);
    }

    // Retail: 0x00568f70
    int __cdecl CompareNameUp(void const* a, void const* b)
    {
        return _wcsicoll(ElementOf(a)->Name.c_str(), ElementOf(b)->Name.c_str());
    }

    // Retail: 0x00568fd0
    int __cdecl CompareRankUp(void const* a, void const* b)
    {
        return (int)(ElementOf(a)->Rank - ElementOf(b)->Rank);
    }

    // Retail: 0x00568fb0
    int __cdecl CompareMoneyUp(void const* a, void const* b)
    {
        return ElementOf(a)->Money - ElementOf(b)->Money;
    }

    // Retail: 0x00568ff0
    int __cdecl CompareShipUp(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetShipArchName(ElementOf(b)->ShipArchetype);
        RenderDisplayList const* const nameA = ChatGetShipArchName(ElementOf(a)->ShipArchetype);
        return LexCompare(*nameA, *nameB, false);
    }

    // Retail: 0x00569030
    int __cdecl CompareSystemUp(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetSystemName(ElementOf(b)->SystemID);
        RenderDisplayList const* const nameA = ChatGetSystemName(ElementOf(a)->SystemID);
        return LexCompare(*nameA, *nameB, false);
    }

    // Retail: 0x00569070
    int __cdecl CompareNameDown(void const* a, void const* b)
    {
        return -_wcsicoll(ElementOf(a)->Name.c_str(), ElementOf(b)->Name.c_str());
    }

    // Retail: 0x005690b0
    int __cdecl CompareRankDown(void const* a, void const* b)
    {
        return (int)(ElementOf(b)->Rank - ElementOf(a)->Rank);
    }

    // Retail: 0x005690d0
    int __cdecl CompareMoneyDown(void const* a, void const* b)
    {
        return ElementOf(b)->Money - ElementOf(a)->Money;
    }

    // Retail: 0x005690f0
    int __cdecl CompareShipDown(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetShipArchName(ElementOf(b)->ShipArchetype);
        RenderDisplayList const* const nameA = ChatGetShipArchName(ElementOf(a)->ShipArchetype);
        return -LexCompare(*nameA, *nameB, false);
    }

    // Retail: 0x00569130
    int __cdecl CompareSystemDown(void const* a, void const* b)
    {
        RenderDisplayList const* const nameB = ChatGetSystemName(ElementOf(b)->SystemID);
        RenderDisplayList const* const nameA = ChatGetSystemName(ElementOf(a)->SystemID);
        return -LexCompare(*nameA, *nameB, false);
    }

    typedef int(__cdecl* CharacterCompareFn)(void const*, void const*);

    CharacterCompareFn const ASCENDING_COMPARE[CHARACTER_COLUMN_COUNT] = {CompareNameUp, CompareRankUp, CompareMoneyUp,
                                                    CompareShipUp, CompareSystemUp};
    CharacterCompareFn const DESCENDING_COMPARE[CHARACTER_COLUMN_COUNT] = {CompareNameDown, CompareRankDown,
                                                     CompareMoneyDown, CompareShipDown,
                                                     CompareSystemDown};

    void SetButtonActiveAndInteractive(CUITextMsgButton* button, bool live)
    {
        if (live)
        {
            button->Flags |= WIN3D_ACTIVE;
            button->SetInteractive(true);
        }
        else
        {
            button->Flags &= ~WIN3D_ACTIVE;
            button->SetInteractive(false);
        }
    }

    // The first faction that has a base, a package and a pilot, with the first of each. False when
    // the file of the key NewCharDB in freelancer.ini has no such faction.
    bool SelectFirstFaction()
    {
        memset(&g_CharacterCreateSelection, 0, sizeof(g_CharacterCreateSelection));
        std::vector<NewCharFaction> const& factions = g_LoginMgr.GetFactions();
        for (size_t index = 0; index < factions.size(); ++index)
        {
            NewCharFaction const& faction = factions[index];
            if (faction.Bases.empty() || faction.Packages.empty() || faction.Pilots.empty())
                continue;
            g_CharacterCreateSelection.FactionIndex = (int)index;
            g_CharacterCreateSelection.Info.FactionID = faction.NicknameID;
            g_CharacterCreateSelection.Info.BaseID = *faction.Bases.begin();
            g_CharacterCreateSelection.Info.PackageID = *faction.Packages.begin();
            g_CharacterCreateSelection.Info.PilotID = *faction.Pilots.begin();
            return true;
        }
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: the NewCharDB file of freelancer.ini has no [Faction] with base, "
                "package and pilot; no character can be created\n",
                __FILE__, __LINE__);
        return false;
    }
} // namespace

CPageCharacterSelect::CCharacterRowData::CCharacterRowData(CharacterID const& source)
{
    ID = source;
}

// Retail: 0x0056ae70
CPageCharacterSelect::CCharacterRowData::~CCharacterRowData()
{
}

// Retail: 0x00567020
CPageCharacterSelect::CPageCharacterSelect()
    : UIPage::CMasterWin(m_Desc.GetPageData())
    , m_Result(MENU_STATE_NONE)
    , m_CharacterTable(nullptr)
    , m_CharacterScroll(nullptr)
    , m_LoadCharacter(nullptr)
    , m_NewCharacter(nullptr)
    , m_DeleteCharacter(nullptr)
    , m_Back(nullptr)
    , m_MainMenu(nullptr)
    , m_CharacterBox(nullptr)
    , m_MotdBox(nullptr)
    , m_ServerDetailsBox(nullptr)
    , m_Title(nullptr)
    , m_ServerDetails(nullptr)
    , m_Motd(nullptr)
    , m_MotdVersion(0)
    , m_UpPip(nullptr)
    , m_DownPip(nullptr)
    , m_SortColumn(CHARACTER_COLUMN_NAME)
    , m_Ascending{false, false, false, false, false}
    , m_CharacterChosen(false)
    , m_FirstVisible(0)
    , m_CharacterBoxHome{0.0f, 0.0f, 0.0f}
    , m_MotdBoxHome{0.0f, 0.0f, 0.0f}
    , m_DetailsBoxHome{0.0f, 0.0f, 0.0f}
    , m_SlideT(0.0)
    , m_Leaving(false)
    , m_LeaveDirection(CHAR_SELECT_LEAVE_NONE)
    , m_LoadRequested(false)
    , m_IntroBaseLeft(false)
{
    m_CurrentCharacter = g_NoCharacterID;
}

// Retail: 0x0056aeb0
CPageCharacterSelect::~CPageCharacterSelect()
{
}

// Retail: 0x00567350
bool CPageCharacterSelect::SaveEdges()
{
    return m_Edges.SaveToKey(CHARACTER_TABLE_KEY);
}

// Retail: 0x00567290
void CPageCharacterSelect::Destroy()
{
    UnregisterEvent(USER_CANCEL);
    if (m_CharacterTable != nullptr)
    {
        m_CharacterTable->GetEdges(&m_Edges);
        SaveEdges();
        m_CharacterTable->GetDeviceTRC()->DestroyImage(m_UpPip);
        m_CharacterTable->GetDeviceTRC()->DestroyImage(m_DownPip);
    }
    UIPage::CMasterWin::Destroy();

    m_CharacterTable = nullptr;
    m_CharacterScroll = nullptr;
    m_LoadCharacter = nullptr;
    m_NewCharacter = nullptr;
    m_DeleteCharacter = nullptr;
    m_Back = nullptr;
    m_MainMenu = nullptr;
    m_CharacterBox = nullptr;
    m_MotdBox = nullptr;
    m_ServerDetailsBox = nullptr;
    m_Title = nullptr;
    m_ServerDetails = nullptr;
    m_Motd = nullptr;
}

// Retail: 0x005674a0
bool CPageCharacterSelect::Create(CWin3D* newParent, void* /*Payload*/)
{
    UIPage::CMasterWin::Create(newParent, nullptr);
    m_Result = MENU_STATE_NONE;

    m_CharacterTable = static_cast<CUIFastTable*>(FindWidget(CHARACTER_TABLE_KEY));
    m_CharacterScroll = static_cast<CUIScroll*>(FindWidget("CharacterScroll"));
    m_LoadCharacter = static_cast<CUITextMsgButton*>(FindWidget("LoadCharacter"));
    m_NewCharacter = static_cast<CUITextMsgButton*>(FindWidget("NewCharacter"));
    m_DeleteCharacter = static_cast<CUITextMsgButton*>(FindWidget("DeleteCharacter"));
    m_Back = static_cast<CUITextMsgButton*>(FindWidget("Back"));
    m_MainMenu = static_cast<CUITextMsgButton*>(FindWidget("MainMenu"));
    m_CharacterBox = FindWidget("CharacterBox");
    m_MotdBox = FindWidget("MOTDBox");
    m_ServerDetailsBox = FindWidget("ServerDetailsBox");
    m_Title = static_cast<CUIRichTextWin*>(FindWidget("Title"));
    m_ServerDetails = static_cast<CUIRichTextWin*>(FindWidget("ServerDetails"));
    m_Motd = static_cast<CUIRichTextWin*>(FindWidget("MOTD"));
    m_CharacterChosen = false;

    RegisterEvent(USER_CANCEL);

    m_CharacterTable->SetTipMode(TABLE_TIP_CELL);
    m_CharacterTable->SetToolTipEnabled(true);
    m_UpPip = m_CharacterTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\uppip.bmp");
    m_DownPip =
        m_CharacterTable->GetDeviceTRC()->CreateImage("interface\\intro\\images\\DownPip.bmp");

    for (unsigned column = 0; column < CHARACTER_COLUMN_COUNT; ++column)
    {
        RdlClear(m_ColumnHeaders[column]);
        LoadIDsIntoRdl(COLUMN_HEADER_IDS[column], m_ColumnHeaders[column]);
        RdlRemoveLastParagraph(m_ColumnHeaders[column]);
        m_Ascending[column] = true;
        ToolTipHoverInfo* const tip = m_CharacterTable->GetCellTip(0, column);
        if (tip != nullptr)
            tip->IDsAlt = COLUMN_HEADER_TIP_IDS[column];
    }

    LoadIDs(m_ServerNameText, IDS_SERVER_NAME);
    LoadIDs(m_DetailsHeader, IDS_SERVER_DESCRIPTION);
    LoadIDs(m_DetailsPassword, IDS_SERVER_REQUIRES_PASSWORD_CONNECT);
    LoadIDs(m_DetailsNoNewPlayers, IDS_ACCOUNT_CREATION_DISABLED_SERVER);
    LoadIDsCut(m_TitleText, IDS_SELECT_A_CHARACTER);
    LoadIDsCut(m_MotdHeader, IDS_SERVER_NEWS);
    LoadIDsCut(m_DetailsRestricted, IDS_OTHER_INFORMATION);

    ColorRGBA8 const chromeColor = g_HUDChromeColorRGBA;
    m_CharacterTable->SetFrameColor(chromeColor);
    m_CharacterTable->SetGrabDistance(0.00400000019f);
    m_CharacterTable->SetResizable(false, true);
    m_CharacterTable->SetLayoutFlag(true);
    m_CharacterTable->SetHeaderRows(1);
    m_CharacterTable->SetBorders(false, false, false, true);
    m_CharacterTable->SetRowHighlights(false);

    m_CharacterScroll->SetArrowColors(chromeColor, chromeColor);
    m_CharacterScroll->SetBarColors(chromeColor, chromeColor);
    m_CharacterScroll->SetRange(
        0.0f,
        (float)(unsigned)(m_CharacterTable->GetRowEdges().size() - 1));
    m_CharacterScroll->SetPage(
        (float)(unsigned)(m_CharacterTable->GetRowEdges().size() - 1));
    m_CharacterScroll->SetStep(1.0f);
    m_CharacterScroll->SetValue(0.0f);
    m_ServerDetails->SetAutoScrollbar(true);
    m_Motd->SetAutoScrollbar(true);

    m_MotdVersion = 0;
    RefreshMotd();

    RestoreTableEdges();

    m_Title->ClearContent();
    m_Title->AppendStyle(TEXT_STYLE_SCREEN_TITLE);
    m_Title->AppendReference(m_TitleText);

    m_SelectedCharacter = g_NoCharacterID;

    // A page file can have another number of columns.
    if (m_CharacterTable->GetColEdges().size() == CHARACTER_COLUMN_COUNT)
        FillHeaderRow();

    ShowServerDetails();

    g_LoginMgr.ReloadFactions();
    if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_ANSWERED)
        RebuildTable();

    m_NewCharacter->ShowAndActivate();
    m_LoadCharacter->ShowAndActivate();
    m_DeleteCharacter->ShowAndActivate();
    UpdateButtons();

    m_SlideT = SLIDE_IN_START;
    m_Leaving = false;
    m_LeaveDirection = CHAR_SELECT_LEAVE_BACK;

    m_LoadCharacter->SetSkipUpload(true);
    m_NewCharacter->SetSkipUpload(true);
    m_DeleteCharacter->SetSkipUpload(true);
    m_Back->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_ServerDetails->HideAndDeactivate();
    m_Motd->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CharacterTable->HideAndDeactivate();
    m_CharacterScroll->HideAndDeactivate();

    m_CharacterBoxHome = m_CharacterBox->Placement.translation;
    m_MotdBoxHome = m_MotdBox->Placement.translation;
    m_DetailsBoxHome = m_ServerDetailsBox->Placement.translation;
    return true;
}

void CPageCharacterSelect::RestoreTableEdges()
{
    if (!m_Edges.LoadFromKey(CHARACTER_TABLE_KEY))
    {
        m_CharacterTable->GetEdges(&m_Edges);
        size_t const count = std::min<size_t>(m_Edges.Cols.size(), CHARACTER_COLUMN_COUNT);
        std::copy_n(DEFAULT_COLUMN_EDGES, count, m_Edges.Cols.begin());
    }
    m_CharacterTable->SetEdges(&m_Edges);
}

void CPageCharacterSelect::FillHeaderRow()
{
    for (unsigned column = 0; column < CHARACTER_COLUMN_COUNT; ++column)
        SetCell(0, column, &m_ColumnHeaders[column], false, false);
    m_CharacterTable->GetRow(0)->Hoverable = false;
}

void CPageCharacterSelect::ShowServerDetails()
{
    ServerInfo const server = g_LoginMgr.GetCurrentServer();
    m_ServerDetails->ClearContent();
    m_ServerDetails->AppendJustify(TEXT_JUSTIFY_CENTER);
    m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
    m_ServerDetails->AppendReference(m_ServerNameText);
    m_ServerDetails->AppendParagraph();
    m_ServerDetails->AppendJustify(TEXT_JUSTIFY_LEFT);
    m_ServerDetails->AppendStyle(TEXT_STYLE_PAGE_BODY);
    {
        CTextNode const name(server.Name.c_str(), -1);
        m_ServerDetails->AppendNode(name);
    }
    m_ServerDetails->AppendParagraph();
    m_ServerDetails->AppendJustify(TEXT_JUSTIFY_CENTER);
    m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
    m_ServerDetails->AppendReference(m_DetailsHeader);
    m_ServerDetails->AppendParagraph();
    m_ServerDetails->AppendJustify(TEXT_JUSTIFY_LEFT);
    m_ServerDetails->AppendStyle(TEXT_STYLE_PAGE_BODY);
    RenderDisplayList description;
    AppendTextAsRdl(server.Description.c_str(), (unsigned)server.Description.size(),
                    description, false);
    m_ServerDetails->AppendContent(description);
    m_ServerDetails->AppendParagraph();

    if (!server.AllowNewPlayers || server.Password)
    {
        m_ServerDetails->AppendJustify(TEXT_JUSTIFY_CENTER);
        m_ServerDetails->AppendStyle(TEXT_STYLE_LIST);
        m_ServerDetails->AppendReference(m_DetailsRestricted);
        m_ServerDetails->AppendParagraph();
        m_ServerDetails->AppendStyle(TEXT_STYLE_PAGE_BODY);
        m_ServerDetails->AppendJustify(TEXT_JUSTIFY_LEFT);
        if (!server.AllowNewPlayers)
        {
            m_ServerDetails->AppendReference(m_DetailsNoNewPlayers);
            m_ServerDetails->AppendParagraph();
        }
        if (server.Password)
        {
            m_ServerDetails->AppendReference(m_DetailsPassword);
            m_ServerDetails->AppendParagraph();
        }
    }
}

// Retail: 0x00568880
void CPageCharacterSelect::SetCell(unsigned row, unsigned column, RenderDisplayList const* content,
                                  bool enabled, bool selected)
{
    UIFastTableCell* cell = nullptr;
    if (!m_CharacterTable->GetCell(row, column, &cell))
        return;
    RdlClear(cell->Source);

    bool sortArrow = false;
    if (row == 0)
    {
        if (column == m_SortColumn)
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER_SORTED);
            RdlAppendClone(cell->Source, style);
            sortArrow = true;
        }
        else
        {
            CStyleNode const style(TEXT_STYLE_COLUMN_HEADER);
            RdlAppendClone(cell->Source, style);
        }
        CJustifyNode const justify(TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->Source, justify);
    }
    else
    {
        unsigned short const styleID =
            !enabled ? TEXT_STYLE_DISABLED
                      : (selected ? TEXT_STYLE_ROW_SELECTED
                                   : TEXT_STYLE_ROW);
        {
            CStyleNode const style(styleID);
            RdlAppendClone(cell->Source, style);
        }
        CJustifyNode const justify(column == CHARACTER_COLUMN_NAME ? TEXT_JUSTIFY_LEFT : TEXT_JUSTIFY_CENTER);
        RdlAppendClone(cell->Source, justify);
    }

    RdlAppendCopy(cell->Source, *content);

    if (sortArrow)
    {
        CImageNode const arrow(m_Ascending[column] ? m_DownPip : m_UpPip);
        RdlAppendClone(cell->Source, arrow);
    }
    m_CharacterTable->InvalidateCell(row, column);
}

// Retail: 0x00568d10
void CPageCharacterSelect::RebuildTable()
{
    m_CharacterTable->ClearSelection();

    int const characterCount = (int)g_LoginMgr.Characters.Count();
    unsigned const rowCount = (unsigned)m_CharacterTable->GetRowEdges().size();
    m_CharacterScroll->SetRange(0.0f, (float)characterCount);
    int const visibleRows = (int)rowCount - 1;
    m_CharacterScroll->SetPage((float)visibleRows);
    m_CharacterScroll->SetStep(1.0f);
    m_FirstVisible = (int)m_CharacterScroll->GetValue();
    if (characterCount > visibleRows)
        m_CharacterScroll->ShowAndActivate();
    else
        m_CharacterScroll->HideAndDeactivate();

    std::vector<CharacterSet::CharacterInfo*> characters((size_t)characterCount);
    for (int index = 0; index < characterCount; ++index)
        characters[(size_t)index] = g_LoginMgr.CharacterAt(index);

    if (characterCount != 0)
    {
        CharacterCompareFn const compare = m_Ascending[m_SortColumn]
                                              ? ASCENDING_COMPARE[m_SortColumn]
                                              : DESCENDING_COMPARE[m_SortColumn];
        qsort(characters.data(), (size_t)characterCount,
              sizeof(CharacterSet::CharacterInfo*), compare);
    }
    else
    {
        m_SelectedCharacter = g_NoCharacterID;
    }

    unsigned row = 1;
    for (int index = m_FirstVisible; index < characterCount; ++index, ++row)
    {
        if (row >= rowCount)
            return;
        CharacterSet::CharacterInfo* const character = characters[(size_t)index];
        if (character != nullptr)
        {
            FillRow(row, character);
            if (character->ID == m_SelectedCharacter)
                m_CharacterTable->SelectRow(row);
        }
    }

    for (; row < rowCount; ++row)
    {
        ClearRow(row);
        m_CharacterTable->GetRow(row)->Selectable = false;
        m_CharacterTable->GetRow(row)->Hoverable = false;
    }
}

// Retail: 0x00569170
void CPageCharacterSelect::FillRow(unsigned row, CharacterSet::CharacterInfo const* character)
{
    bool const selected = character->ID == m_SelectedCharacter;

    {
        RenderDisplayList text;
        CTextNode const node(character->Name.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, CHARACTER_COLUMN_NAME, &text, true, selected);
    }

    {
        std::wstringstream stream;
        stream << character->Money << std::ends;
        std::wstring const digits = stream.str();
        RenderDisplayList text;
        CTextNode const node(digits.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, CHARACTER_COLUMN_MONEY, &text, true, selected);
    }

    {
        std::wstringstream stream;
        stream << character->Rank << std::ends;
        std::wstring const digits = stream.str();
        RenderDisplayList text;
        CTextNode const node(digits.c_str(), -1);
        RdlAppendClone(text, node);
        SetCell(row, CHARACTER_COLUMN_RANK, &text, true, selected);
    }

    SetCell(row, CHARACTER_COLUMN_SHIP, ChatGetShipArchName(character->ShipArchetype), true, selected);
    SetCell(row, CHARACTER_COLUMN_SYSTEM, ChatGetSystemName(character->SystemID), true, selected);

    // The payload now holds the only reference.
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(row);
    rowRecord->Selectable = true;
    rowRecord->Hoverable = true;
    CCharacterRowData* const data = new CCharacterRowData(character->ID);
    rowRecord->Payload.Assign(data);
    data->Release();
}

// Retail: 0x00569670
bool CPageCharacterSelect::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    if (msg == WIN_MSG_COMMAND)
    {
        PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
        CharacterSelectLeave direction = CHAR_SELECT_LEAVE_NONE;
        switch (param2)
        {
        case CHAR_SELECT_CMD_BACK:
            direction = CHAR_SELECT_LEAVE_BACK;
            break;
        case CHAR_SELECT_CMD_MAIN_MENU:
            direction = CHAR_SELECT_LEAVE_MAIN_MENU;
            break;
        case CHAR_SELECT_CMD_NEW:
            if (!SelectFirstFaction())
                return true;
            direction = CHAR_SELECT_LEAVE_NEW;
            break;
        case CHAR_SELECT_CMD_LOAD:
            direction = CHAR_SELECT_LEAVE_LOAD;
            break;
        case CHAR_SELECT_CMD_DELETE:
        {
            unsigned selectedRow = param2;
            if (!m_CharacterTable->GetSelectedRow(&selectedRow))
                return true;

            UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(selectedRow);
            if (rowRecord->Payload.Object == nullptr)
                return true;

            CCharacterRowData const* const data =
                static_cast<CCharacterRowData const*>(rowRecord->Payload.Object);
            CharacterSet::CharacterInfo const* const character =
                g_LoginMgr.FindCharacterByID(data->ID);
            NNConfirmOpenFormatted(this, character->Name.c_str(), nullptr);
            return true;
        }
        default:
            return false;
        }

        BeginLeave();
        m_LeaveDirection = direction;
        return true;
    }

    if (msg == WIN_MSG_SELECTION_CHANGED)
    {
        if ((uintptr_t)param2 != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        SelectClickedRow();
        UpdateButtons();
        return true;
    }

    if (msg == WIN_MSG_CONFIRM_ANSWER)
    {
        if (param2 == 0)
        {
            ProcessMessage(WIN_MSG_COMMAND, CHAR_SELECT_CMD_CONFIRM_NO, 0);
            return true;
        }
        if (param2 != 1)
            return true;
        DeleteSelectedCharacter();
        RebuildTable();
        UpdateButtons();
        return true;
    }

    if (msg == WIN_MSG_PRESS)
    {
        // A click on a column header sorts by the column, or changes the direction.
        if ((uintptr_t)param2 != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        unsigned const column = param3 & CUIFastTable::PRESS_COLUMN_MASK;
        if ((param3 & CUIFastTable::PRESS_ROW_MASK) != 0 || column >= CHARACTER_COLUMN_COUNT)
            return false;
        if (column == m_SortColumn)
            m_Ascending[column] = !m_Ascending[column];
        else
            m_SortColumn = column;
        FillHeaderRow();
        RebuildTable();
        return true;
    }

    if (msg == WIN_MSG_DOUBLE_CLICK)
    {
        if ((uintptr_t)param2 != reinterpret_cast<uintptr_t>(m_CharacterTable))
            return false;
        BeginLeave();
        m_LeaveDirection = CHAR_SELECT_LEAVE_LOAD;
        return true;
    }

    if (msg == WIN_MSG_SCROLL)
    {
        RebuildTable();
        return true;
    }
    return false;
}

// Draws the old and the new row again.
void CPageCharacterSelect::SelectClickedRow()
{
    CharacterID const oldSelection = m_SelectedCharacter;
    m_SelectedCharacter = g_NoCharacterID;
    unsigned clickedRow = 0;
    if (!m_CharacterTable->GetSelectedRow(&clickedRow))
        return;
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(clickedRow);
    if (rowRecord->Payload.Object == nullptr)
        return;
    m_SelectedCharacter = static_cast<CCharacterRowData const*>(rowRecord->Payload.Object)->ID;

    CharacterSet::CharacterInfo* newCharacter = nullptr;
    CharacterSet::CharacterInfo* oldCharacter = nullptr;
    int const count = (int)g_LoginMgr.Characters.Count();
    for (int index = 0; index < count; ++index)
    {
        if (newCharacter != nullptr && oldCharacter != nullptr)
            break;
        CharacterSet::CharacterInfo* const character = g_LoginMgr.CharacterAt(index);
        if (character->ID == m_SelectedCharacter)
            newCharacter = character;
        if (character->ID == oldSelection)
            oldCharacter = character;
    }
    if (newCharacter != nullptr)
        FillRow(clickedRow, newCharacter);
    if (oldCharacter == nullptr)
        return;

    for (unsigned row = 1; row < m_CharacterTable->GetRowEdges().size(); ++row)
    {
        UIFastTableRow* const other = m_CharacterTable->GetRow(row);
        if (other->Payload.Object != nullptr &&
            static_cast<CCharacterRowData const*>(other->Payload.Object)->ID == oldSelection)
        {
            FillRow(row, oldCharacter);
            return;
        }
    }
}

// After a failure it requests the list of characters again, and goes to the list of servers when
// that fails too.
void CPageCharacterSelect::DeleteSelectedCharacter()
{
    unsigned selectedRow = 1;
    m_CharacterTable->GetSelectedRow(&selectedRow);
    CharacterID const victim =
        static_cast<CCharacterRowData const*>(m_CharacterTable->GetRow(selectedRow)->Payload.Object)
            ->ID;
    ServerWaitResult const destroyed = g_LoginMgr.DestroyCharacter(victim);
    if (destroyed == SERVER_WAIT_ANSWERED)
    {
        m_CharacterTable->ClearSelection();
        m_SelectedCharacter = g_NoCharacterID;
    }
    else if (destroyed == SERVER_WAIT_CANCELLED)
    {
        m_Result = MENU_STATE_SERVER_SELECT;
    }
    else
    {
        CNNError::RunModal(IDS_ERR_CHARACTER_NOT_DESTROYED, false, nullptr);
        g_LoginMgr.ReloadFactions();
        ServerWaitResult const relisted = g_LoginMgr.RequestCharacterInfo();
        if (relisted != SERVER_WAIT_ANSWERED)
        {
            if (relisted != SERVER_WAIT_CANCELLED)
                CNNError::RunModal(IDS_ERR_CHARACTER_LIST_FAILED, false, nullptr);
            m_Result = MENU_STATE_SERVER_SELECT;
        }
    }
}

// Retail: 0x0056a150
void CPageCharacterSelect::DisableToolTips()
{
    m_LoadCharacter->SetToolTipEnabled(false);
    m_NewCharacter->SetToolTipEnabled(false);
    m_DeleteCharacter->SetToolTipEnabled(false);
    m_Back->SetToolTipEnabled(false);
    m_MainMenu->SetToolTipEnabled(false);
    m_ServerDetails->SetToolTipEnabled(false);
    m_Motd->SetToolTipEnabled(false);
}

// Retail: 0x0056a1b0
void CPageCharacterSelect::ClearRow(unsigned row)
{
    for (unsigned column = 0; column < m_CharacterTable->GetColEdges().size(); ++column)
        m_CharacterTable->ClearCell(row, column);
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(row);
    if (rowRecord != nullptr && rowRecord->Payload.Object != nullptr)
        rowRecord->Payload.Reset();
}

// Retail: 0x0056a230
void CPageCharacterSelect::UpdateButtons()
{
    bool const noSelection = m_SelectedCharacter == g_NoCharacterID;
    SetButtonActiveAndInteractive(m_LoadCharacter, !noSelection);
    SetButtonActiveAndInteractive(m_DeleteCharacter, !noSelection);
    SetButtonActiveAndInteractive(m_NewCharacter, g_LoginMgr.Characters.Count() <
                                                      (unsigned)Accounts::g_MaxCharacters);
}

// Retail: 0x0056a300
bool CPageCharacterSelect::OnEvent(unsigned msgID)
{
    if (msgID != USER_CANCEL)
        return UIPage::CMasterWin::OnEvent(msgID);
    if (m_Leaving)
        return true;

    ShutdownServerConnection();
    if (!ConnectToServer(g_Display.INIPath.Text))
    {
        g_LoginMgr.Reset();
    }
    m_Result = MENU_STATE_SERVER_SELECT;
    return true;
}

// Retail: 0x0056a360
void CPageCharacterSelect::Update()
{
    RefreshMotd();
    CWin3D::Update();

    bool const belowOne = m_SlideT < SLIDE_IN_END;
    if (belowOne && !m_Leaving)
    {
        SlideIn();
    }
    else if (m_Leaving)
    {
        SlideOut();
    }

    // MenuNavState has left the intro base: load the selected character.
    if (!m_IntroBaseLeft)
        return;
    m_IntroBaseLeft = false;
    m_LoadRequested = false;
    if (m_CharacterChosen)
        return;
    CLoadingScreen::SetClear(true);
    LoadingScreenStart();
    unsigned selectedRow = 0;
    if (!m_CharacterTable->GetSelectedRow(&selectedRow))
        return;
    UIFastTableRow* const rowRecord = m_CharacterTable->GetRow(selectedRow);
    if (rowRecord->Payload.Object == nullptr)
        return;
    m_CharacterChosen = true;
    m_SelectedCharacter = static_cast<CCharacterRowData const*>(rowRecord->Payload.Object)->ID;
    m_Result = MENU_STATE_ENTER_GAME;
    if (m_SelectedCharacter != m_CurrentCharacter)
        ChatResetForConnect();
    m_CurrentCharacter = m_SelectedCharacter;
}

void CPageCharacterSelect::SlideIn()
{
    double dt = GetClientFrameTimeCapped();
    if (dt > SLIDE_IN_MAX_FRAME_SECONDS)
        dt = SLIDE_IN_MAX_FRAME_SECONDS;
    m_SlideT = dt * SLIDE_IN_SPEED + m_SlideT;

    if (m_SlideT < 0.0)
    {
        Vector const along = {(float)m_SlideT, 0.0f, 0.0f};
        Vector const up = {0.0f, (float)m_SlideT, 0.0f};
        SetButtonOffset(along);
        Vector const characterBox = m_CharacterBoxHome - along * BOX_SLIDE_FACTOR;
        m_CharacterBox->SetPosition(&characterBox);
        Vector const motdBox = m_MotdBoxHome + up;
        m_MotdBox->SetPosition(&motdBox);
        Vector const detailsBox = m_DetailsBoxHome + along * BOX_SLIDE_FACTOR;
        m_ServerDetailsBox->SetPosition(&detailsBox);
    }
    else if (m_SlideT > 0.0)
    {
        Vector const zeroOffset = {0.0f, 0.0f, 0.0f};
        SetButtonOffset(zeroOffset);
        m_CharacterBox->SetPosition(&m_CharacterBoxHome);
        m_MotdBox->SetPosition(&m_MotdBoxHome);
        m_ServerDetailsBox->SetPosition(&m_DetailsBoxHome);
        m_LoadCharacter->SetSkipUpload(false);
        m_NewCharacter->SetSkipUpload(false);
        m_DeleteCharacter->SetSkipUpload(false);
        m_Back->SetSkipUpload(false);
        m_MainMenu->SetSkipUpload(false);
        m_ServerDetails->ShowAndActivate();
        m_Motd->ShowAndActivate();
        m_Title->ShowAndActivate();
        m_CharacterTable->ShowAndActivate();
        int const count = (int)g_LoginMgr.Characters.Count();
        if (count > (int)m_CharacterTable->GetRowEdges().size() - 1)
            m_CharacterScroll->ShowAndActivate();
        else
            m_CharacterScroll->HideAndDeactivate();
        m_LoadCharacter->SetToolTipEnabled(true);
        m_LoadCharacter->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_LOAD_SELECTED_CHARACTER;
        m_NewCharacter->SetToolTipEnabled(true);
        m_NewCharacter->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_CREATE_NEW_CHARACTER;
        m_DeleteCharacter->SetToolTipEnabled(true);
        m_DeleteCharacter->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_DELETE_SELECTED_CHARACTER;
        m_Back->SetToolTipEnabled(true);
        m_Back->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_SELECT_ANOTHER_SERVER;
        m_MainMenu->SetToolTipEnabled(true);
        m_MainMenu->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_BACK_TO_MAIN_MENU;
        m_ServerDetails->SetToolTipEnabled(true);
        m_ServerDetails->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_SERVER_DESCRIPTION;
        m_Motd->SetToolTipEnabled(true);
        m_Motd->GetToolTipHoverInfo()->IDsAlt = IDS_TIP_SERVER_NEWS;
        m_SlideT = SLIDE_SETTLED;
    }

    if (m_SlideT > SLIDE_IN_SWISH_FROM && m_SlideT < SLIDE_IN_SWISH_TO)
        PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
}

void CPageCharacterSelect::SlideOut()
{
    m_SlideT = m_SlideT - GetClientFrameTimeCapped() * SLIDE_OUT_SPEED;
    if (!(m_SlideT > SLIDE_OUT_HIDDEN))
    {
        FinishLeave();
        return;
    }

    Vector const along = {(float)m_SlideT, 0.0f, 0.0f};
    float const negated = (float)(-m_SlideT);
    SetButtonOffset(along);
    float const out[3] = {negated * BOX_SLIDE_FACTOR, 0.0f, 0.0f};
    Vector position = {out[0] + m_CharacterBoxHome.x, out[1] + m_CharacterBoxHome.y,
                       out[2] + m_CharacterBoxHome.z};
    m_CharacterBox->SetPosition(&position);
    position.x = m_MotdBoxHome.x;
    position.y = along.x + m_MotdBoxHome.y;
    position.z = m_MotdBoxHome.z;
    m_MotdBox->SetPosition(&position);
    float const right[3] = {along.x * BOX_SLIDE_FACTOR, along.y * BOX_SLIDE_FACTOR,
                            along.z * BOX_SLIDE_FACTOR};
    position.x = right[0] + m_DetailsBoxHome.x;
    position.y = right[1] + m_DetailsBoxHome.y;
    position.z = right[2] + m_DetailsBoxHome.z;
    m_ServerDetailsBox->SetPosition(&position);
}

void CPageCharacterSelect::FinishLeave()
{
    m_LoadCharacter->HideAndDeactivate();
    m_NewCharacter->HideAndDeactivate();
    m_DeleteCharacter->HideAndDeactivate();
    m_Back->HideAndDeactivate();
    m_MainMenu->HideAndDeactivate();
    m_ServerDetails->HideAndDeactivate();
    m_Motd->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CharacterBox->HideAndDeactivate();
    m_MotdBox->HideAndDeactivate();
    m_ServerDetailsBox->HideAndDeactivate();
    m_Leaving = false;
    if (m_LeaveDirection == CHAR_SELECT_LEAVE_LOAD)
    {
        m_LoadRequested = true;
    }
    else if (m_LeaveDirection == CHAR_SELECT_LEAVE_NEW)
    {
        m_Result = MENU_STATE_CHARACTER_CREATE;
    }
    else if (m_LeaveDirection == CHAR_SELECT_LEAVE_MAIN_MENU)
    {
        ShutdownServerConnection();
        m_Result = MENU_STATE_MAIN_MENU;
    }
    else
    {
        ShutdownServerConnection();
        m_Result = MENU_STATE_MULTIPLAYER;
    }
}

void CPageCharacterSelect::SetButtonOffset(Vector const& offset)
{
    m_LoadCharacter->SetOwnOffset(offset);
    m_NewCharacter->SetOwnOffset(offset);
    m_DeleteCharacter->SetOwnOffset(offset);
    m_Back->SetOwnOffset(offset);
    m_MainMenu->SetOwnOffset(offset);
}

// Retail: 0x0056abb0
void CPageCharacterSelect::RefreshMotd()
{
    int const version = ChatGetServerMotdVersion();
    if (version == m_MotdVersion)
        return;
    m_MotdVersion = version;
    m_Motd->ClearContent();
    m_Motd->AppendJustify(TEXT_JUSTIFY_CENTER);
    m_Motd->AppendStyle(TEXT_STYLE_LIST);
    m_Motd->AppendReference(m_MotdHeader);
    m_Motd->AppendParagraph();
    m_Motd->AppendJustify(TEXT_JUSTIFY_LEFT);
    m_Motd->AppendStyle(TEXT_STYLE_PAGE_BODY);
    m_Motd->AppendContent(*ChatGetServerMotdRdl());
}

// Retail: 0x0056ad40
void CPageCharacterSelect::BeginLeave()
{
    m_Leaving = true;
    m_SlideT = 0.0;
    m_LoadCharacter->SetInteractive(false);
    m_NewCharacter->SetInteractive(false);
    m_DeleteCharacter->SetInteractive(false);
    m_Back->SetInteractive(false);
    m_MainMenu->SetInteractive(false);
    m_LoadCharacter->SetSkipUpload(true);
    m_NewCharacter->SetSkipUpload(true);
    m_DeleteCharacter->SetSkipUpload(true);
    m_Back->SetSkipUpload(true);
    m_MainMenu->SetSkipUpload(true);
    m_ServerDetails->HideAndDeactivate();
    m_Motd->HideAndDeactivate();
    m_Title->HideAndDeactivate();
    m_CharacterTable->HideAndDeactivate();
    m_CharacterScroll->HideAndDeactivate();
    PlayUISoundSlot(UI_SOUND_MOTION_SWISH);
    DisableToolTips();
}

CPageCharacterSelect& GetPageCharacterSelect()
{
    return s_PageCharacterSelect;
}
