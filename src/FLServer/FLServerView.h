// The server console view (a CRichEditView), the target of ServerLogf while it exists.
//
// Retail: FLServer.exe, class CFLServerView.

#pragma once

#include "RemoteClient/RemoteClient.h"

class CFLServerDoc;

class CFLServerView : public CRichEditView
{
protected:
    CFLServerView();
    DECLARE_DYNCREATE(CFLServerView)

public:
    CFLServerDoc* GetDocument() const { return (CFLServerDoc*)m_pDocument; }

    virtual void OnInitialUpdate();
    virtual BOOL OnPreparePrinting(CPrintInfo* info);

    virtual ~CFLServerView();

    // Deletes the oldest ConsoleTrimLines lines.
    bool TrimLines();

    unsigned int GetLineCount() const { return m_LineCount; }
    void CountLine() { ++m_LineCount; }
    void SubtractLineCount(unsigned int lines) { m_LineCount -= lines; }

private:
    unsigned int m_LineCount;   // lines in the console

protected:
    afx_msg void OnDestroy();
    afx_msg void OnKeyDown(UINT charValue, UINT repCnt, UINT flags);

    DECLARE_MESSAGE_MAP()
};

// Any thread. Also DACOM's FDUMP while the view exists and RemoteClient's log function. Exported
// by FLServer.def under its decorated name, so the signature is fixed.
int __cdecl ServerLogf(ErrorCode code, const char* format, ...);
