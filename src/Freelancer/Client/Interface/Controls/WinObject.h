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

    void SetPosition(const Vector* newPosition) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;

    // Loads the mesh, then calls Create. materialPath can be null.
    bool LoadMeshAndCreate(CWin3D* parent, const char* meshPath, const char* materialPath);

protected:
    CClientMeshHolder m_MeshHolder;

private:
    CWinObject(const CWinObject&) = delete;
    CWinObject& operator=(const CWinObject&) = delete;
};
