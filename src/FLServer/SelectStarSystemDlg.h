// The "Select A Star System" dialog (dialog 0x96 in ServerResources.dll): lists the star systems
// that have at least one player; OK or a double click opens the CChatSystemDlg of the selected
// system.
//
// Modeless, one static instance (g_SelectStarSystemDlg).
//
// Retail: FLServer.exe, class CSelectStarSystemDlg (the name follows the dialog caption).

#pragma once

#include "FLListBox.h"

class CSelectStarSystemDlg : public CDialog
{
public:
    enum { IDD = 0x96 };

    explicit CSelectStarSystemDlg(CWnd* parent = nullptr);

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();

    afx_msg void OnDblClkSystemList();
    afx_msg void OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo);

    DECLARE_MESSAGE_MAP()

    CFLListBox m_SystemList;   // item data = system id
};

extern CSelectStarSystemDlg g_SelectStarSystemDlg;
