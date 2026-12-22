// CUITextEdit: the PAGE_*.page edit field, a CRichTextEditWin.
//
// Retail: freelancer.exe, class UITextEdit.

#pragma once

#include "Interface/Controls/RichDisplay.h"

class CUITextEdit : public CRichTextEditWin
{
public:
    CUITextEdit();
    ~CUITextEdit() override;

    // data is a UIPayloadText*.
    bool Create(CWin3D* newParent, void* data) override;
};
