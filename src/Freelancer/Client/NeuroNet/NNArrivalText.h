// The arrival caption: the name of the base or system, typed out when the player arrives. Only one
// exists at a time.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/Controls/UIPulse.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <vector>

#include <string>

class CNNTextControl;

// Two names in the format string formatIDs.
std::wstring FormatTwoNames(unsigned formatIDs, unsigned firstIDs, unsigned secondIDs);

class CNNArrivalText : public CWinControl
{
public:
    CNNArrivalText();
    ~CNNArrivalText() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;

    // Only at a base. The caption ends arrivalTime seconds from now.
    void ShowBaseArrival(float arrivalTime);
    // The caption waits until the letterbox is gone.
    void ShowSystemArrival(bool resetDelay);
    void ShowNamedArrival(unsigned nameIDs);
    void ShowZoneArrival(const std::vector<int>& nameIDs, const ColorRGBA8& colour);
    bool IsCaptionVisible() const;

    CNNTextControl* GetCaption() const { return m_Caption; }
    // Before every text: the colour can still be that of a zone.
    void StartCaption(bool waitForLetterbox, const ColorRGBA8& colour = NN_PALETTE_PALE_GREEN);

private:
    CNNTextControl* m_Caption = nullptr;
    // In seconds, after the text is complete.
    float m_HoldTime = 0.0f;
public:
    // In seconds, until the caption is shown.
    float Delay = 0.0f;
private:
    bool m_WaitForLetterbox = false;

    // Deletes this object.
public:
    void DestroySelf();

private:
    CNNArrivalText(const CNNArrivalText&) = delete;
    CNNArrivalText& operator=(const CNNArrivalText&) = delete;
};

// The Show functions create the window when needed.
void NNArrivalTextShowBase(float arrivalTime);
void NNArrivalTextShowNamed(unsigned nameIDs);
void NNArrivalTextDestroy();
bool NNArrivalTextIsCaptionVisible();
// A pending caption comes after at most one second; one that is shown is removed.
void NNArrivalTextHurry();
// delay is in seconds. Does not wait for the letterbox.
void NNArrivalTextShowRaw(float delay, uintptr_t stringID);
// The caption waits until the letterbox is gone.
void NNArrivalTextShow();
void NNArrivalTextShowSystemNow();
// True from the request of a caption until it has faded out.
bool NNArrivalTextIsActive();
// One line for each zone; nameIDs are the string ids of the names.
void NNArrivalTextShowZones(const std::vector<int>& nameIDs, const ColorRGBA8& colour);
