// CUIListBox: the list in a page file (UIListBox).
//
// Retail: freelancer.exe, class UIListBox.

#pragma once

#include "Interface/Controls/UIListBoxBase.h"

class CUIListBox : public CUIListBoxBase
{
public:
    CUIListBox();
    ~CUIListBox() override;

    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;                       // size in the page file, before the page's transform
    float m_LocalHeight;

private:
    CUIListBox(CUIListBox const&) = delete;
    CUIListBox& operator=(CUIListBox const&) = delete;
};
