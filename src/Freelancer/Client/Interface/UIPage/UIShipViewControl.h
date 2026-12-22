// CUIShipViewControl: the ship in a page file (UIShipViewControl).
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

#include "Interface/Controls/ShipViewControl.h"

class CUIShipViewControl : public CShipViewControl
{
public:
    CUIShipViewControl();
    ~CUIShipViewControl() override;

    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;

private:
    Vector m_HalfExtent;

private:
    CUIShipViewControl(CUIShipViewControl const&) = delete;
    CUIShipViewControl& operator=(CUIShipViewControl const&) = delete;
};
