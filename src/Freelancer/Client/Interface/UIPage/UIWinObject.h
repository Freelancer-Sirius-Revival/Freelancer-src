// CUIWinObject: the mesh in a page file (UIWinObject).
//
// Retail: freelancer.exe, class UIWinObject.

#pragma once

#include "Interface/Controls/WinObject.h"

#include <stddef.h>

class CUIWinObject : public CWinObject
{
public:
    CUIWinObject();
    ~CUIWinObject() override;

    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    // payload is a UIPayloadWinObject*. False when it is null or the mesh cannot be loaded.
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_Width;
    float m_Height;
    float m_Depth;                           // z of the mesh
    float m_Origin[3];                       // upper left corner in the page, for the frame of Draw
    float m_Corner[3];                       // lower right corner
};
