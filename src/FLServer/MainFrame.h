// The server's main frame window: status bar with the uptime pane (and the traffic panes with
// [Developer] server_traffic_panes), and the optional bandwidth CSV log.
//
// Retail: FLServer.exe, class CMainFrame. The original has no such switch.

#pragma once

#include <stdio.h>

class CMainFrame : public CFrameWnd
{
protected:
    CMainFrame();
    DECLARE_DYNCREATE(CMainFrame)

public:
    virtual ~CMainFrame();

    // Makes a frame that cannot be resized.
    virtual BOOL LoadFrame(UINT idResource, DWORD defaultStyle = WS_OVERLAPPEDWINDOW | FWS_ADDTOTITLE,
        CWnd* parentWnd = nullptr, CCreateContext* context = nullptr) override;

    // Closes an open log first.
    void OpenBandwidthLog(const char* path);
    void CloseBandwidthLog();

    void OnUpdateTraffic(CCmdUI* cmdUI);
    void OnUpdateConnects(CCmdUI* cmdUI);
    void OnUpdateThroughput(CCmdUI* cmdUI);
    void OnUpdatePacketsOut(CCmdUI* cmdUI);
    void OnUpdatePacketsIn(CCmdUI* cmdUI);

protected:
    afx_msg int OnCreate(LPCREATESTRUCT createStruct);
    afx_msg void OnUpdateUptime(CCmdUI* cmdUI);
    afx_msg void OnTimer(UINT_PTR idEvent);
    afx_msg void OnClose();
    // The end of the Windows session: shutdown, restart or sign-out.
    afx_msg BOOL OnQueryEndSession();
    afx_msg void OnEndSession(BOOL ending);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info);

    DECLARE_MESSAGE_MAP()

private:
    void SizeTrafficPanes();
    int StatusTextWidth(const char* text);
    void SetPaneWidthToText(int pane, const char* text);

    CTime m_StartTime;
    CStatusBar m_StatusBar;
    // Traffic of every client together at the last sample.
    unsigned int m_TotalBytes;         // sent + received
    unsigned int m_BytesReceived;
    unsigned int m_BytesSent;
    unsigned int m_PrevTotalBytes;
    unsigned int m_ThroughputBits;     // bits per second between the last two samples
    unsigned int m_PacketsSent;
    unsigned int m_PacketsReceived;
    unsigned int m_PrevSampleTime;     // timeGetTime
    unsigned int m_SampleTime;         // timeGetTime
    int m_ClientCount;
    FILE* m_BandwidthLog;
    bool m_Closing = false;            // OnClose waits for the threads
};

// Writes a notice to the server's log when server_traffic_panes is on.
void WriteServerTrafficPanesNotice();
