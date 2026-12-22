// CWinObject, a window that shows one mesh: the base of CHUD_Button and CUIWinObject.
//
// Retail: freelancer.exe, class WinObject.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Common/Graphics/MeshHolder.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CWinObject : public CWin3D  // retail: WinObject
{
public:
    CWinObject();
    ~CWinObject() override;

    void SetPosition(Vector const* newPosition) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;

    // Loads the mesh, then calls Create. materialPath can be null.
    bool LoadMeshAndCreate(CWin3D* parent, char const* meshPath, char const* materialPath);

protected:
    CClientMeshHolder m_MeshHolder;
    unsigned char m_DrawFlags;
    ColorRGBA8 m_TintRGBA;

private:
    CWinObject(CWinObject const&) = delete;
    CWinObject& operator=(CWinObject const&) = delete;
};
