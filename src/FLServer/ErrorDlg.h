// The "Error" message dialog (dialog 145 in ServerResources.dll).
//
// Retail: FLServer.exe, class CErrorDlg.

#pragma once

class CErrorDlg : public CDialog
{
public:
    enum { IDD = 145 };

    CErrorDlg(CWnd* parent = nullptr);

protected:
    virtual void DoDataExchange(CDataExchange* dx);

    DECLARE_MESSAGE_MAP()
};
