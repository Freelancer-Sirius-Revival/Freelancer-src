// CButtonMover and CButtonScaler: base classes that move or scale a set of controls over a fixed
// time.
//
// Retail: freelancer.exe, classes ButtonMover and ButtonScaler.

#pragma once

// The functions of the two classes have different names because CHUDTarget and CHUD_Status derive
// from both.

#include <vector>

#include "Math/Math3D.h"

class CWinControl;

struct ButtonMoveEntry
{
    Vector Start;
    Vector End;
    CWinControl* Control;
};

struct ButtonScaleEntry
{
    float From;
    float To;
    CWinControl* Control;
};

class CButtonMover  // retail: ButtonMover
{
public:
    // Called when the move ends.
    virtual void OnMoveFinished();
    // Called per control and frame. Return true when position is dealt with; otherwise the
    // control's own offset is set to it.
    virtual bool OnMoveStep(CWinControl* control, Vector const* position);

    void AddButton(CWinControl* control, Vector const* start, Vector const* end);
    // Also empties the list, so call AddButton after it.
    void Start(float seconds);
    void Update();
    bool IsActive() const { return m_Active; }
    // Moves every control to its end.
    void Finish();
    // Decomp-only (WidescreenHUDShiftScope.cpp): how far the move is, 0..1; 1 when no move runs.
    float GetProgress() const { return m_Active && m_Duration > 0.0f ? m_Elapsed / m_Duration : 1.0f; }

protected:
    ~CButtonMover() {}

    std::vector<ButtonMoveEntry> m_Entries;
    float m_Elapsed = 0.0f;
    bool m_Active = false;
    float m_Duration = 0.0f;
};

class CButtonScaler  // retail: ButtonScaler
{
public:
    // Called when the scaling ends.
    virtual void OnScaleFinished();
    // Called per control and frame. Return true when scale is dealt with; otherwise the control's
    // mesh is scaled.
    virtual bool OnScaleStep(CWinControl* control, float const* scale);

    void AddButton(CWinControl* control, float from, float to);
    // Also empties the list.
    void Start(float seconds);
    void Update();
    bool IsActive() const { return m_Active; }
    // Ends the scaling without OnScaleFinished and empties the list. For a control that is deleted.
    void Cancel();

protected:
    ~CButtonScaler() {}

    std::vector<ButtonScaleEntry> m_Entries;
    float m_Elapsed = 0.0f;
    bool m_Active = false;
    float m_Duration = 0.0f;
};
