// The server's document: the console text, the server load figures and the last ServerStats
// snapshot.
//
// Retail: FLServer.exe, class CFLServerDoc.

#pragma once

#include <mutex>

#include "Server/IServerTypes.h"
#include "Common/INIReader.h"

class CFLServerDoc : public CRichEditDoc
{
protected:
    CFLServerDoc();
    DECLARE_DYNCREATE(CFLServerDoc)

public:
    enum { LOAD_HISTORY_SIZE = 64 };

    // Last frame time in milliseconds.
    int GetLoad() const;
    // Mean of the last LOAD_HISTORY_SIZE frame times.
    int GetAverageLoad();
    // SetLoad and SetStats return false without waiting when another thread holds the mutex.
    bool SetLoad(int load);
    bool SetStats(const ServerStats* stats);
    // Waits for the mutex.
    void GetStats(ServerStats* stats);

    virtual CRichEditCntrItem* CreateClientItem(REOBJECT* richEditObject) const;
    virtual void Serialize(CArchive& ar);
    virtual void SetTitle(LPCTSTR title);
    virtual BOOL SaveModified();
    virtual COleClientItem* GetPrimarySelectedItem(CView* view);

    virtual ~CFLServerDoc();

protected:
    DECLARE_MESSAGE_MAP()

    // Held for the fields below.
    mutable std::mutex m_Mutex;
    int m_Load;
    bool m_AverageDirty;
    int m_LoadHistory[LOAD_HISTORY_SIZE];
    int m_LoadHistoryIndex;
    int m_AverageLoad;
    ServerStats m_Stats;
};
