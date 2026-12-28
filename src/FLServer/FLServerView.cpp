// The server console view, and ServerLogf, the server's log function: it filters by level and
// category and writes to the console view and the log file.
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

// Variables local to this file.
namespace
{
    // Guards the console view pointer, the change of FDUMP and the log buffer.
    HANDLE const s_LogMutex = CreateMutexA(NULL, FALSE, NULL);
} // namespace

// Constants local to this file.
namespace
{
    constexpr size_t LOG_LINE_CHARS = 0x400;
    // Moves the level bits of a log code to the top of an int, so that the shift back extends the
    // sign.
    constexpr int LOG_LEVEL_SIGN_SHIFT = 32 - LOG_LEVEL_BITS;
    // Half an inch (1440 twips to the inch).
    constexpr int PRINT_MARGIN_TWIPS = 720;
} // namespace

// Helpers local to this file.
namespace
{
    // The console view while it exists.
    CFLServerView* s_LogView = NULL;
    // FDUMP before the view replaced it.
    void(__cdecl* s_PrevFdump)(int, const char*, ...) = NULL;
    // One byte more than the formatter fills, for the terminator after an added '\n'.
    char s_LogBuffer[LOG_LINE_CHARS + 1];

    // [FLServer] log_timestamps of decomp_extended.ini.
    bool s_LogTimestamps = true;

    const DecompExtended::Key SERVER_LOG_KEYS[] = {
        DecompExtended::Bool("FLServer", "log_timestamps", &s_LogTimestamps, true,
                           DecompExtended::SIDE_SERVER,
                           "Prefix each line of FLServer's console and of its log file with the "
                           "local date and time. The original writes no time."),
    };

    DecompExtended::Registration s_ServerLogKeysRegistration(SERVER_LOG_KEYS);
    // Next line number of c:\fl-server-errors.log.
    int s_ErrorLogLine = 1;

    const COLORREF COLOR_ERROR = 0x000000ff;     // fatal and error
    const COLORREF COLOR_DEFAULT = 0x0000ff00;
    const COLORREF COLOR_WARNING = 0x0000ffff;
    const COLORREF COLOR_PROMPT = 0x00ffff00;    // lines with '>' at [5]
    const COLORREF COLOR_TEXT = 0x00ffffff;
    const COLORREF COLOR_CONSOLE_BACKGROUND = 0x00000000;

    // Holds s_LogMutex.
    class LogLock
    {
    public:
        // The owner of the mutex can be another thread that sends a message to a window of this
        // thread, so PeekMessage handles such messages meanwhile.
        LogLock()
        {
            while (MsgWaitForMultipleObjects(1, &s_LogMutex, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
            {
                MSG msg;
                PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
            }
        }
        ~LogLock() { ReleaseMutex(s_LogMutex); }
        LogLock(LogLock const&) = delete;
        LogLock& operator=(LogLock const&) = delete;
    };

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

// DACOM output goes to the console until the view is destroyed.
// Retail: 0x0040ded0
CFLServerView::CFLServerView()
{
    m_LineCount = 0;
    LogLock const lock;
    s_LogView = this;
    s_PrevFdump = g_Fdump;
    g_Fdump = (void(__cdecl*)(int, const char*, ...))ServerLogf;
}

// Retail: 0x0040df40
CFLServerView::~CFLServerView()
{
    LogLock const lock;
    g_Fdump = s_PrevFdump;
    s_LogView = NULL;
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

// Deactivates an in-place item of this view. The base OnDestroy releases m_lpRichEditOle without
// clearing it, and GetInPlaceActiveItem then calls through that pointer, so one more reference
// keeps the object alive.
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

// Retail: 0x0040e680
void CFLServerView::OnKeyDown(UINT charValue, UINT repCnt, UINT flags)
{
    CRichEditView::OnKeyDown(charValue, repCnt, flags);
}

// Deletes the oldest lines. ServerLogf corrects the line count.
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

// Level 0 is written whatever its category. Without a console view the line goes to the debugger
// only, not to the log file. The error file gets s_LogBuffer too, so the lock is held to the end.
// Retail: 0x0040e330
int __cdecl ServerLogf(ErrorCode code, const char* format, ...)
{
    LogLock const lock;

    ServerControl& control = g_App->GetServerControl();
    const ServerLogLevel level =
        (ServerLogLevel)(((int)(code.Value << LOG_LEVEL_SIGN_SHIFT)) >> LOG_LEVEL_SIGN_SHIFT);
    if (level > control.LogLevel)
        return 0;
    if (level != LOG_LEVEL_FATAL)
    {
        int category = (int)code.Value >> LOG_LEVEL_BITS;
        if (std::find(control.LogCategories.begin(), control.LogCategories.end(), category) == control.LogCategories.end())
            return 0;
    }

    va_list args;
    va_start(args, format);
    _vsnprintf(s_LogBuffer, LOG_LINE_CHARS, format, args);
    va_end(args);
    s_LogBuffer[sizeof(s_LogBuffer) - 1] = '\0';
    TrimLogSourcePath(s_LogBuffer);
    size_t length = strlen(s_LogBuffer);
    if ((length == 0 || s_LogBuffer[length - 1] != '\n') && length < LOG_LINE_CHARS)
    {
        s_LogBuffer[length] = '\n';
        ++length;
        s_LogBuffer[length] = '\0';
    }
    OutputDebugStringA(s_LogBuffer);

    if (s_LogView == NULL)
        return 0;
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
