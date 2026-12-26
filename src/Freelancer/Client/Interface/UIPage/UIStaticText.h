// CUIStaticText: a line of text in a page file (UIStaticText).
//
// Retail: freelancer.exe, class UIStaticText.

#pragma once

#include "Interface/Controls/TextWin.h"

#include <stddef.h>

class CUIStaticText : public CTextWin
{
public:
    CUIStaticText();
    ~CUIStaticText() override;

    void SetTransform(const Transform* newXform) override;
    // payload is a UIPayloadText*. Always returns true.
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;             // size in the page file, before the page's transform
    float m_LocalHeight;
};
