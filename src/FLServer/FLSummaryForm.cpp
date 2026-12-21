// Implementation of the status summary form: the "LOADING..." marquee, the server name banner,
// the load bar and the ServerStats list.
//
// The class is declared in FLSummaryForm.h.
//
// Retail: FLServer.exe, class FLSummaryForm.

#include "StdAfx.h"

#include "FLSummaryForm.h"
#include "FLServerApp.h"
#include "FLServerDoc.h"
#include "ResourceStrings.h"
#include "RichEditText.h"
#include "ServerControl.h"

#include <stdio.h>
#include <string.h>

// Constants local to this file.
namespace
{
	// The timer periods: the marquee scrolls ten times a second until startup ends, then the
	// form refreshes once a second.
	constexpr UINT MARQUEE_PERIOD_MILLISECONDS = 100;
	constexpr UINT REFRESH_PERIOD_MILLISECONDS = 1000;

	// The load bar shows the average frame time up to two 30 Hz frames; green up to one frame,
	// yellow up to LOAD_SLOW_MILLISECONDS, red above.
	constexpr unsigned int LOAD_GOOD_MILLISECONDS = 33;
	constexpr unsigned int LOAD_SLOW_MILLISECONDS = 49;
	constexpr int LOAD_BAR_MAX_MILLISECONDS = 66;
	constexpr COLORREF LOAD_GOOD_COLOR = RGB(0x3b, 0xbf, 0x1d);   // green
	constexpr COLORREF LOAD_SLOW_COLOR = RGB(0xf5, 0xea, 0x52);   // yellow
	constexpr COLORREF LOAD_OVER_COLOR = RGB(0xbf, 0x1d, 0x1d);   // red

	// The rows of the statistics list, in the order of their label strings from
	// IDS_STATS_PLAYER_COUNT on, and its two columns.
	enum StatRow
	{
		STAT_ROW_PLAYERS = 0,
		STAT_ROW_LOGINS = 1,
		STAT_ROW_LOGOUTS = 2,
		STAT_ROW_FAILED_LOGINS = 3,
		STAT_ROW_ABORTED_MISSIONS = 4,
		STAT_ROW_PLAYER_DEATHS = 5,
		STAT_ROW_COUNT = 6,
	};
	constexpr int LABEL_COLUMN = 0;
	constexpr int VALUE_COLUMN = 1;
	constexpr unsigned int STAT_NOT_SHOWN = 0xffffffff;

	// The form's background: the pattern of ServerResources.dll's bitmap 0x9f, or a solid
	// dark blue.
	constexpr UINT BACKGROUND_BITMAP_ID = 0x9f;
	constexpr COLORREF BACKGROUND_FALLBACK_COLOR = RGB(0x00, 0x0a, 0x64);

	// The title font size in tenths of a point: 48 pt.
	constexpr int TITLE_FONT_SIZE = 480;

	// The banner's background colour (red).
	constexpr COLORREF BANNER_BACKGROUND_COLOR = RGB(0xff, 0, 0);
} // namespace

// Helpers local to this file.
namespace
{
	// The banner's text colour.
	const COLORREF BANNER_TEXT_COLOR = 0xe0c387;

	// Puts text into the banner, then invalidates the banner's rectangle in the form and the
	// banner itself and updates both. ScrollMarquee and Refresh both use it.
	void ShowBannerText(CWnd* form, CRichEditCtrl& banner, const wchar_t* text)
	{
		SetRichEditText(banner.m_hWnd, text);
		RECT rect;
		GetWindowRect(banner.m_hWnd, &rect);
		form->ScreenToClient(&rect);
		InvalidateRect(form->m_hWnd, &rect, TRUE);
		InvalidateRect(banner.m_hWnd, NULL, TRUE);
		UpdateWindow(form->m_hWnd);
		UpdateWindow(banner.m_hWnd);
	}
} // namespace

// IMPLEMENT_DYNCREATE(CFLSummaryForm, CFormView) spelled out, because the runtime class name
// is "FLSummaryForm" (no C).
// Retail: 0x0040e8b0
CObject* PASCAL CFLSummaryForm::CreateObject()
{
	return new CFLSummaryForm;
}

