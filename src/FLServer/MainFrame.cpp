// Implementation of the server's main frame: creates the status bar, updates its uptime pane
// and, with the [Developer] switch server_traffic_panes, its traffic panes from RemoteClient's
// counters, and writes the optional bandwidth log.
//
// The class is declared in MainFrame.h.
//
// Retail: FLServer.exe, class CMainFrame. The original has no such switch or reader.

#include "StdAfx.h"

#include "MainFrame.h"
#include "FLServerApp.h"
#include "ServerControl.h"

#include "RemoteClient/RemoteClient.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"

#include <mmsystem.h>
#include <sys/timeb.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

// Constants local to this file.
namespace
{
	// The position of "&Debug" in ServerResources.dll's menu 128; OnCreate removes it.
	constexpr UINT DEBUG_MENU_POSITION = 5;
	// The status bar's first pane, which shows the frame's messages.
	constexpr int MESSAGE_PANE = 0;
	// The entries of CStatusBarCtrl::GetBorders that SizeTrafficPanes reads.
	constexpr int BORDER_HORIZONTAL = 0;
	constexpr int BORDER_BETWEEN_PANES = 2;
} // namespace

// Helpers local to this file.
namespace
{
	// The status bar panes: the stretching message pane and the uptime pane (0xe707, string
	// 59143 "Time: 00:00:00" in ServerResources.dll).
	const UINT INDICATOR_UPTIME = 0xe707;
	const UINT STATUS_INDICATORS[] = { ID_SEPARATOR, INDICATOR_UPTIME };

	// The panes of the five traffic update handlers. Their indicator ids are the ids of
	// ServerResources.dll's strings beside the uptime pane's, each the placeholder of one
	// handler's text (MFC sizes a pane by its id's string): 0xe706 "0000000.00 kbi, 0000000.00
	// kbo", 0xe708 "Connects: 00", 0xe709 "0000  bp/s", 0xe70a "PktOut: 00000", 0xe70b "PktIn:
	// 00000". The panes follow the order of the ids.
	const UINT INDICATOR_TRAFFIC = 0xe706;
	const UINT INDICATOR_CONNECTS = 0xe708;
	const UINT INDICATOR_THROUGHPUT = 0xe709;
	const UINT INDICATOR_PACKETS_OUT = 0xe70a;
	const UINT INDICATOR_PACKETS_IN = 0xe70b;
	const UINT TRAFFIC_STATUS_INDICATORS[] = { ID_SEPARATOR, INDICATOR_TRAFFIC, INDICATOR_UPTIME,
		INDICATOR_CONNECTS, INDICATOR_THROUGHPUT, INDICATOR_PACKETS_OUT, INDICATOR_PACKETS_IN };

	// [Developer] server_traffic_panes of freelancer.ini, read by OnCreate.
	bool s_TrafficPanes = false;

