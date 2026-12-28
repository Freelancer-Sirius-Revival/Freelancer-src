// CUIWinObject.
//
// Retail: freelancer.exe, class UIWinObject.

#include "UIWinObject.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

#include "X86Math/X86Math.h"

CUIWinObject::CUIWinObject()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_Depth(0.0f)
    , m_Origin{0.0f, 0.0f, 0.0f}
    , m_Corner{0.0f, 0.0f, 0.0f}
{
}

// Retail: 0x0059cf70
CUIWinObject::~CUIWinObject()
{
}

// Retail: 0x0059ab10
void CUIWinObject::SetPosition(Vector const* newPosition)
{
    CWinObject::SetPosition(newPosition);
    m_MeshHolder.Update();
}

// The mesh is at the depth m_Depth, moved along the line of sight so that it covers the centre of
// the widget.
// Retail: 0x0059a900
void CUIWinObject::SetTransform(Transform const* newXform)
{
    Transform const& block = *newXform;
    Vector const translation = block.translation;

    Vector const halfExtent = {m_Width * 0.5f, m_Height * -0.5f, 0.0f};
    Vector const center = RotateVector(block.rotation, halfExtent) + translation;

    Vector position = center * (m_Depth / translation.z);
    position.z = m_Depth;

    Vector const cornerIn = {m_Width, -m_Height, 0.0f};
    m_Origin = translation;
    m_Corner = TransformPoint(block, cornerIn);

    Matrix identity;
    MatrixSetIdentity(identity);
    SetOrientation(&identity);
    SetPosition(&position);
}

// Retail: 0x0059a760
bool CUIWinObject::Create(CWin3D* newParent, void* payload)
{
    if (payload == nullptr)
        return false;

    UIPayloadWinObject const* objPayload = static_cast<UIPayloadWinObject const*>(payload);
    m_Width = objPayload->Right;
    m_Height = objPayload->Bottom;
    m_Depth = objPayload->Depth;

    char const* meshPath = objPayload->MeshPath;

    if (!m_MeshHolder.LoadFromPath(meshPath, nullptr, false))
        return false;

    CWin3D::Create(newParent, nullptr);
    return true;
}

// Retail: 0x0059ab50
void CUIWinObject::Draw()
{
    if (g_UIPageLayoutFrames)
    {
        Transform model;
        MatrixSetIdentity(model.rotation);
        model.translation = {0.0f, 0.0f, m_Origin.z};
        UIPageDrawLayoutFrame(&model, m_Origin.x, m_Origin.y, m_Corner.x, m_Corner.y);
    }
    CWinObject::Draw();
}

namespace
{
    CWinfactory<CUIWinObject> s_UIWinObjectFactory("UIWinObject");
} // namespace