#ifdef _AFXDLL
// Retail: 0x0040e910
CRuntimeClass* PASCAL CFLSummaryForm::_GetBaseClass()
{
	return RUNTIME_CLASS(CFormView);
}

AFX_COMDAT const CRuntimeClass CFLSummaryForm::classCFLSummaryForm = {
	"FLSummaryForm", sizeof(class CFLSummaryForm), 0xFFFF, CFLSummaryForm::CreateObject,
	&CFLSummaryForm::_GetBaseClass, NULL, NULL };

CRuntimeClass* CFLSummaryForm::GetRuntimeClass() const
{
	return _RUNTIME_CLASS(CFLSummaryForm);
}
#endif

BEGIN_MESSAGE_MAP(CFLSummaryForm, CFormView)
	ON_WM_TIMER()
	ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

// m_ShownStats and the two resource handles stay unwritten until OnInitialUpdate. m_Initialized
// starts false so the timer and OnUpdate paths never read an indeterminate bool.
// Retail: 0x0040e930
CFLSummaryForm::CFLSummaryForm()
	: CFormView(IDD)
{
	m_Initialized = false;
}

// The strings, the font and the brush, then the controls, are released by
// their destructors in reverse declaration order.
// Retail: 0x0040ec60
CFLSummaryForm::~CFLSummaryForm()
{
}

// Retail: 0x0040edc0
void CFLSummaryForm::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_BANNER, m_Banner);
	DDX_Control(dx, CONTROL_TITLE, m_Title);
	DDX_Control(dx, CONTROL_STATS_LIST, m_StatsList);
	DDX_Control(dx, CONTROL_LOAD_TEXT, m_LoadText);
	DDX_Control(dx, CONTROL_LOAD_BAR, m_LoadBar);
}

// Once startup finishes, replace the scrolling banner timer with the one-second refresh.
// Retail: 0x0040ee50
void CFLSummaryForm::ScrollMarquee()
{
	if (!m_Initialized || g_App == NULL)
	{
		return;
	}
	if (!g_App->IsStartupPending())
	{
		::KillTimer(m_hWnd, TIMER_MARQUEE);
		::SetTimer(m_hWnd, TIMER_REFRESH, REFRESH_PERIOD_MILLISECONDS, NULL);
		return;
	}
	// Rotate left by one character.
	wchar_t first = m_Marquee.at(0);
	m_Marquee.erase(0, 1);
	m_Marquee.append(1, first);
	ShowBannerText(this, m_Banner, m_Marquee.c_str());
}

// Show the average frame time in milliseconds and redraw only the changed counters.
// Retail: 0x0040f030
void CFLSummaryForm::Refresh()
{
	if (!m_Initialized || g_App == NULL || g_App->IsShuttingDown())
	{
		return;
	}

	const wchar_t* name = g_App->GetServerControl().ServerName.c_str();
	if (m_ShownServerName.compare(0, m_ShownServerName.size(), name, wcslen(name)) != 0)
	{
		m_ShownServerName.assign(name, wcslen(name));
		ShowBannerText(this, m_Banner, m_ShownServerName.c_str());
	}

	CFLServerDoc* document = static_cast<CFLServerDoc*>(m_pDocument);
	if (document == NULL)
	{
		return;
	}

	int load = document->GetAverageLoad();
	char text[0x50];
	if ((int)::SendMessageA(m_LoadBar.m_hWnd, PBM_GETPOS, 0, 0) != load)
	{
		::SendMessageA(m_LoadBar.m_hWnd, PBM_SETPOS, load, 0);
		COLORREF color;
		// Unsigned compares: a negative load takes the red arm.
		if ((unsigned int)load <= LOAD_GOOD_MILLISECONDS)
		{
			color = LOAD_GOOD_COLOR;
		}
		else if ((unsigned int)load <= LOAD_SLOW_MILLISECONDS)
		{
			color = LOAD_SLOW_COLOR;
		}
		else
		{
			color = LOAD_OVER_COLOR;
		}
		::SendMessageA(m_LoadBar.m_hWnd, PBM_SETBARCOLOR, 0, color);
		CString format;
		LoadStringChecked(format, IDS_LOAD_MSEC_FORMAT);
		sprintf(text, (LPCTSTR)format, load);
		m_LoadText.SetWindowText(text);
	}

	ServerStats stats;
	document->GetStats(&stats);
	UpdateStatRow(STAT_ROW_PLAYERS, stats.PlayerCount, m_ShownStats.PlayerCount);
	UpdateStatRow(STAT_ROW_LOGINS, stats.LoginSuccessCount, m_ShownStats.LoginSuccessCount);
	UpdateStatRow(STAT_ROW_LOGOUTS, stats.LogoutCount, m_ShownStats.LogoutCount);
	UpdateStatRow(STAT_ROW_FAILED_LOGINS, stats.LoginFailCount, m_ShownStats.LoginFailCount);
	UpdateStatRow(STAT_ROW_ABORTED_MISSIONS, stats.AbortMissionCount, m_ShownStats.AbortMissionCount);
	UpdateStatRow(STAT_ROW_PLAYER_DEATHS, stats.PlayerDeathCount, m_ShownStats.PlayerDeathCount);
	m_ShownStats = stats;
}

