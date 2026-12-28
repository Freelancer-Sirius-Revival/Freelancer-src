// CUITextEdit: the input field in a page file (UITextEdit).
//
// Retail: freelancer.exe, class UITextEdit.

#pragma once

#include "Interface/Controls/RichTextEditWin.h"

class CUITextEdit : public CRichTextEditWin
{
public:
    CUITextEdit();
    ~CUITextEdit() override;

    // data is a UIPayloadText*.
    bool Create(CWin3D* newParent, void* data) override;
};
