// Text of rich-edit controls as UTF-16 (code page 1200).
//
// Retail: FLServer.exe.

#pragma once

// bufBytes is in bytes and includes the terminator.
int GetRichEditText(HWND window, const wchar_t* buf, int bufBytes);

void SetRichEditText(HWND window, const wchar_t* text);

void AppendRichEditText(HWND window, const wchar_t* text);

// A line of chat in the binary form for IServerImpl::SubmitChat.
struct ChatInputMessage
{
    char Data[0x800];
    unsigned int Size;
};

// The input box of a chat dialog: keys go to the dialog, and the text has a limit.
void InitChatInput(CRichEditCtrl& input);

// Takes the text out of the input box. false when it was empty or cannot be converted.
bool TakeChatInput(CRichEditCtrl& input, unsigned short styleID, ChatInputMessage& outMessage);

// Adds the text and a line break. The log scrolls to them only when it does not have the focus.
void AppendChatLogLine(CRichEditCtrl& log, const wchar_t* text);