// Writes value into the value column of the list's row when it differs from the shown value.
void CFLSummaryForm::UpdateStatRow(int row, unsigned int value, unsigned int shownValue)
{
	if (value == shownValue)
	{
		return;
	}
	char text[0x50];
	sprintf(text, "%d", value);
	m_StatsList.SetItem(row, VALUE_COLUMN, LVIF_TEXT, text, 0, 0, 0, 0);
}

// Background: a DIB pattern brush of BACKGROUND_BITMAP_ID; a solid brush only when attaching the
// pattern brush fails. Without the bitmap or the pattern brush the brush stays empty.
void CFLSummaryForm::CreateBackgroundBrush()
{
	HRSRC resource = FindResourceA(AfxGetResourceHandle(), MAKEINTRESOURCEA(BACKGROUND_BITMAP_ID), RT_BITMAP);
	if (resource == NULL)
	{
		return;
	}
	m_BackgroundResource = LoadResource(AfxGetResourceHandle(), resource);
	if (m_BackgroundResource == NULL)
	{
		return;
	}
	m_BackgroundBits = static_cast<BITMAPINFO*>(LockResource(m_BackgroundResource));
	if (m_BackgroundBits == NULL)
	{
		return;
	}
	HBRUSH brush = CreateDIBPatternBrushPt(m_BackgroundBits, DIB_RGB_COLORS);
	if (brush == NULL)
	{
		return;
	}
	if (!m_BackgroundBrush.Attach(brush))
	{
		m_BackgroundBrush.Attach(CreateSolidBrush(BACKGROUND_FALLBACK_COLOR));
	}
}

