// [CruiseProgress]: the text under the crosshair while the cruise engine charges: "<charging> -
// NN%", or "<disrupted> - N" with the seconds until the charging starts.
//
// Retail: freelancer.exe, class HUD_CruiseProgress.

#pragma once

#include "HUD.h"
#include "Interface/WinControl.h"

class INIReader;
class CNNTextControl;

class CHUD_CruiseProgress : public CHUDItem, public CWinControl
{
public:
    explicit CHUD_CruiseProgress(INIReader& reader);
    ~CHUD_CruiseProgress() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;

private:
    CNNTextControl* m_CruiseProgressText;
    enum { CAPTION_CAPACITY = 48 };
    wchar_t m_ChargingCaption[CAPTION_CAPACITY];   // with the percentage
    wchar_t m_CountdownCaption[CAPTION_CAPACITY];  // with the seconds
    // The percentage was shown in the last frame.
    bool m_Charging;

private:
    CHUD_CruiseProgress(CHUD_CruiseProgress const&) = delete;
    CHUD_CruiseProgress& operator=(CHUD_CruiseProgress const&) = delete;
};
