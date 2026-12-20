// Implementation of the server console view, and ServerLogf, the server's log function: it
// filters by log level and category, and writes colour-coded lines to the console view and the
// log file.
//
// The class is declared in FLServerView.h.
//
// Retail: FLServer.exe, class CFLServerView.

#include "StdAfx.h"

#include "FLServerView.h"
#include "FLServerDoc.h"
#include "FLServerApp.h"

#include "Common/DecompExtended.h"

#include "DACOM/DACOM.h"
#include "DACOM/LogSource.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

// Guards the console view pointer, the FDUMP swap and the log buffer.
HANDLE g_LogMutex = CreateMutexA(NULL, FALSE, NULL);

// Constants local to this file.
namespace
{
    // The bytes the formatter writes to s_LogBuffer.
    constexpr size_t LOG_LINE_CHARS = 0x400;
    // Moves the level bits of a log code to the top of an int, so the shift back extends the sign.
    constexpr int LOG_LEVEL_SIGN_SHIFT = 32 - LOG_LEVEL_BITS;
    // The print margins on every side: half an inch (1440 twips to the inch).
    constexpr int PRINT_MARGIN_TWIPS = 720;
} // namespace

// Helpers local to this file.
namespace
{
    // The view ServerLogf writes to (set by the view ctor, cleared by its dtor).
    CFLServerView* s_LogView = NULL;
    // DACOM's FDUMP before the view replaced it.
    void(__cdecl* s_PrevFdump)(int, const char*, ...) = NULL;
    // The formatted line. The '\n' append can store its terminator one byte past the
    // LOG_LINE_CHARS the formatter fills; the extra byte keeps that store inside the array.
    char s_LogBuffer[LOG_LINE_CHARS + 1];

    // Each line of the console view and of the log file starts with the local date and time
    // ([FLServer] log_timestamps of decomp_extended.ini).
    bool s_LogTimestamps = true;

    const DecompExtended::Key SERVER_LOG_KEYS[] = {
        DecompExtended::Bool("FLServer", "log_timestamps", &s_LogTimestamps, true,
                           DecompExtended::SIDE_SERVER,
                           "Prefix each line of FLServer's console and of its log file with the "
                           "local date and time."),
    };

    DecompExtended::Registration s_ServerLogKeysRegistration(SERVER_LOG_KEYS);
    // Running line number of c:\fl-server-errors.log (starts at 1).
    int s_ErrorLogLine = 1;

    // Text colours (COLORREF 0x00bbggrr).
    const COLORREF COLOR_ERROR = 0x000000ff;     // LOG_LEVEL_FATAL and LOG_LEVEL_ERROR
    const COLORREF COLOR_DEFAULT = 0x0000ff00;
    const COLORREF COLOR_WARNING = 0x0000ffff;   // LOG_LEVEL_WARNING
    const COLORREF COLOR_PROMPT = 0x00ffff00;    // lines with '>' at [5]
    const COLORREF COLOR_TEXT = 0x00ffffff;      // OnInitialUpdate
    const COLORREF COLOR_CONSOLE_BACKGROUND = 0x00000000;

    // The CHARFORMAT every call site builds on the stack: zeroed, cbSize = sizeof(CHARFORMATA)
    // (0x3c), dwMask = CFM_COLOR, crTextColor = color.
    void SetViewTextColor(CRichEditView* view, COLORREF color)
    {
    	CHARFORMAT2 format;
    	memset(&format, 0, sizeof(format));
    	format.cbSize = sizeof(CHARFORMATA);
    	format.dwMask = CFM_COLOR;
    	format.crTextColor = color;
    	view->SetCharFormat(format);
    }
} // namespace

IMPLEMENT_DYNCREATE(CFLServerView, CRichEditView)

BEGIN_MESSAGE_MAP(CFLServerView, CRichEditView)
	ON_WM_DESTROY()
	ON_WM_KEYDOWN()
	ON_COMMAND(ID_FILE_PRINT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_DIRECT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_PREVIEW, &CRichEditView::OnFilePrintPreview)
END_MESSAGE_MAP()

