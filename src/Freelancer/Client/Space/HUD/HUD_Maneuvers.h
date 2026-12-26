// [Maneuvers]: the maneuver bar with four buttons from hud.ini, a tab at the active one and the
// cruise button. It also handles the key commands for flying.
//
// Retail: freelancer.exe, class HUD_Maneuvers.

#pragma once

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/IObjInspectImpl.h"
#include "Common/FixedString.h"

#include <vector>

class INIReader;
struct ButtonMontageTile;

// An entry of a table of names.
struct HUDNamedValue
{
    const char* Name;
    int Value;

    bool Lookup(const char* name, int* outValue, unsigned count) const;
};

static const int MANEUVER_BUTTON_COUNT = 4;

// A line of [Maneuvers]: maneuver = <behavior name>, <tooltip ids>, <ids, not used>, <mesh>,
// <gray mesh>
struct HUDManeuver
{
    FixedString<32> Name;
    FixedString<128> Mesh;
    FixedString<128> GrayMesh;         // under the mouse, active or not available
    int ToolTipIDs;
    // Command of the key for this maneuver, 0 for none.
    int CommandID;
    int BehaviorID;
    ButtonMontageTile* MontageTile;
    ButtonMontageTile* GrayMontageTile;
};

// The request to fly in formation.
enum FormationRequestState : int
{
    FORMATION_STATE_IDLE = 0,
    FORMATION_STATE_REQUESTED = 1,  // no answer yet
    FORMATION_STATE_ANSWERED = 2,
    FORMATION_STATE_REFUSED = 3,    // the maneuver does not start
};

class CHUD_Maneuvers : public CHUDItem,
                      public CWinControl,
                      public CEventHandler,
                      public IObjAffect::CRequestCB
{
public:
    explicit CHUD_Maneuvers(INIReader& reader);
    ~CHUD_Maneuvers() override;

    bool HitTest(const Vector* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    bool OnResult(RequestEventType requestType, int response, int extra) override;

    // Starts a maneuver and tells the server. formationAccepted is true when the leader has
    // agreed to the formation. False when the ship cannot do it.
    bool RequestManeuver(int behaviorID, bool formationAccepted);
    void ActivateManeuver(const HUDManeuver* maneuver);
    void UpdateButtons();
    void UpdateTabAndCruise(int behaviorID);
    void SetFrameButtonCount(int count);
    // The target is a trade lane ring without shield.
    bool IsTargetTradeLaneDisrupted();

private:
    bool CancelManeuver();
    bool IsManeuverAvailable(int behaviorID, IBehaviorManager* behavior);
    void ShowManeuverButton(CWinControl* button, const HUDManeuver* maneuver, IBehaviorManager* behavior);
    bool StartDirective(int behaviorID, const CShip* ship, IBehaviorManager* behavior) const;
    void RequestFormation(const CShip* ship, IBehaviorManager* behavior);

    CWinControl* m_Buttons[MANEUVER_BUTTON_COUNT];
    std::vector<HUDManeuver> m_Maneuvers;
    FormationRequestState m_FormationState;
    BaseWatcher m_FormationTarget;
    // Meters.
    float m_TrailDistance;
    int m_FrameButtonCount;
    CWinControl* m_Frame;
    CWinControl* m_Tab;
    CWinControl* m_CruiseButton;
    Vector m_FrameHalfExtents;
    Vector m_TabHalfExtents;
    float m_ThrottleRate;                  // change per second: 1, -1 or 0

private:
    CHUD_Maneuvers(const CHUD_Maneuvers&) = delete;
    CHUD_Maneuvers& operator=(const CHUD_Maneuvers&) = delete;
};

// Null when there is none.
CHUD_Maneuvers* GetHUDManeuvers();
