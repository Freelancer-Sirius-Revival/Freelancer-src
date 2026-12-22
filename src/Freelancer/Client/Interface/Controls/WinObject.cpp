// CWinObject.
//
// Retail: freelancer.exe, class WinObject.

#include "WinObject.h"

#include "Interface/Win3DEngineSubmit.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"

// Retail: 0x004c9060
CWinObject::CWinObject()
{
    m_MeshHolder.Construct();
    m_MeshHolder.GetInstanceColor().DiffuseAlpha = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.a = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.b = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.g = 1.0f;
    m_MeshHolder.GetInstanceColor().Ambient.r = 1.0f;
    m_MeshHolder.SetAnimOrArchIndex(-1);
    m_TintRGBA = {0, 0, 0, 0};
    m_DrawFlags = (unsigned char)(m_DrawFlags & 0xf8);
}

// Retail: 0x004c9230
CWinObject::~CWinObject()
{
}

// Retail: 0x004c91a0
void CWinObject::SetPosition(Vector const* newPosition)
{
    // The mesh is updated in the next Update.
    Placement.translation = *newPosition;
    m_MeshHolder.SetPosition(newPosition);
}

// Retail: 0x004c9150
void CWinObject::Destroy()
{
    if (m_MeshHolder.HasInstance())
        m_MeshHolder.ReleaseWithAnim();
    HideAndDeactivate();
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->Destroy();
    CWin3D::Unregister(this);
}

// A child can delete itself.
// Retail: 0x004c91d0
void CWinObject::Update()
{
    CWin3D* child = m_ChildHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->GetNextSibling();
        if (child->HasFlag(WIN3D_ACTIVE))
            child->Update();
        else
            child->UpdateInactive();
        child = next;
    }
    DALib::g_Engine->SetInstanceMatrix(m_MeshHolder.EngineInstance, &Placement);
}

// Retail: 0x0059f1c0
bool CWinObject::LoadMeshAndCreate(CWin3D* parent, char const* meshPath,
                                  char const* materialPath)
{
    if (!m_MeshHolder.LoadFromPath(meshPath, materialPath, false))
        return false;
    return Create(parent, nullptr);
}

// Retail: 0x0059f120
void CWinObject::Draw()
{
    if (!HasFlag(WIN3D_VISIBLE))
        return;
    DrawChildren();

    DALib::g_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    m_MeshHolder.SubmitWin3DEngineInstance(Win3DGetCamera(), false, 1.0f, 0);
}
