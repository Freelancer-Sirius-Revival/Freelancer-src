// The status summary page (a CFormView on dialog 156 of ServerResources.dll), the alternative to
// the console view.
//
// A banner scrolls "LOADING..." while the server starts, then shows the server name. Below it are
// the average frame load and six ServerStats counters.
//
// Retail: FLServer.exe, class FLSummaryForm.

#pragma once

#include <string>

#include "Server/IServerTypes.h"

class CFLSummaryForm : public CFormView
{
protected:
    DECLARE_DYNCREATE(CFLSummaryForm)

public:
    enum { IDD = 156 };

    enum Control
    {
        CONTROL_STATS_LIST = 0x410,
        CONTROL_LOAD_BAR = 0x425,
        CONTROL_LOAD_TEXT = 0x427,
        CONTROL_TITLE = 0x428,
        CONTROL_BANNER = 0x42b,
    };

    enum TimerID
    {
        TIMER_REFRESH = 0x2001,
        TIMER_MARQUEE = 0x2002,
    };

    CFLSummaryForm();
    virtual ~CFLSummaryForm();

protected:
    virtual void DoDataExchange(CDataExchange* dx) override;
    virtual void OnInitialUpdate() override;
    virtual void OnUpdate(CView* sender, LPARAM hint, CObject* hintObject) override;

    // Shows the server name, the load and the statistics.
    void Refresh();
    // Scrolls the marquee; after start-up changes to the refresh timer.
    void ScrollMarquee();

    afx_msg void OnTimer(UINT_PTR idEvent);
    afx_msg HBRUSH OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor);

    DECLARE_MESSAGE_MAP()

private:
    void UpdateStatRow(int row, unsigned int value, unsigned int shownValue);
    void CreateBackgroundBrush();

    CRichEditCtrl m_Banner;
    CStatic m_Title;
    CListCtrl m_StatsList;
    CStatic m_LoadText;
    CProgressCtrl m_LoadBar;
    ServerStats m_ShownStats;          // values in the list (0xffffffff = none yet)
    bool m_Initialized;
    CBrush m_BackgroundBrush;
    CFont m_TitleFont;
    HGLOBAL m_BackgroundResource;
    BITMAPINFO* m_BackgroundBits;      // packed DIB inside m_BackgroundResource
    std::wstring m_ShownServerName;
    std::wstring m_Marquee;
};