	// The freelancer.ini beside the program, the file InitInstance later reads through
	// ServerControl::SetINIPath; the frame is created before that. Read into memory and
	// parsed with INIReader::OpenMemory, as Content.dll reads its [Developer] key.
	bool ReadServerTrafficPanesSwitch()
	{
		char modulePath[MAX_PATH];
		if (GetModuleFileNameA(NULL, modulePath, MAX_PATH) == 0)
		{
			return false;
		}
		char drive[_MAX_DRIVE];
		char dir[_MAX_DIR];
		_splitpath(modulePath, drive, dir, NULL, NULL);
		char iniPath[MAX_PATH];
		_makepath(iniPath, drive, dir, "freelancer.ini", NULL);

		HANDLE file = CreateFileA(iniPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD bytes = GetFileSize(file, NULL);
		char* buffer = (bytes != INVALID_FILE_SIZE && bytes != 0) ? (char*)malloc(bytes) : NULL;
		DWORD bytesRead = 0;
		bool read = buffer != NULL && ReadFile(file, buffer, bytes, &bytesRead, NULL) != FALSE &&
			bytesRead == bytes;
		CloseHandle(file);

		// OpenMemory keeps its own copy of the text.
		INIReader reader;
		bool open = read && reader.OpenMemory(buffer, bytes);
		free(buffer);
		if (!open || !reader.ReadHeader())
		{
			return false;
		}
		bool on = false;
		do
		{
			if (!reader.IsHeader("Developer"))
			{
				continue;
			}
			while (reader.ReadValue())
			{
				if (reader.IsValue("server_traffic_panes"))
				{
					on = reader.GetValueBool(0);
				}
			}
		} while (reader.ReadHeader());
		return on;
	}

	// Every bandwidth CSV row has room for 16 clients. The samples hold every client
	// GetClientStats can report (one per client id): the client count it is tested against can
	// lag behind the clients RemoteClient still reports.
	const int BANDWIDTH_CLIENT_SLOTS = 16;
	const int CLIENT_STATS_CAPACITY = 128;
	ClientStats s_ClientStats[CLIENT_STATS_CAPACITY];
	ClientStats s_PrevClientStats[CLIENT_STATS_CAPACITY];
	bool s_ClientStatsCleared = false;

	// 1/1024 (bytes to KB) and 0.001 (bits to kbit).
	const double BYTES_TO_KB = 1.0 / 1024.0;
	const double BITS_TO_KBIT = 0.001;

	// OnCreate's two timers. 0x111 drives the bandwidth sample in OnTimer; 0x112 is set and
	// killed but OnTimer does not test for it.
	const UINT_PTR BANDWIDTH_SAMPLE_TIMER_ID = 0x111;
	const UINT BANDWIDTH_SAMPLE_MS = 1000;
	const UINT_PTR TIMER112_ID = 0x112;
	const UINT TIMER112_MS = 11000;

	// MFC's CStatusBar draws each pane 6 pixels wider than its width (CX_PANE_BORDER in
	// barstat.cpp).
	const int STATUS_PANE_PADDING = 6;

	// The widest figures the traffic panes show: byte and bit sums up to 2^32 - 1, up to 128
	// clients (the largest player limit of the server's setup dialog), packet sums up to
	// 2^31 - 1 (the handlers print them as signed numbers).
	const unsigned int WIDEST_SUM = 0xffffffff;
	const int WIDEST_CLIENT_COUNT = 128;
	const unsigned int WIDEST_PACKET_COUNT = 0x7fffffff;
	// The widest uptime text OnUpdateUptime writes for an uptime below 1000 days.
	const char WIDEST_UPTIME[] = "000:00:00:00";

	// The status bar width at which every pane has its full width; set by OnCreate when the
	// traffic panes are on, 0 otherwise.
	int s_TrafficPanesBarWidth = 0;

	// The texts of the traffic panes, from the format strings 0xf028..0xf02c.
	// "%.2f kbi, %.2f kbo" (0xf028): kilobytes received and sent.
	CString TrafficText(unsigned int bytesReceived, unsigned int bytesSent)
	{
		CString format;
		LoadStringChecked(format, IDS_BANDWIDTH_FORMAT);
		char text[0x40];
		sprintf(text, (LPCTSTR)format, (double)bytesReceived * BYTES_TO_KB, (double)bytesSent * BYTES_TO_KB);
		return text;
	}

	// "Connects: %02d" (0xf029).
	CString ConnectsText(int clientCount)
	{
		CString format;
		LoadStringChecked(format, IDS_CONNECTS_FORMAT);
		char text[0x40];
		sprintf(text, (LPCTSTR)format, clientCount);
		return text;
	}

	// "%03.2f kbp/s" (0xf02a): kilobits per second.
	CString ThroughputText(unsigned int bits)
	{
		CString format;
		LoadStringChecked(format, IDS_THROUGHPUT_FORMAT);
		char text[0x40];
		sprintf(text, (LPCTSTR)format, (double)bits * BITS_TO_KBIT);
		return text;
	}

	// "PktOut: %05d" (0xf02b).
	CString PacketsOutText(unsigned int packets)
	{
		CString format;
		LoadStringChecked(format, IDS_PACKETS_OUT_FORMAT);
		char text[0x40];
		sprintf(text, (LPCTSTR)format, packets);
		return text;
	}

	// "PktIn: %05d" (0xf02c).
	CString PacketsInText(unsigned int packets)
	{
		CString format;
		LoadStringChecked(format, IDS_PACKETS_IN_FORMAT);
		char text[0x40];
		sprintf(text, (LPCTSTR)format, packets);
		return text;
	}
} // namespace

IMPLEMENT_DYNCREATE(CMainFrame, CFrameWnd)

BEGIN_MESSAGE_MAP(CMainFrame, CFrameWnd)
	ON_WM_CREATE()
	ON_WM_TIMER()
	ON_WM_CLOSE()
	ON_WM_GETMINMAXINFO()
	ON_UPDATE_COMMAND_UI(INDICATOR_UPTIME, &CMainFrame::OnUpdateUptime)
	// The five traffic panes. Only those panes ask for these ids, and they exist only with
	// server_traffic_panes on, so without it the entries are never reached.
	ON_UPDATE_COMMAND_UI(INDICATOR_TRAFFIC, &CMainFrame::OnUpdateTraffic)
	ON_UPDATE_COMMAND_UI(INDICATOR_CONNECTS, &CMainFrame::OnUpdateConnects)
	ON_UPDATE_COMMAND_UI(INDICATOR_THROUGHPUT, &CMainFrame::OnUpdateThroughput)
	ON_UPDATE_COMMAND_UI(INDICATOR_PACKETS_OUT, &CMainFrame::OnUpdatePacketsOut)
	ON_UPDATE_COMMAND_UI(INDICATOR_PACKETS_IN, &CMainFrame::OnUpdatePacketsIn)
END_MESSAGE_MAP()

// Retail: 0x00411f40
CMainFrame::CMainFrame()
{
	m_TotalBytes = 0;
	m_BytesReceived = 0;
	m_BytesSent = 0;
	m_PrevTotalBytes = 0;
	m_ThroughputBits = 0;
	m_PacketsSent = 0;
	m_PacketsReceived = 0;
	m_PrevSampleTime = 0;
	m_SampleTime = 0;
	m_ClientCount = 0;
	// winbase.h #defines GetCurrentTime() as GetTickCount(), so CTime::GetCurrentTime is named
	// CTime::GetTickCount here.
	m_StartTime = CTime::GetTickCount();
	m_BandwidthLog = NULL;
}

// Retail: 0x00412020
CMainFrame::~CMainFrame()
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
}