// Redirect DACOM output to the console until the view is destroyed.
// Retail: 0x0040ded0
CFLServerView::CFLServerView()
{
	m_LineCount = 0;
	WaitForSingleObject(g_LogMutex, INFINITE);
	s_LogView = this;
	s_PrevFdump = g_Fdump;
	g_Fdump = (void(__cdecl*)(int, const char*, ...))ServerLogf;
	ReleaseMutex(g_LogMutex);
}

// Retail: 0x0040df40
CFLServerView::~CFLServerView()
{
	WaitForSingleObject(g_LogMutex, INFINITE);
	g_Fdump = s_PrevFdump;
	s_LogView = NULL;
	ReleaseMutex(g_LogMutex);
}

// Retail: 0x0040e050
void CFLServerView::OnInitialUpdate()
{
	CRichEditView::OnInitialUpdate();
	SetViewTextColor(this, COLOR_TEXT);
	::SendMessageA(m_hWnd, EM_SETREADONLY, TRUE, 0);
	::SendMessageA(m_hWnd, EM_SETBKGNDCOLOR, 0, COLOR_CONSOLE_BACKGROUND);
	m_rectMargin.SetRect(PRINT_MARGIN_TWIPS, PRINT_MARGIN_TWIPS, PRINT_MARGIN_TWIPS, PRINT_MARGIN_TWIPS);
	if (g_App != NULL)
	{
		CString title;
		LoadStringChecked(title, IDS_FREELANCER_SERVER);
		g_App->GetMainWnd()->SetWindowText(title);
	}
}

// Retail: 0x0040e160
BOOL CFLServerView::OnPreparePrinting(CPrintInfo* info)
{
	return DoPreparePrinting(info);
}

// Deactivates an in-place item that belongs to this view. The base
// OnDestroy runs first; it Release()s m_lpRichEditOle without clearing it, and
// GetInPlaceActiveItem then calls IRichEditOle::GetObject through that pointer. The 2003
// riched20 still held the object; the MFC 14 / msftedit control frees it on that Release, so
// here one extra reference keeps it alive across the query (deviations.md: "FLServer:
// IRichEditOle reference across OnDestroy").
// Retail: 0x0040e170
void CFLServerView::OnDestroy()
{
	IRichEditOle* const richEditOle = m_lpRichEditOle;
	if (richEditOle != NULL)
	{
		richEditOle->AddRef();
	}
	CRichEditView::OnDestroy();
	COleClientItem* activeItem = GetDocument()->GetInPlaceActiveItem(this);
	if (activeItem != NULL && activeItem->GetActiveView() == this)
	{
		activeItem->Deactivate();
	}
	if (richEditOle != NULL)
	{
		richEditOle->Release();
	}
}

// The map entry gives the view CRichEditView's Shift+F10 context menu, which the base's own
// message map does not route.
// Retail: 0x0040e680
void CFLServerView::OnKeyDown(UINT charValue, UINT repCnt, UINT flags)
{
	CRichEditView::OnKeyDown(charValue, repCnt, flags);
}

// Temporarily allow edits to clear the oldest lines. ServerLogf adjusts the count.
// Retail: 0x0040e280
bool CFLServerView::TrimLines()
{
	CRichEditCtrl& ctrl = GetRichEditCtrl();
	int chars = 0;
	for (unsigned int line = 0; line < g_App->GetServerControl().ConsoleTrimLines; ++line)
	{
		chars += ctrl.LineLength(chars + 1) + 1;
	}
	if (chars <= 0)
		return true;

	ctrl.SetSel(0, chars);
	::SendMessageA(m_hWnd, EM_SETREADONLY, FALSE, 0);
	::SendMessageA(m_hWnd, WM_CLEAR, 0, 0);
	::SendMessageA(m_hWnd, EM_SETREADONLY, TRUE, 0);
	ctrl.SetSel(-1, -1);
	int lines = (int)::SendMessageA(m_hWnd, EM_GETLINECOUNT, 0, 0);
	ctrl.LineScroll(lines, 0);
	return true;
}

