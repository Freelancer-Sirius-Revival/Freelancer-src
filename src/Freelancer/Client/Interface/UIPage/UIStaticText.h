// CUIStaticText: the PAGE_*.page caption widget, a CTextWin.
//
// Retail: freelancer.exe, class UIStaticText.

#pragma once

#include "Interface/Controls/TextWin.h"

#include <stddef.h>

// Draw frames the layout while g_UIPageLayoutFrames is set (never in the shipped game).
class CUIStaticText : public CTextWin
{
public:
    CUIStaticText();
    ~CUIStaticText() override;

    void SetTransform(Transform const* newXform) override;
    // payload is a UIPayloadText*. Always returns true.
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;             // the payload's Right
    float m_LocalHeight;              // the payload's Bottom
};