// Retail: 0x004120b0
BOOL CMainFrame::LoadFrame(UINT idResource, DWORD defaultStyle, CWnd* parentWnd, CCreateContext* context)
{
	defaultStyle &= ~WS_THICKFRAME;
	return CFrameWnd::LoadFrame(idResource, defaultStyle, parentWnd, context);
}

// Retail: 0x004120d0
int CMainFrame::OnCreate(LPCREATESTRUCT createStruct)
{
	if (CFrameWnd::OnCreate(createStruct) == -1)
	{
		return -1;
	}
	if (!m_StatusBar.Create(this, WS_CHILD | WS_VISIBLE | CBRS_BOTTOM, AFX_IDW_STATUS_BAR))
	{
		return -1;
	}
	// With [Developer] server_traffic_panes the five traffic panes as well.
	s_TrafficPanes = ReadServerTrafficPanesSwitch();
	const UINT* indicators = s_TrafficPanes ? TRAFFIC_STATUS_INDICATORS : STATUS_INDICATORS;
	int indicatorCount = s_TrafficPanes ? (int)(sizeof(TRAFFIC_STATUS_INDICATORS) / sizeof(UINT)) : (int)(sizeof(STATUS_INDICATORS) / sizeof(UINT));
	if (!m_StatusBar.SetIndicators(indicators, indicatorCount))
	{
		return -1;
	}
	if (s_TrafficPanes)
	{
		SizeTrafficPanes();
	}
	::SetTimer(m_hWnd, BANDWIDTH_SAMPLE_TIMER_ID, BANDWIDTH_SAMPLE_MS, NULL);
	::SetTimer(m_hWnd, TIMER112_ID, TIMER112_MS, NULL);
	CMenu* menu = CMenu::FromHandle(::GetMenu(m_hWnd));
	if (menu != NULL)
	{
		DeleteMenu(menu->m_hMenu, DEBUG_MENU_POSITION, MF_BYPOSITION);
	}
	return 0;
}

