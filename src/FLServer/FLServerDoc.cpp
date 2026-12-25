// The server's document: the load figures (current and averaged) and the ServerStats snapshot
// that the views read.
//
// Retail: FLServer.exe, class CFLServerDoc.

#include "StdAfx.h"

#include "FLServerDoc.h"
#include "FLServerCntrItem.h"
#include "FLServerApp.h"

// Constants local to this file.
namespace
{
    // The load before the first frame is measured: one frame at 30 Hz.
    constexpr int INITIAL_LOAD_MILLISECONDS = 33;
} // namespace

IMPLEMENT_DYNCREATE(CFLServerDoc, CRichEditDoc)

// CRichEditDoc declares no message map entries for these commands.
BEGIN_MESSAGE_MAP(CFLServerDoc, CRichEditDoc)
    ON_UPDATE_COMMAND_UI(ID_OLE_EDIT_LINKS, &CRichEditDoc::OnUpdateEditLinksMenu)
    ON_COMMAND(ID_OLE_EDIT_LINKS, &CRichEditDoc::OnEditLinks)
    ON_UPDATE_COMMAND_UI_RANGE(ID_OLE_VERB_FIRST, ID_OLE_VERB_LAST, &CRichEditDoc::OnUpdateObjectVerbMenu)
END_MESSAGE_MAP()

// Retail: 0x0040d900
CFLServerDoc::CFLServerDoc()
{
    m_Load = INITIAL_LOAD_MILLISECONDS;
    m_Mutex = CreateMutexA(NULL, FALSE, NULL);
    for (int index = 0; index < LOAD_HISTORY_SIZE; ++index)
    {
        m_LoadHistory[index] = INITIAL_LOAD_MILLISECONDS;
    }
    m_AverageLoad = INITIAL_LOAD_MILLISECONDS;
    m_LoadHistoryIndex = 0;
    m_AverageDirty = true;
    m_Stats = {};
}

// Retail: 0x0040d990
CFLServerDoc::~CFLServerDoc()
{
    if (m_Mutex != NULL)
    {
        CloseHandle(m_Mutex);
        m_Mutex = NULL;
    }
}

// Retail: 0x0040d9d0
CRichEditCntrItem* CFLServerDoc::CreateClientItem(REOBJECT* richEditObject) const
{
    return new CFLServerCntrItem(richEditObject, (CFLServerDoc*)this);
}

// The console is saved as plain text.
// Retail: 0x0040da40
void CFLServerDoc::Serialize(CArchive& ar)
{
    m_bRTF = FALSE;
    CRichEditDoc::Serialize(ar);
}

// The console closes without asking to save.
// Retail: 0x0040da70
BOOL CFLServerDoc::SaveModified()
{
    return TRUE;
}

// The title argument is ignored.
// Retail: 0x0040da80
void CFLServerDoc::SetTitle(LPCTSTR title)
{
    if (g_App != NULL)
    {
        title = g_App->GetServerTitle();
    }
    CRichEditDoc::SetTitle(title);
}

// Retail: 0x0040daa0
int CFLServerDoc::GetLoad() const
{
    if (m_Mutex == NULL)
        return m_Load;

    WaitForSingleObject(m_Mutex, INFINITE);
    int result = m_Load;
    ReleaseMutex(m_Mutex);
    return result;
}

// Until the history is full, the mean includes samples of INITIAL_LOAD_MILLISECONDS.
// Retail: 0x0040dae0
int CFLServerDoc::GetAverageLoad()
{
    if (m_Mutex == NULL)
        return m_AverageLoad;

    WaitForSingleObject(m_Mutex, INFINITE);
    if (m_AverageDirty)
    {
        int sum = 0;
        for (int index = 0; index < LOAD_HISTORY_SIZE; ++index)
        {
            sum += m_LoadHistory[index];
        }
        m_AverageLoad = sum / LOAD_HISTORY_SIZE;
        m_AverageDirty = false;
    }
    int result = m_AverageLoad;
    ReleaseMutex(m_Mutex);
    return result;
}

// Retail: 0x0040db50
bool CFLServerDoc::SetLoad(int newLoad)
{
    if (m_Mutex != NULL)
    {
        DWORD wait = WaitForSingleObject(m_Mutex, 0);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
        {
            return false;
        }
        m_Load = newLoad;
        m_LoadHistory[m_LoadHistoryIndex] = newLoad;
        ++m_LoadHistoryIndex;
        if (m_LoadHistoryIndex >= LOAD_HISTORY_SIZE)
        {
            m_LoadHistoryIndex = 0;
        }
        m_AverageDirty = true;
        ReleaseMutex(m_Mutex);
        return true;
    }
    m_Load = newLoad;
    return true;
}

// Retail: 0x0040dbe0
bool CFLServerDoc::SetStats(const ServerStats* newStats)
{
    if (m_Mutex != NULL)
    {
        DWORD wait = WaitForSingleObject(m_Mutex, 0);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
        {
            return false;
        }
        m_Stats = *newStats;
        ReleaseMutex(m_Mutex);
        return true;
    }
    m_Stats = *newStats;
    return true;
}

// Retail: 0x0040dc50
void CFLServerDoc::GetStats(ServerStats* outStats)
{
    if (m_Mutex != NULL)
    {
        WaitForSingleObject(m_Mutex, INFINITE);
        *outStats = m_Stats;
        ReleaseMutex(m_Mutex);
        return;
    }
    *outStats = m_Stats;
}

// Retail: 0x0040dcb0
COleClientItem* CFLServerDoc::GetPrimarySelectedItem(CView*)
{
    return CRichEditDoc::GetPrimarySelectedItem(g_App->GetMainView());
}
