// Text of rich-edit controls as UTF-16 (code page 1200).
//
// Retail: FLServer.exe.

#pragma once

// bufBytes is in bytes and includes the terminator.
int GetRichEditText(HWND window, wchar_t* buf, int bufBytes);

void SetRichEditText(HWND window, const wchar_t* text);

void AppendRichEditText(HWND window, const wchar_t* text);

// Adds the text and a line break. The log scrolls to them only when it does not have the focus.
void AppendChatLogLine(CRichEditCtrl& log, const wchar_t* text);
