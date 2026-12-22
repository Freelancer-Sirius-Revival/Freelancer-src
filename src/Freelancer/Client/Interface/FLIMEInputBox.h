// CFLIMEInputBox, which connects a CRichTextEditWin with the Windows input method (IME).
//
// Retail: freelancer.exe, class FLImeInputBox.

#pragma once

#include "IMEUI/IMEUI.h"

class CFontStringChild;
class CRichTextEditWin;

struct CFLIMEInputBox : public IMEInputBox  // retail: FLImeInputBox
{
public:
    explicit CFLIMEInputBox(CRichTextEditWin* owner);
    ~CFLIMEInputBox() override;

    // Uses only the right and bottom edges.
    void Resize(const RECT* rect) override;
    void UpdatedText(const wchar_t* text) override;
    void Draw(void* context) override;
    void DrawString(int x, int y, unsigned color, const wchar_t* text) override;

    CFontStringChild* GetCompositionString() const { return m_CompositionString; }

private:
    CRichTextEditWin* m_Owner;
    CFontStringChild* m_TextString;
    CFontStringChild* m_CompositionString; // the text in composition, for its width

    CFLIMEInputBox(CFLIMEInputBox const&) = delete;
    CFLIMEInputBox& operator=(CFLIMEInputBox const&) = delete;
};
