// [Core]: the gauges under the crosshair.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#pragma once

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "HUDTarget.h"
#include "Interface/WinControl.h"


class CEqObj;
class INIReader;

class CNNTextControl;

// Shield hit points above the point where the shield goes offline, and their maximum, for all
// shields of object. outAnyActive may be null. It is only set to true, never to false.
void HUDSampleShieldHitPoints(CEqObj const* object, float* outMax, float* outCur, bool* outAnyActive);

// Set by the constructor of CHUDTarget. Null when there is no panel.
extern CHUDTarget* g_HUDTargetPanel;

class CShip;

class CHUD_Core : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    explicit CHUD_Core(INIReader& reader);
    ~CHUD_Core() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;

    // USER_MINIMIZE_HUD opens or closes the status panel and the target panel.
    bool OnEvent(unsigned msgID) override;

    // Up to 16 chips. designY is a line of a 768-line display.
    void DrawBars(float designY, unsigned long color, float ratio);
    void UpdateSpeedText(int speed);
    void UpdateThrustText(CShip const* ship);

private:
    CWinControl* m_HealthBar;
    CWinControl* m_ShieldBar;
    CWinControl* m_PowerBar;
    CNNTextControl* m_VelocityText;
    CNNTextControl* m_ThrustText;
    int m_LastVelocity;          // -999: none shown yet
    int m_LastThrust;            // in percent, -1: none shown yet
    CWinControl* m_NumberBoxes;

private:
    CHUD_Core(CHUD_Core const&) = delete;
    CHUD_Core& operator=(CHUD_Core const&) = delete;
};
