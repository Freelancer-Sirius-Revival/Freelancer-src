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

    void SetTransform(const Transform* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;                       // size in the page file, before the page's transform
    float m_LocalHeight;

private:
    CUIListBox(const CUIListBox&) = delete;
    CUIListBox& operator=(const CUIListBox&) = delete;
};
