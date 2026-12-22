// The "Select A Star System" dialog: lists the systems with players and opens the chat window of
// the selected one.
//
// Retail: FLServer.exe, class CSelectStarSystemDlg.

#include "StdAfx.h"

#include "SelectStarSystemDlg.h"
#include "ChatSystemDlg.h"
#include "StarSystemList.h"

// Constants local to this file.
namespace
{
    const int SYSTEM_LIST_ID = 1040;
} // namespace

CSelectStarSystemDlg g_SelectStarSystemDlg;

// Retail: 0x00406260
CSelectStarSystemDlg::CSelectStarSystemDlg(CWnd* parent)
    : CDialog(IDD, parent)
{
}

// Retail: 0x004062e0
void CSelectStarSystemDlg::DoDataExchange(CDataExchange* dx)
{
    DDX_Control(dx, SYSTEM_LIST_ID, m_SystemList);
}

BEGIN_MESSAGE_MAP(CSelectStarSystemDlg, CDialog)
    ON_LBN_DBLCLK(SYSTEM_LIST_ID, &CSelectStarSystemDlg::OnDblClkSystemList)
    ON_WM_MEASUREITEM()
END_MESSAGE_MAP()

// Retail: 0x00406450
void CSelectStarSystemDlg::OnDblClkSystemList()
{
    OnOK();
}

// Retail: 0x00406340
BOOL CSelectStarSystemDlg::OnInitDialog()
{
    CDialog::OnInitDialog();
    FillStarSystemList(1, &m_SystemList);
    return TRUE;
}

// The dialog is modeless: Cancel destroys the window.
// Retail: 0x00406360
void CSelectStarSystemDlg::OnCancel()
{
    DestroyWindow();
}

// Opens the chat window of the selected system, or brings it to the front.
// Retail: 0x00406370
void CSelectStarSystemDlg::OnOK()
{
    const int selection = (int)::SendMessage(m_SystemList.m_hWnd, LB_GETCURSEL, 0, 0);
    if (selection > LB_ERR)
    {
        const unsigned int systemID =
            (unsigned int)::SendMessage(m_SystemList.m_hWnd, LB_GETITEMDATA, selection, 0);
        CChatSystemDlg* chat = CChatSystemDlg::FindBySystem(systemID);
        if (chat == nullptr)
        {
            chat = new CChatSystemDlg(nullptr);
            chat->SetSystemID(systemID);
            chat->Create(CChatSystemDlg::IDD, nullptr);
            chat->ShowWindow(SW_SHOW);
        }
        else
        {
            chat->ShowWindow(SW_SHOW);
            ::BringWindowToTop(chat->m_hWnd);
        }
    }
    DestroyWindow();
}

// Retail: 0x00406460
void CSelectStarSystemDlg::OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo)
{
    if (idCtl != SYSTEM_LIST_ID)
    {
        CDialog::OnMeasureItem(idCtl, measureInfo);
        return;
    }
    CDC measureDC;
    measureDC.Attach(CreateCompatibleDC(nullptr));
    CFont* oldFont = measureDC.SelectObject(&m_SystemList.GetRegularFont());
    TEXTMETRICA metrics;
    measureDC.GetTextMetrics(&metrics);
    measureDC.SelectObject(oldFont);
    measureInfo->itemHeight = metrics.tmHeight;
}
