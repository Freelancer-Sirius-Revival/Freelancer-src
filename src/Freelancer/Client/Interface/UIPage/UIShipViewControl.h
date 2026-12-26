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

    void SetTransform(const Transform* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;

private:
    Vector m_HalfExtent;

private:
    CUIShipViewControl(const CUIShipViewControl&) = delete;
    CUIShipViewControl& operator=(const CUIShipViewControl&) = delete;
};
