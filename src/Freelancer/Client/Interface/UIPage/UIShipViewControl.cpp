// CUIShipViewControl: creation and transform of the PAGE_*.page ship preview widget. Declared
// in UIShipViewControl.h.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#include "UIShipViewControl.h"

#include "UIPage.h"
#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

#include "X86Math/X86Math.h"

CUIShipViewControl::CUIShipViewControl()
{
    // m_HalfExtent stays 0 until Create.
    m_HalfExtent = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x0059bff0
CUIShipViewControl::~CUIShipViewControl()
{
}

// Use the page dimensions for the rotating ship preview.
// Retail: 0x0059c010
bool CUIShipViewControl::Create(CWin3D* newParent, void* payload)
{
    // CShipViewControl's Create with no INI reader.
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

// Use the rotated half extent for both the view size and the offset from the page position.
// Retail: 0x0059c100
void CUIShipViewControl::SetTransform(Transform const* newXform)
{
    // The half extent turned by the rotation is the view size; that plus
    // the translation (each sum rounded to float) is the box's corner, the position.
    Vector turned;
    Vector source = m_HalfExtent;
    UIWidgetMathEngine()->TransformMatrix(turned, newXform->rotation, source);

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