// With the traffic panes on: sizes the message pane and the five traffic panes to the widest text they
// show and keeps the bar width at which every pane has its full width. The uptime pane keeps
// the width of its string "Time: 00:00:00", which is wider than any uptime text below 1000 days.
void CMainFrame::SizeTrafficPanes()
{
	// OnUpdateUptime sets the message pane's width to the uptime text's.
	SetPaneWidthToText(MESSAGE_PANE, WIDEST_UPTIME);
	SetPaneWidthToText(m_StatusBar.CommandToIndex(INDICATOR_TRAFFIC), TrafficText(WIDEST_SUM, WIDEST_SUM));
	SetPaneWidthToText(m_StatusBar.CommandToIndex(INDICATOR_CONNECTS), ConnectsText(WIDEST_CLIENT_COUNT));
	SetPaneWidthToText(m_StatusBar.CommandToIndex(INDICATOR_THROUGHPUT), ThroughputText(WIDEST_SUM));
	SetPaneWidthToText(m_StatusBar.CommandToIndex(INDICATOR_PACKETS_OUT), PacketsOutText(WIDEST_PACKET_COUNT));
	SetPaneWidthToText(m_StatusBar.CommandToIndex(INDICATOR_PACKETS_IN), PacketsInText(WIDEST_PACKET_COUNT));

	// MFC places the panes from the control's horizontal border on: each pane its width plus
	// the padding, then the control's gap between panes.
	int borders[3];   // horizontal border, vertical border, gap between panes
	m_StatusBar.GetStatusBarCtrl().GetBorders(borders);
	int barWidth = borders[BORDER_HORIZONTAL];
	for (int pane = 0; pane < m_StatusBar.GetCount(); ++pane)
	{
		UINT id;
		UINT style;
		int width;
		m_StatusBar.GetPaneInfo(pane, id, style, width);
		barWidth += width + STATUS_PANE_PADDING + borders[BORDER_BETWEEN_PANES];
	}
	s_TrafficPanesBarWidth = barWidth;
}

// The width in pixels of text in the status bar's font.
int CMainFrame::StatusTextWidth(const char* text)
{
	HFONT font = (HFONT)::SendMessageA(m_StatusBar.m_hWnd, WM_GETFONT, 0, 0);
	CClientDC dc(NULL);
	HGDIOBJ oldFont = NULL;
	if (font != NULL)
	{
		oldFont = SelectObject(dc.m_hDC, font);
	}
	SIZE extent;
	GetTextExtentPoint32A(dc.m_hDC, text, (int)strlen(text), &extent);
	if (oldFont != NULL)
	{
		SelectObject(dc.m_hDC, oldFont);
	}
	return extent.cx;
}

void CMainFrame::SetPaneWidthToText(int pane, const char* text)
{
	UINT id;
	UINT style;
	int width;
	m_StatusBar.GetPaneInfo(pane, id, style, width);
	m_StatusBar.SetPaneInfo(pane, id, style, StatusTextWidth(text));
}

