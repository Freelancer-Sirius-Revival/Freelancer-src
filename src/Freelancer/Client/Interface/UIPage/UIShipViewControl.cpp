// CUIShipViewControl.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#include "UIShipViewControl.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

#include "X86Math/X86Math.h"

CUIShipViewControl::CUIShipViewControl()
{
    m_HalfExtent = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0059bff0
CUIShipViewControl::~CUIShipViewControl()
{
}

// payload is a UIPayloadBounds*.
// Retail: 0x0059c010
bool CUIShipViewControl::Create(CWin3D* newParent, void* payload)
{
    bool const created = CShipViewControl::Create(newParent, nullptr);
    if (!created)
        return created;

    if (payload != nullptr)
    {
        UIPayloadBounds const* const bounds = static_cast<UIPayloadBounds const*>(payload);
        m_HalfExtent.z = 0.0f;
        m_HalfExtent.x = bounds->Right * 0.5f;
        m_HalfExtent.y = bounds->Bottom * -0.5f;
    }

    Vector vector = {0.0f, 0.0f, 30.0f};
    SetRotSpeed(&vector);
    vector = {0.0f, 270.0f, 0.0f};
    SetObjectYpr(&vector);
    vector = {0.0f, 0.0f, 0.0f};
    SetAttachPosition(&vector);
    return created;
}

// The position is the centre of the ship, half the size away from the corner in the page file.
// Retail: 0x0059c100
void CUIShipViewControl::SetTransform(Transform const* newXform)
{
    Vector source = m_HalfExtent;
    Vector const turned = RotateVector(newXform->rotation, source);

    Vector corner;
    corner.x = turned.x + newXform->translation.x;
    corner.y = turned.y + newXform->translation.y;
    corner.z = turned.z + newXform->translation.z;
    float const viewExtent[3] = {turned.x, turned.y, turned.z};

    SetOrientation(&newXform->rotation);
    SetPosition(&corner);
    SetViewSize(viewExtent);
}

CWinfactory<CUIShipViewControl> g_UIShipViewControlFactory("UIShipViewControl");
