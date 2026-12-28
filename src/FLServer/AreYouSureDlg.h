// The "Are you sure?" confirmation dialog (dialog 142 in ServerResources.dll).
//
// Retail: FLServer.exe, class CAreYouSureDlg.

#pragma once

class CAreYouSureDlg : public CDialog
{
public:
    enum { IDD = 142 };

    CAreYouSureDlg(CWnd* parent = nullptr);

protected:
    virtual void DoDataExchange(CDataExchange* dx);

    DECLARE_MESSAGE_MAP()
};
