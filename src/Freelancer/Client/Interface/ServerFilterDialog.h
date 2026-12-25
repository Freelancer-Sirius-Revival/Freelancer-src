// CServerFilterDialog, the box that edits the filter of the server list.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#pragma once

#include "ServerFilter.h"
#include "WinControl.h"

#include <stddef.h>

class CRichTextEditWin;
class CRichTextWin;

// A row of the dialog. Positions are relative to the dialog.
struct ServerFilterRowDesc
{
    float y;
    float z;
    float x;
    float LabelX;
    float DataX;
    bool Editable;   // with an edit box
    unsigned LabelIDs;
    int ToolTipIDs;
};

struct ServerFilterDialogRow
{
    // Creates the controls of the row.
    void Build(CWinControl* dialog, ServerFilterRowDesc const& desc);

    CWinControl* Check = nullptr;
    CRichTextWin* Label = nullptr;
    CRichTextEditWin* Edit = nullptr;  // only for the ping
};

enum ServerFilterRow : int
{
    SERVER_FILTER_PING,
    SERVER_FILTER_KNOWN,
    SERVER_FILTER_VERSION,
    SERVER_FILTER_PASSWORD,
    SERVER_FILTER_LAN,
    SERVER_FILTER_ROW_COUNT,
};


class CServerFilterDialog : public CWinControl  // retail: ServerFilterDialog
{
public:
    CServerFilterDialog();
    ~CServerFilterDialog() override;

    // data is the CServerFilter to edit.
    bool Create(CWin3D* newParent, void* data) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char const* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned control, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

private:
    CWinControl* m_OkButton;
    CWinControl* m_CancelButton;
    CRichTextWin* m_Title;
    ServerFilterDialogRow m_Rows[SERVER_FILTER_ROW_COUNT];
    CServerFilter* m_Target;                 // changes with every click
    CServerFilter m_Backup;                  // the filter before the dialog, for the cancel button

private:
    void ReadControls();
    void WriteControls();
    // Deletes the dialog.
    void Close();

    CServerFilterDialog(CServerFilterDialog const&) = delete;
    CServerFilterDialog& operator=(CServerFilterDialog const&) = delete;
};

// Shows the dialog and runs the game until it closes. Returns false when Windows ends the program
// meanwhile.
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter);
