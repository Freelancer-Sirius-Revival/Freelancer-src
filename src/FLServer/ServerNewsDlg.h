// The "Edit Server News" dialog (dialog 0x98): edits the message of the day.
//
// Retail: FLServer.exe, class CServerNewsDlg.

#pragma once

class CServerNewsDlg : public CDialog
{
public:
    enum { IDD = 0x98 };
    enum Control
    {
        CONTROL_NEWS = 1058,
    };

    explicit CServerNewsDlg(CWnd* parent = nullptr);

private:
    CRichEditCtrl m_NewsEdit;

protected:
    virtual void DoDataExchange(CDataExchange* dx);
    virtual BOOL OnInitDialog();
    virtual void OnOK();

    DECLARE_MESSAGE_MAP()
};

// Passes g_Motd to g_Players under the server lock.
void ApplyServerNews();
