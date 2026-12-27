// The arrival caption: the name of the base or system, typed out when the player arrives. Only one
// exists at a time.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#pragma once

#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

// Writes two names into g_NNTextScratchB with the format string formatIDs. Uses g_NNTextScratchA,
// half of it for each name.
void FormatTwoNames(unsigned formatIDs, unsigned firstIDs, unsigned secondIDs);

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
    bool IsCaptionVisible() const;

    CNNTextControl* GetCaption() const { return m_Caption; }
    void SetWaitForLetterbox(bool value) { m_WaitForLetterbox = value; }

private:
    CNNTextControl* m_Caption;
    // In seconds, after the text is complete.
    float m_HoldTime;
public:
    // In seconds, until the caption is shown.
    float Delay;
private:
    bool m_WaitForLetterbox;

    // Deletes this object.
public:
    void DestroySelf();

private:
    CNNArrivalText(CNNArrivalText const&) = delete;
    CNNArrivalText& operator=(CNNArrivalText const&) = delete;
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
void NNArrivalTextShowSystemNow();
// The text is shown after two seconds and does not wait for the letterbox.
void NNArrivalTextShowText(wchar_t const* text);
