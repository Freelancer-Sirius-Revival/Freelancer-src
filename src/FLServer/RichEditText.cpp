// Text of rich-edit controls as UTF-16.
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <richedit.h>

#include "RichEditText.h"
#include "ChatStyledText.h"

// Constants local to this file.
namespace
{
    const UINT UTF16_CODE_PAGE = 1200;
} // namespace

// Retail: 0x00409800
int GetRichEditText(HWND window, const wchar_t* buf, int bufBytes)
{
    GETTEXTEX request;
    request.cb = bufBytes;
    request.flags = GT_DEFAULT;
    request.codepage = UTF16_CODE_PAGE;
    request.lpDefaultChar = NULL;
    request.lpUsedDefChar = NULL;
    return (int)SendMessageA(window, EM_GETTEXTEX, (WPARAM)&request, (LPARAM)buf);
}

// Retail: 0x00409840
void SetRichEditText(HWND window, const wchar_t* text)
{
    SETTEXTEX request;
    request.flags = ST_DEFAULT;
    request.codepage = UTF16_CODE_PAGE;
    SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}

// Retail: 0x00409880
void AppendRichEditText(HWND window, const wchar_t* text)
{
    const LRESULT length = SendMessageA(window, WM_GETTEXTLENGTH, 0, 0);
    SendMessageA(window, EM_SETSEL, (WPARAM)length, (LPARAM)length);
    SETTEXTEX request;
    request.flags = ST_SELECTION;
    request.codepage = UTF16_CODE_PAGE;
    SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}

void AppendChatLogLine(CRichEditCtrl& log, const wchar_t* text)
{
    const int linesBefore = (int)::SendMessageA(log.m_hWnd, EM_GETLINECOUNT, 0, 0);
    AppendRichEditText(log.m_hWnd, text);
    AppendRichEditText(log.m_hWnd, L"\n");
    const int linesAfter = (int)::SendMessageA(log.m_hWnd, EM_GETLINECOUNT, 0, 0);
    if (::GetFocus() != log.m_hWnd)
    {
        log.LineScroll(linesAfter - linesBefore, 0);
    }
}

void InitChatInput(CRichEditCtrl& input)
{
    constexpr int INPUT_LIMIT_CHARS = 0x200;
    ::SendMessageA(input.m_hWnd, EM_SETEVENTMASK, 0, ENM_KEYEVENTS);
    ::SendMessageA(input.m_hWnd, EM_EXLIMITTEXT, 0, INPUT_LIMIT_CHARS);
}

bool TakeChatInput(CRichEditCtrl& input, unsigned short styleID, ChatInputMessage& outMessage)
{
    bool taken = false;
    if (::SendMessageA(input.m_hWnd, WM_GETTEXTLENGTH, 0, 0) != 0)
    {
        wchar_t text[0x400];
        GetRichEditText(input.m_hWnd, text, sizeof(text));
        RenderDisplayList rdl;
        AppendChatStyledText(rdl, styleID, text);
        CBinaryRDLWriter writer;
        taken = writer.WriteBuffer(rdl, outMessage.Data, sizeof(outMessage.Data), outMessage.Size);
    }

    input.SetSel(0, -1);
    ::SendMessageA(input.m_hWnd, WM_CLEAR, 0, 0);
    return taken;
}