// Build the statistic rows in resource order and mark every counter unseen for the first refresh.
// Retail: 0x0040f3d0
void CFLSummaryForm::OnInitialUpdate()
{
	m_Initialized = false;
	CFormView::OnInitialUpdate();

	CreateBackgroundBrush();

	{
		CClientDC dc(this);
		if (m_TitleFont.CreatePointFont(TITLE_FONT_SIZE, "Agency FB", &dc))
		{
			::SendMessageA(m_Title.m_hWnd, WM_SETFONT, (WPARAM)(HFONT)m_TitleFont, TRUE);
		}
		m_Title.ShowWindow(SW_SHOW);
	}

	::SendMessageA(m_LoadBar.m_hWnd, PBM_SETRANGE, 0, MAKELPARAM(0, LOAD_BAR_MAX_MILLISECONDS));
	::SendMessageA(m_LoadBar.m_hWnd, PBM_SETPOS, 0, 0);

	RECT listRect;
	::GetWindowRect(m_StatsList.m_hWnd, &listRect);
	{
		CString heading;
		LoadStringChecked(heading, IDS_STATS_HEADING_STATISTIC);
		m_StatsList.InsertColumn(LABEL_COLUMN, heading, LVCFMT_LEFT, (listRect.right - listRect.left) / 2 - 4, LABEL_COLUMN);
	}
	{
		CString heading;
		LoadStringChecked(heading, IDS_STATS_HEADING_CURRENT_VALUE);
		m_StatsList.InsertColumn(VALUE_COLUMN, heading, LVCFMT_LEFT, (listRect.right - listRect.left) / 2 - 4, VALUE_COLUMN);
	}
	for (int row = 0; row < STAT_ROW_COUNT; ++row)
	{
		CString label;
		LoadStringChecked(label, IDS_STATS_PLAYER_COUNT + row);
		m_StatsList.InsertItem(LVIF_TEXT, row, label, 0, 0, 0, 0);
	}
	::SendMessageA(m_StatsList.m_hWnd, LVM_SETCOLUMNWIDTH, LABEL_COLUMN, MAKELPARAM(LVSCW_AUTOSIZE, 0));
	::SendMessageA(m_StatsList.m_hWnd, LVM_SETCOLUMNWIDTH, VALUE_COLUMN,
		MAKELPARAM(LVSCW_AUTOSIZE_USEHEADER, 0));
	m_LoadText.SetWindowText("");

	m_ShownStats = {};
	m_ShownStats.PlayerCount = STAT_NOT_SHOWN;
	m_ShownStats.LoginSuccessCount = STAT_NOT_SHOWN;
	m_ShownStats.LogoutCount = STAT_NOT_SHOWN;
	m_ShownStats.LoginFailCount = STAT_NOT_SHOWN;
	m_ShownStats.PlayerDeathCount = STAT_NOT_SHOWN;
	m_ShownStats.AbortMissionCount = STAT_NOT_SHOWN;

	// The default format is a CHARFORMAT2 carrying only the text colour.
	CHARFORMAT2A format;
	memset(&format, 0, sizeof(format));
	format.cbSize = sizeof(format);
	format.dwMask = CFM_COLOR;
	format.crTextColor = BANNER_TEXT_COLOR;
	m_Banner.SetDefaultCharFormat(format);
	::SendMessageA(m_Banner.m_hWnd, EM_SETBKGNDCOLOR, 0, BANNER_BACKGROUND_COLOR);

	wchar_t text[0x100];
	LoadResourceString(AfxGetResourceHandle(), IDS_LOADING_MARQUEE, text, _countof(text));
	m_Marquee.assign(text, wcslen(text));

	::SetTimer(m_hWnd, TIMER_MARQUEE, MARQUEE_PERIOD_MILLISECONDS, NULL);
	m_Initialized = true;
	Refresh();
}

// Retail: 0x0040f950
void CFLSummaryForm::OnTimer(UINT_PTR idEvent)
{
	if (idEvent == TIMER_REFRESH)
	{
		Refresh();
		return;
	}
	if (idEvent == TIMER_MARQUEE)
	{
		ScrollMarquee();
		return;
	}
	Default();
}

// Retail: 0x0040f980
void CFLSummaryForm::OnUpdate(CView* sender, LPARAM hint, CObject* hintObject)
{
	Refresh();
}

// Statics get the banner colour on a transparent background; statics, the
// dialog, edits and message boxes paint with the background brush; everything else keeps the
// base brush.
// Retail: 0x0040f990
HBRUSH CFLSummaryForm::OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor)
{
	HBRUSH result = CWnd::OnCtlColor(dc, wnd, ctlColor);
	if (ctlColor == CTLCOLOR_STATIC)
	{
		dc->SetTextColor(BANNER_TEXT_COLOR);
		dc->SetBkMode(TRANSPARENT);
		return (HBRUSH)m_BackgroundBrush.m_hObject;
	}
	if (ctlColor == CTLCOLOR_DLG || ctlColor == CTLCOLOR_EDIT || ctlColor == CTLCOLOR_MSGBOX)
	{
		return (HBRUSH)m_BackgroundBrush.m_hObject;
	}
	return result;
}