// With the traffic panes on, the frame is at least as wide as the status bar needs, in both
// views. Windows applies the minimum to resizing by the user and to SetWindowPos, so the
// summary view's frame, which ResizeParentToFit fits to the form, is widened to it.
void CMainFrame::OnGetMinMaxInfo(MINMAXINFO* info)
{
	CFrameWnd::OnGetMinMaxInfo(info);
	if (s_TrafficPanesBarWidth == 0)
	{
		return;
	}
	// The status bar spans the frame's client area; the frame's present style gives the
	// border around it.
	CRect frame(0, 0, s_TrafficPanesBarWidth, 0);
	CalcWindowRect(&frame, CWnd::adjustOutside);
	if (info->ptMinTrackSize.x < frame.Width())
	{
		info->ptMinTrackSize.x = frame.Width();
	}
}

// The base's answer normalised to 0/1.
// Retail: 0x00412180
BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
	return CFrameWnd::PreCreateWindow(cs) != 0 ? TRUE : FALSE;
}

// Retail: 0x004121a0
void CMainFrame::OnUpdateTraffic(CCmdUI* cmdUI)
{
	cmdUI->SetText(TrafficText(m_BytesReceived, m_BytesSent));
}

// Retail: 0x00412270
void CMainFrame::OnUpdateConnects(CCmdUI* cmdUI)
{
	cmdUI->SetText(ConnectsText(m_ClientCount));
}

// Retail: 0x00412300
void CMainFrame::OnUpdateThroughput(CCmdUI* cmdUI)
{
	cmdUI->SetText(ThroughputText(m_ThroughputBits));
}

// Retail: 0x004123a0
void CMainFrame::OnUpdatePacketsOut(CCmdUI* cmdUI)
{
	cmdUI->SetText(PacketsOutText(m_PacketsSent));
}

// Retail: 0x00412430
void CMainFrame::OnUpdatePacketsIn(CCmdUI* cmdUI)
{
	cmdUI->SetText(PacketsInText(m_PacketsReceived));
}

// The uptime pane: "%D:%H:%M:%S" since the frame was built. The text is measured in the
// status bar's font, and the message pane (not the uptime pane) is widened to that width with
// SBPS_STRETCH added.
// Retail: 0x004124c0
void CMainFrame::OnUpdateUptime(CCmdUI* cmdUI)
{
	CString uptime("00:00:00:00");
	CString text("");
	CTimeSpan span = CTime::GetTickCount() - m_StartTime;   // GetCurrentTime macro, see the ctor
	uptime = span.Format("%D:%H:%M:%S");
	text = text + uptime;

	int textWidth = StatusTextWidth(text);
	UINT id;
	UINT style;
	int width;
	m_StatusBar.GetPaneInfo(MESSAGE_PANE, id, style, width);
	style |= SBPS_STRETCH;
	m_StatusBar.SetPaneInfo(MESSAGE_PANE, id, style, textWidth);
	cmdUI->SetText(text);
	cmdUI->Enable(TRUE);
}