// Level zero bypasses the category filter. Without a console view, accepted lines reach the
// debugger alone, even when the log file is open.
// Retail: 0x0040e330
int __cdecl ServerLogf(ErrorCode code, const char* format, ...)
{
	WaitForSingleObject(g_LogMutex, INFINITE);

	ServerControl& control = g_App->GetServerControl();
	const ServerLogLevel level =
		(ServerLogLevel)(((int)(code.Value << LOG_LEVEL_SIGN_SHIFT)) >> LOG_LEVEL_SIGN_SHIFT);
	if (level > control.LogLevel)
	{
		ReleaseMutex(g_LogMutex);
		return 0;
	}
	if (level != LOG_LEVEL_FATAL)
	{
		int category = (int)code.Value >> LOG_LEVEL_BITS;
		if (std::find(control.LogCategories.begin(), control.LogCategories.end(), category) == control.LogCategories.end())
		{
			ReleaseMutex(g_LogMutex);
			return 0;
		}
	}

	va_list args;
	va_start(args, format);
	_vsnprintf(s_LogBuffer, LOG_LINE_CHARS, format, args);
	va_end(args);
	s_LogBuffer[sizeof(s_LogBuffer) - 1] = '\0';
	TrimLogSourcePath(s_LogBuffer);
	size_t length = strlen(s_LogBuffer);
	// An empty line gets the '\n' too.
	if ((length == 0 || s_LogBuffer[length - 1] != '\n') && length < LOG_LINE_CHARS)
	{
		s_LogBuffer[length] = '\n';
		++length;
		s_LogBuffer[length] = '\0';
	}
	OutputDebugStringA(s_LogBuffer);

	if (s_LogView == NULL)
	{
		ReleaseMutex(g_LogMutex);
		return 0;
	}
	SetViewTextColor(s_LogView, COLOR_DEFAULT);
	if (level == LOG_LEVEL_WARNING)
	{
		SetViewTextColor(s_LogView, COLOR_WARNING);
	}
	if (level == LOG_LEVEL_ERROR || level == LOG_LEVEL_FATAL)
	{
		SetViewTextColor(s_LogView, COLOR_ERROR);
	}
	if (s_LogBuffer[5] == '>')
	{
		SetViewTextColor(s_LogView, COLOR_PROMPT);
	}
	char timestamp[32] = "";
	if (s_LogTimestamps)
	{
		SYSTEMTIME now;
		GetLocalTime(&now);
		_snprintf(timestamp, sizeof(timestamp), "[%04u-%02u-%02u %02u:%02u:%02u] ", now.wYear, now.wMonth,
			now.wDay, now.wHour, now.wMinute, now.wSecond);
		timestamp[sizeof(timestamp) - 1] = '\0';
	}
	s_LogView->GetRichEditCtrl().SetSel(-1, -1);
	if (timestamp[0] != '\0')
	{
		SendMessageA(s_LogView->m_hWnd, EM_REPLACESEL, 0, (LPARAM)timestamp);
	}
	SendMessageA(s_LogView->m_hWnd, EM_REPLACESEL, 0, (LPARAM)s_LogBuffer);

	s_LogView->CountLine();
	if (s_LogView->GetLineCount() > control.MaxConsoleLines && s_LogView->TrimLines())
	{
		s_LogView->SubtractLineCount(control.ConsoleTrimLines);
	}
	if (control.LogOpen)
	{
		if (timestamp[0] != '\0')
		{
			control.WriteLog(timestamp, (int)strlen(timestamp));
		}
		control.WriteLog(s_LogBuffer, (int)length);
	}
	ReleaseMutex(g_LogMutex);

	if (level != LOG_LEVEL_FATAL && level != LOG_LEVEL_ERROR)
		return 0;

	FILE* file = fopen("c:\\fl-server-errors.log", "a+");
	if (file == NULL)
		return 0;

	if (s_ErrorLogLine == 1)
	{
		unsigned int versionHigh = g_ServerVersion >> 16;
		fprintf(file, "****** New Log (Version %d.%d Build %d) ******\n",
			(versionHigh >> 8) & 0xff, versionHigh & 0xff, g_ServerVersion & 0xffff);
	}
	fprintf(file, "%6x: %s\n", s_ErrorLogLine++, s_LogBuffer);
	fclose(file);
	return 0;
}