// Timer 0x111 (1 s): samples RemoteClient's per-client counters, sums them,
// appends a CSV row to the bandwidth log and computes the throughput. With no client, or more
// than 16, the sample stops early and the message is not passed on.
// Retail: 0x00412670
void CMainFrame::OnTimer(UINT_PTR idEvent)
{
	if (idEvent == BANDWIDTH_SAMPLE_TIMER_ID)
	{
		if (!s_ClientStatsCleared)
		{
			memset(s_ClientStats, 0, sizeof(s_ClientStats));
			memset(s_PrevClientStats, 0, sizeof(s_PrevClientStats));
			s_ClientStatsCleared = true;
		}
		m_PrevTotalBytes = m_TotalBytes;
		m_PrevSampleTime = m_SampleTime;
		m_SampleTime = timeGetTime();
		m_ClientCount = GetNumClients();
		if (m_ClientCount == 0 || m_ClientCount > BANDWIDTH_CLIENT_SLOTS)
		{
			return;
		}

		if (m_BandwidthLog != NULL)
		{
			// The time field is 32-bit.
			struct __timeb32 now;
			_ftime32(&now);
			fprintf(m_BandwidthLog, "%d.%04d, %d", (int)now.time, (int)now.millitm, m_ClientCount);
		}

		m_TotalBytes = 0;
		m_BytesReceived = 0;
		m_BytesSent = 0;
		m_PacketsReceived = 0;
		m_PacketsSent = 0;
		GetClientStats(s_ClientStats, &m_ClientCount);
		for (int index = 0; index < m_ClientCount; ++index)
		{
			const ClientStats& stats = s_ClientStats[index];
			m_BytesSent += stats.BytesSentGuaranteed;
			m_BytesReceived += stats.BytesReceivedGuaranteed;
			m_TotalBytes += stats.BytesSentGuaranteed;
			m_TotalBytes += stats.BytesReceivedGuaranteed;
			m_PacketsReceived += stats.PacketsReceivedGuaranteed;
			m_PacketsSent += stats.PacketsSentGuaranteed;
		}

		if (m_BandwidthLog != NULL)
		{
			// Every one of the 16 slots, as the change since the previous sample.
			for (int index = 0; index < BANDWIDTH_CLIENT_SLOTS; ++index)
			{
				const ClientStats& stats = s_ClientStats[index];
				const ClientStats& prev = s_PrevClientStats[index];
				fprintf(m_BandwidthLog, ", %d, %d, %d, %d",
					(int)(stats.BytesSentGuaranteed - prev.BytesSentGuaranteed),
					(int)(stats.BytesReceivedGuaranteed - prev.BytesReceivedGuaranteed),
					(int)(stats.PacketsSentGuaranteed - prev.PacketsSentGuaranteed),
					(int)(stats.PacketsReceivedGuaranteed - prev.PacketsReceivedGuaranteed));
			}
			fprintf(m_BandwidthLog, "\n");
			fflush(m_BandwidthLog);
		}

		unsigned int seconds = (m_SampleTime - m_PrevSampleTime) / 1000;
		// Less than a second since the last sample gives a throughput of 0.
		if (seconds == 0)
		{
			seconds = UINT_MAX;
		}
		m_ThroughputBits = ((m_TotalBytes - m_PrevTotalBytes) * 8) / seconds;
		memcpy(s_PrevClientStats, s_ClientStats, sizeof(s_ClientStats));
	}
	Default();
}

// Retail: 0x004128b0
void CMainFrame::OpenBandwidthLog(const char* path)
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
	if (path[0] == '\0')
	{
		return;
	}
	m_BandwidthLog = fopen(path, "wt");
	if (m_BandwidthLog == NULL)
	{
		return;
	}
	fprintf(m_BandwidthLog, "Timestamp,Connection Count");
	for (int client = 1; client <= BANDWIDTH_CLIENT_SLOTS; ++client)
	{
		fprintf(m_BandwidthLog, ", Bytes Xmit %d, Bytes Recv %d, Packets Xmit %d, Packets Recv %d",
			client, client, client, client);
	}
	fprintf(m_BandwidthLog, "\n");
}

// Retail: 0x00412950
void CMainFrame::CloseBandwidthLog()
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
}

// The notice of the [Developer] switch server_traffic_panes. OnCreate reads the switch before
// the console view can keep text (the new document empties the view), so InitInstance calls
// this once the frame and its document are set up.
void WriteServerTrafficPanesNotice()
{
	if (s_TrafficPanes)
	{
		g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: server_traffic_panes is on\n",
			__FILE__, __LINE__);
	}
}

// Wait for startup to finish before stopping the timers and shutting down the server.
// Retail: 0x00412980
void CMainFrame::OnClose()
{
	g_App->WaitForStartupThread();
	::KillTimer(m_hWnd, BANDWIDTH_SAMPLE_TIMER_ID);
	::KillTimer(m_hWnd, TIMER112_ID);
	g_App->BeginShutdown();
	CFrameWnd::OnClose();
}
