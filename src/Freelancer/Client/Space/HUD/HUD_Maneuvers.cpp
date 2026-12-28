// The maneuver bar and the key commands for flying.
// The class is declared in HUD_Maneuvers.h.
//
// Retail: freelancer.exe, class HUD_Maneuvers.

#include "HUD_Maneuvers.h"

#include "Common/Object.h"
#include "Common/DecompExtended.h"
#include "Common/DirectiveOps.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/PubAI.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "HUD_Status.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Decomp/TextBuffer.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <stdint.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // Meters.
    float const DEFAULT_TRAIL_DISTANCE = 100.0f;
    float const TRAIL_DISTANCE_STEP = 20.0f;
    float const MIN_TRAIL_DISTANCE = 20.0f;
    float const MAX_TRAIL_DISTANCE = 2000.0f;
    // Per notch of the mouse wheel.
    float const THROTTLE_WHEEL_STEP = 0.2f;
    // Goto stops this many radii of the target before it.
    float const SMALL_SHIP_ARRIVAL_RADII = 5.0f;
    float const MEDIUM_SHIP_ARRIVAL_RADII = 2.0f;
    float const PLANET_ARRIVAL_RADII = 0.5f;
    // Meters. The last two are for a goto without a target.
    float const MIN_TARGET_ARRIVAL_RANGE = 100.0f;
    float const WAYPOINT_ARRIVAL_RANGE = 100.0f;
    float const TRADE_LANE_ARRIVAL_RANGE = 750.0f;
    float const POINT_ARRIVAL_RANGE = 500.0f;
    float const GOTO_POINT_DISTANCE = 100000.0f;
    // Meters, for a turn without a target.
    float const FACE_POINT_DISTANCE = 10000.0f;
    int const MAX_FRAME_BUTTON_COUNT = 9;
    float const MANEUVER_BUTTON_SPACING = 0.04f;

    CHUD_Maneuvers* s_HUDManeuvers = nullptr;

    VoiceLineID const MANEUVER_VOICE_CANCELLED = (VoiceLineID)CreateID("cancelled");
    VoiceLineID const MANEUVER_VOICE_TRADE_LANE_DISRUPTED =
        (VoiceLineID)CreateID("nnvoice_trade_lane_disrupted");

    HUDNamedValue const MANEUVER_COMMANDS[] = {
        {"Dock", USER_MANEUVER_DOCK},
        {"Goto", USER_MANEUVER_GOTO},
        {"Formation", USER_MANEUVER_FORMATION},
        {"FreeFlight", USER_MANEUVER_FREE_FLIGHT},
    };

    float const BUTTON_HOME_OFFSETS[MANEUVER_BUTTON_COUNT][3] = {
        {0.0f, 0.231f, 0.3f},
        {-0.12f, 0.231f, 0.015f},
        {-0.07f, 0.231f, 0.015f},
        {-0.03f, 0.231f, 0.015f},
    };

    char const* const FRAME_MESHES[MAX_FRAME_BUTTON_COUNT + 1] = {
        nullptr,
        "Interface\\HUD\\HUD_maneuverbox2.cmp",
        "Interface\\HUD\\HUD_maneuverbox3.cmp",
        "Interface\\HUD\\HUD_maneuverbox4.cmp",
        "Interface\\HUD\\HUD_maneuverbox5.cmp",
        "Interface\\HUD\\HUD_maneuverbox6.cmp",
        "Interface\\HUD\\HUD_maneuverbox7.cmp",
        "Interface\\HUD\\HUD_maneuverbox8.cmp",
        "Interface\\HUD\\HUD_maneuverbox9.cmp",
        "Interface\\HUD\\HUD_maneuverbox9.cmp",
    };

    char const* const TAB_MESH = "Interface\\Baseside\\CITY_maneuvertab1.cmp";

    WorldObjectID const FORMATION_REQUEST_SECOND_ID = NO_OBJECT_ID;

    void QueueManeuverVoice(VoiceLineID lineID)
    {
        NNVoiceEnqueue(lineID, false);
    }

    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, int behaviorID)
    {
        IDirectiveInfo info;
        info.Kind = kind;
        info.Priority = pub::AI::DIR_PRI_NONE;
        info.BehaviorID = (unsigned)behaviorID;
        return info;
    }

    void PointAlongShipZ(CShip const* ship, float scale, Vector* out)
    {
        float const cx = ship->GetOrientation().e[0][2];
        float const cy = ship->GetOrientation().e[1][2];
        float const cz = ship->GetOrientation().e[2][2];
        float const scaledX = cx * scale;
        out->x = scaledX + ship->GetPosition().x;
        out->y = (float)((double)cy * scale + ship->GetPosition().y);
        out->z = (float)((double)cz * scale + ship->GetPosition().z);
    }

    // Where the hit box of a control is, for a control with a mesh with the rotation of the mesh.
    void ControlBoxTransform(CWinControl* control, Transform* outXform)
    {
        TransformSetIdentity(*outXform);
        if (control->GetMeshHolder().HasInstance())
        {
            const Transform* const source =
                DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().EngineInstance);
            *outXform = *source;
        }
        else
        {
            outXform->translation = control->Placement.translation + control->Offset;
        }
        outXform->translation.x = outXform->translation.x + control->GetHitOffset().x;
        outXform->translation.y = outXform->translation.y + control->GetHitOffset().y;
        outXform->translation.z = outXform->translation.z + control->GetHitOffset().z;
    }

    CShip* PlayerShip(IObjRW* player)
    {
        return HUDShipOfObjRw(player);
    }

    // Two strafe keys of different axes together strafe diagonally.
    bool s_DiagonalStrafe = true;

    const DecompExtended::Key MANEUVER_KEYS[] = {
        DecompExtended::Bool("Controls", "diagonal_strafe", &s_DiagonalStrafe, true,
                             DecompExtended::SIDE_CLIENT,
                             "A left or right strafe key held with an up or down one strafes "
                             "diagonally with the force of one strafe. Off, as in the original, "
                             "the last key pressed decides. Multiplayer advantage: diagonal "
                             "strafing."),
    };

    DecompExtended::Registration s_ManeuverKeysRegistration(MANEUVER_KEYS);

    // The direction on the axis with these two keys. STRAFE_NONE when neither is held.
    StrafeDir HeldStrafeOnAxis(unsigned msgID, bool keyDown, unsigned firstKey, unsigned secondKey)
    {
        if (msgID == firstKey || msgID == secondKey)
        {
            if (keyDown)
                return (StrafeDir)(msgID - USER_MANEUVER_SLIDE_EVADE);
            unsigned const otherKey = (msgID == firstKey) ? secondKey : firstKey;
            if (KeyMapIsCommandHeld(otherKey))
                return (StrafeDir)(otherKey - USER_MANEUVER_SLIDE_EVADE);
            return STRAFE_NONE;
        }
        if (KeyMapIsCommandHeld(firstKey))
            return (StrafeDir)(firstKey - USER_MANEUVER_SLIDE_EVADE);
        if (KeyMapIsCommandHeld(secondKey))
            return (StrafeDir)(secondKey - USER_MANEUVER_SLIDE_EVADE);
        return STRAFE_NONE;
    }

    StrafeDir HeldDiagonalStrafe(unsigned msgID, bool keyDown)
    {
        StrafeDir const side = HeldStrafeOnAxis(msgID, keyDown, USER_MANEUVER_SLIDE_EVADE_LEFT,
                                                USER_MANEUVER_SLIDE_EVADE_RIGHT);
        StrafeDir const up = HeldStrafeOnAxis(msgID, keyDown, USER_MANEUVER_SLIDE_EVADE_UP,
                                              USER_MANEUVER_SLIDE_EVADE_DOWN);
        if (side == STRAFE_NONE)
            return up;
        if (up == STRAFE_NONE)
            return side;
        if (up == STRAFE_UP)
            return (side == STRAFE_LEFT) ? STRAFE_LEFT_UP : STRAFE_RIGHT_UP;
        return (side == STRAFE_LEFT) ? STRAFE_LEFT_DOWN : STRAFE_RIGHT_DOWN;
    }

    StrafeDir FirstHeldStrafe()
    {
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_LEFT))
            return STRAFE_LEFT;
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_RIGHT))
            return STRAFE_RIGHT;
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_UP))
            return STRAFE_UP;
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_DOWN))
            return STRAFE_DOWN;
        return STRAFE_NONE;
    }

    // Meters.
    float TargetArrivalRange(IObjRW const* target)
    {
        float radius = 0.0f;
        Vector center;
        target->GetPhysicalRadius(radius, center);
        unsigned type = 0;
        target->GetType(type);
        if (type == OBJ_WAYPOINT)
            return WAYPOINT_ARRIVAL_RANGE;
        if (type == OBJ_TRADELANE_RING)
            return TRADE_LANE_ARRIVAL_RANGE;

        float factor = 1.0f;
        if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
            factor = SMALL_SHIP_ARRIVAL_RADII;
        else if ((type & (OBJ_GUNBOAT | OBJ_TRANSPORT)) != 0)
            factor = MEDIUM_SHIP_ARRIVAL_RADII;
        else if ((type & (OBJ_CRUISER | OBJ_CAPITAL | OBJ_MINING)) != 0)
            factor = 1.0f;
        else if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
            factor = PLANET_ARRIVAL_RADII;
        return std::max<float>(factor * radius, MIN_TARGET_ARRIVAL_RANGE);
    }

    // Turns to the target, or keeps the present direction.
    pub::AI::CDirectiveFaceOp FaceDirective(CShip const* ship, IObjRW const* target)
    {
        pub::AI::CDirectiveFaceOp op;
        op.KillEngine = 1;
        if (target != nullptr)
        {
            op.Mode = FACE_KIND_OBJECT;
            op.TargetID = target->GetID();
            return op;
        }
        op.Mode = FACE_KIND_POINT;
        op.TargetID = NO_OBJECT_ID;
        PointAlongShipZ(ship, -FACE_POINT_DISTANCE, &op.FacePoint);
        return op;
    }

    // Flies to the target, or straight on.
    pub::AI::CDirectiveGotoOp GotoDirective(CShip const* ship, IObjRW const* target)
    {
        pub::AI::CDirectiveGotoOp op;
        op.FlyThrough = 0;
        if (target != nullptr)
        {
            op.GotoKind = GOTO_KIND_OBJECT;
            op.TargetID = target->GetID();
            op.ArrivalRange = TargetArrivalRange(target);
            return op;
        }
        op.GotoKind = GOTO_KIND_POINT;
        op.ArrivalRange = POINT_ARRIVAL_RANGE;
        PointAlongShipZ(ship, -GOTO_POINT_DISTANCE, &op.Destination);
        return op;
    }
} // namespace

// Looks through count entries, upper and lower case are equal. outValue keeps its value when
// nothing is found.
// Retail: 0x004d9ca0
bool HUDNamedValue::Lookup(char const* key, int* outValue, unsigned count) const
{
    for (unsigned i = 0; i < count; ++i)
    {
        if (this[i].Name != nullptr && _stricmp(key, this[i].Name) == 0)
        {
            *outValue = this[i].Value;
            return true;
        }
    }
    return false;
}

CHUD_Maneuvers* GetHUDManeuvers()
{
    return s_HUDManeuvers;
}

// Retail: 0x004d75e0
CHUD_Maneuvers::CHUD_Maneuvers(INIReader& reader)
{
    s_HUDManeuvers = this;

    while (reader.ReadValue())
    {
        if (!reader.IsValue("maneuver"))
            continue;

        // The bar has four buttons. More lines are ignored.
        if (m_Maneuvers.size() >= MANEUVER_BUTTON_COUNT)
            continue;

        HUDManeuver const local = {};
        m_Maneuvers.push_back(local);
        HUDManeuver& maneuver = m_Maneuvers.back();

        maneuver.Name = reader.GetValueString(0);
        maneuver.ToolTipIDs = (int)reader.GetValueFloat(1);
        // The third value (an ids) is not used.
        reader.GetValueFloat(2);
        maneuver.Mesh = reader.GetValueString(3);

        int command = 0;
        bool const found = MANEUVER_COMMANDS->Lookup(
            maneuver.Name.Data, &command, sizeof(MANEUVER_COMMANDS) / sizeof(MANEUVER_COMMANDS[0]));
        maneuver.CommandID = found ? command : 0;

        maneuver.BehaviorID = BehaviorTypes::GetBehaviorID(maneuver.Name.Data);
        maneuver.GrayMesh = reader.GetValueString(4);

        maneuver.MontageTile = FindButtonMontageTile(std::string(maneuver.Mesh.Data));
        maneuver.GrayMontageTile = FindButtonMontageTile(std::string(maneuver.GrayMesh.Data));
    }

    // Missing lines give buttons that cannot be used.
    if (m_Maneuvers.size() < MANEUVER_BUTTON_COUNT)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: [Maneuvers] has %u maneuver lines, the panel needs %d; "
              "empty buttons fill the rest\n",
              __FILE__, __LINE__, (unsigned)m_Maneuvers.size(), (int)MANEUVER_BUTTON_COUNT);
        while (m_Maneuvers.size() < MANEUVER_BUTTON_COUNT)
        {
            HUDManeuver empty = {};
            empty.BehaviorID = BEHAVIOR_NONE;
            m_Maneuvers.push_back(empty);
        }
    }

    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Maneuvers");
    ClassName = "HUD_Maneuvers";
    m_FormationState = FORMATION_STATE_IDLE;
    m_FrameButtonCount = 0;                      // no frame mesh is chosen yet
    m_ThrottleRate = 0.0f;
    m_TrailDistance = DEFAULT_TRAIL_DISTANCE;
}

// Retail: 0x004d7a70
CHUD_Maneuvers::~CHUD_Maneuvers()
{
    s_HUDManeuvers = nullptr;
}

// Retail: 0x004d7b50
bool CHUD_Maneuvers::Create(CWin3D* newParent, void* data)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const framePos = {0.0f, 0.176f, -0.5f};
    m_Frame = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                  "ManeuverFrame", "Interface\\HUD\\HUD_maneuverbox9.cmp",
                                  &framePos, nullptr, &zero, &zero);
    m_FrameButtonCount = MAX_FRAME_BUTTON_COUNT;
    WinControlHalfExtentsFromMesh(&m_FrameHalfExtents, &m_Frame->GetMeshHolder());

    Vector const buttonHalf = {0.014f, 0.014f, 0.0f};
    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        char buttonName[0x64];
        FormatToBuffer(buttonName, "ManeuverButton%d", i);
        Vector const pos = {BUTTON_HOME_OFFSETS[i][0], BUTTON_HOME_OFFSETS[i][1],
                            BUTTON_HOME_OFFSETS[i][2]};
        HUDManeuver const& maneuver = m_Maneuvers.data()[i];
        CWinControl* const button = CreateButtonControl(
            BUTTON_FLAG_ACTION, buttonName, maneuver.Mesh.Data, nullptr, "ui_select_item", nullptr,
            &pos, nullptr, &buttonHalf, maneuver.ToolTipIDs, NO_TOOL_TIP, maneuver.CommandID);
        m_Buttons[i] = button;
        button->SetHomeOffset(pos);
        button->Hide();
    }

    Vector const tabPos = {0.0f, 0.292f, -1.0f};
    m_Tab = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                "ManeuverTab", "Interface\\Baseside\\CITY_maneuvertab1.cmp",
                                &tabPos, nullptr, &zero, &zero);
    m_Tab->Hide();
    WinControlHalfExtentsFromMesh(&m_TabHalfExtents, &m_Tab->GetMeshHolder());

    Vector const cruisePos = {0.0f, 0.297f, 0.0f};
    m_CruiseButton = CreateButtonControl(BUTTON_FLAG_ACTION, "ManeuverCruiseButton",
                                         "interface\\HUD\\hud_mnvrwarp.3db", nullptr,
                                         "ui_select_item", nullptr, &cruisePos, nullptr,
                                         &buttonHalf, IDS_TIP_CRUISE, NO_TOOL_TIP, USER_CRUISE);
    m_CruiseButton->Hide();

    unsigned const commands[] = {
        USER_MANEUVER_TRAIL, USER_MANEUVER_EVADE, USER_MANEUVER_DOCK, USER_MANEUVER_GOTO,
        USER_MANEUVER_FACE, USER_MANEUVER_ENGINEKILL, USER_MANEUVER_BRAKE_REVERSE,
        USER_MANEUVER_DRASTIC_EVADE, USER_MANEUVER_FORMATION, USER_MANEUVER_STRAFE,
        USER_MANEUVER_FREE_FLIGHT, USER_CRUISE,
        USER_MANEUVER_TRAIL_CLOSER, USER_MANEUVER_TRAIL_FARTHER, USER_MANEUVER_CORKSCREW_EVADE,
        USER_MANEUVER_SLIDE_EVADE, USER_MANEUVER_SLIDE_EVADE_RIGHT, USER_MANEUVER_SLIDE_EVADE_LEFT,
        USER_MANEUVER_SLIDE_EVADE_UP, USER_MANEUVER_SLIDE_EVADE_DOWN, USER_INC_THROTTLE,
        USER_DEC_THROTTLE, USER_WHEEL, USER_CANCEL,
    };
    for (unsigned i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
        RegisterEvent(commands[i]);

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Released brake and strafe keys also count while the interface has the mouse.
// Retail: 0x004d7f60
bool CHUD_Maneuvers::OnEvent(unsigned msgID)
{
    if (msgID == USER_MANEUVER_BRAKE_REVERSE && !HUDCommandRecord()->KeyDown)
    {
        SetPlayerBrakeReverse(false);
        return true;
    }

    if (HUDIsMousePickBlocked() || IsLetterboxVisible())
    {
        if (msgID != USER_MANEUVER_SLIDE_EVADE_LEFT && msgID != USER_MANEUVER_SLIDE_EVADE_RIGHT &&
            msgID != USER_MANEUVER_SLIDE_EVADE_UP && msgID != USER_MANEUVER_SLIDE_EVADE_DOWN)
            return false;
        if (HUDCommandRecord()->KeyDown)
            return false;
        SetPlayerStrafeBurst(STRAFE_NONE);
        return true;
    }

    CShip const* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return false;
    IBehaviorManager const* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
        return false;
    int const current = behavior->GetCurrentBehaviorIndex();

    switch (msgID)
    {
    case USER_MANEUVER_TRAIL_CLOSER:
        if (current == BEHAVIOR_TRAIL)
        {
            m_TrailDistance = std::max<float>(m_TrailDistance - TRAIL_DISTANCE_STEP, MIN_TRAIL_DISTANCE);
            SetPlayerBehaviorDirectionGated(0.0f, 0.0f, m_TrailDistance);
        }
        return true;

    case USER_MANEUVER_TRAIL_FARTHER:
        if (current == BEHAVIOR_TRAIL)
        {
            m_TrailDistance = std::min<float>(m_TrailDistance + TRAIL_DISTANCE_STEP, MAX_TRAIL_DISTANCE);
            SetPlayerBehaviorDirectionGated(0.0f, 0.0f, m_TrailDistance);
        }
        return true;

    case USER_MANEUVER_CORKSCREW_EVADE:
        RequestManeuver(BEHAVIOR_EVADE, false);
        return true;

    case USER_MANEUVER_SLIDE_EVADE_LEFT:
    case USER_MANEUVER_SLIDE_EVADE_RIGHT:
    case USER_MANEUVER_SLIDE_EVADE_UP:
    case USER_MANEUVER_SLIDE_EVADE_DOWN:
        if (s_DiagonalStrafe)
        {
            SetPlayerStrafeBurst(HeldDiagonalStrafe(msgID, HUDCommandRecord()->KeyDown));
            return true;
        }
        // After a release another strafe key can still be held.
        if (HUDCommandRecord()->KeyDown)
        {
            SetPlayerStrafeBurst((StrafeDir)(msgID - USER_MANEUVER_SLIDE_EVADE));
            return true;
        }
        SetPlayerStrafeBurst(FirstHeldStrafe());
        return true;

    case USER_CRUISE:
        SetPlayerCruise(!GetPlayerEngineCruiseActive());
        return true;

    case USER_CANCEL:
        return CancelManeuver();

    case USER_MANEUVER_ENGINEKILL:
        SetPlayerEngageEngine(!GetPlayerEngineIsActive());
        return true;

    case USER_MANEUVER_BRAKE_REVERSE:
        SetPlayerBrakeReverse(true);
        return true;

    case USER_INC_THROTTLE:
        m_ThrottleRate = HUDCommandRecord()->KeyDown ? 1.0f : 0.0f;
        return true;

    case USER_DEC_THROTTLE:
        if (GetPlayerEngineCruiseActive())
            SetPlayerCruise(false);
        m_ThrottleRate = HUDCommandRecord()->KeyDown ? -1.0f : 0.0f;
        return true;

    case USER_WHEEL:
    {
        // Decomp-only: over a list with a scroll bar the wheel scrolls.
        if (MouseIsArrowCursor() && Win3DWheelUnderMouse())
            return true;
        int const wheel = GetClientMouseWheel();
        if (wheel < 0)
        {
            SetPlayerThrottle(std::max<float>(GetLastPlayerThrottle() - THROTTLE_WHEEL_STEP, 0.0f));
        }
        else if (wheel > 0)
        {
            SetPlayerThrottle(std::min<float>(GetLastPlayerThrottle() + THROTTLE_WHEEL_STEP, 1.0f));
        }
        return true;
    }

    case USER_MANEUVER_TRAIL:
    case USER_MANEUVER_EVADE:
    case USER_MANEUVER_DOCK:
    case USER_MANEUVER_GOTO:
    case USER_MANEUVER_FACE:
    case USER_MANEUVER_DRASTIC_EVADE:
    case USER_MANEUVER_FORMATION:
    case USER_MANEUVER_STRAFE:
    case USER_MANEUVER_FREE_FLIGHT:
        for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
        {
            if (m_Maneuvers[i].CommandID == (int)msgID)
            {
                ActivateManeuver(&m_Maneuvers[i]);
                break;
            }
        }
        return true;

    default:
        // USER_MANEUVER_SLIDE_EVADE has no effect.
        return false;
    }
}

// Leaves the turret view, or else stops the maneuver and the cruise. False when a panel is open
// or the ship cannot fly freely.
bool CHUD_Maneuvers::CancelManeuver()
{
    if (NNMainButtonHasActivePanel())
        return false;
    if (!HUDStatusIsRearView() && HUDStatusIsTurretView())
    {
        HUDPostCommand(USER_AUTO_TURRET, false);
        return true;
    }
    CShip const* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr || ship->IsLaunching())
        return true;
    bool cancelled = false;
    int const now = ship->GetBehaviorInterface()->GetCurrentBehaviorIndex();
    if (now != BEHAVIOR_NONE && now != BEHAVIOR_FREE_FLIGHT)
    {
        if (!RequestManeuver(BEHAVIOR_FREE_FLIGHT, false))
            return false;
        cancelled = true;
    }
    if (GetPlayerEngineCruiseActive())
    {
        SetPlayerCruise(false);
        QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
    }
    else if (cancelled)
    {
        QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
    }
    return true;
}

// The answer to the request for a formation. False in every case, so that the ship forgets this
// callback.
// Retail: 0x004d9410
bool CHUD_Maneuvers::OnResult(RequestEventType requestType, int response, int)
{
    if (requestType != REQUEST_EVENT_FORMATION)
        return false;
    if (response == 0)
    {
        m_FormationState = FORMATION_STATE_ANSWERED;
        RequestManeuver(BEHAVIOR_FORMATION, true);
        return false;
    }
    if (response == -1)
    {
        m_FormationState = FORMATION_STATE_ANSWERED;
        return false;
    }
    m_FormationState = FORMATION_STATE_REFUSED;
    RequestManeuver(BEHAVIOR_NONE, false);
    return false;
}

// Retail: 0x004d8570
void CHUD_Maneuvers::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr &&
        !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
        // Otherwise the first frames after an undock show wrong buttons.
        UpdateButtons();
    }
    CWin3D::UpdateInactive();
}

// A held throttle key also works while the bar is hidden.
// Retail: 0x004d85c0
void CHUD_Maneuvers::Update()
{
    if (m_ThrottleRate != 0.0f)
    {
        float const throttle =
            (float)(GetClientFrameTimeCapped() * m_ThrottleRate + GetLastPlayerThrottle());
        SetPlayerThrottle(std::clamp(throttle, 0.0f, 1.0f));
    }

    if (GetClientMouseCursorDrawFlag() && GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
        GetGameOption(GAME_OPT_HUD) != 0 && GetPlayerObjRW() != nullptr && !IsLetterboxVisible())
    {
        UpdateButtons();
        CWin3D::Update();
        return;
    }
    SetHiddenWithChildren(true);
    CWin3D::Update();
}

// Retail: 0x004d8690
void CHUD_Maneuvers::Draw()
{
    if (CSpaceApp::IsInitInProgress())
        return;

    // Without autohide_maneuver_bar the bar is always drawn, otherwise only under the mouse.
    if (FindPerfOption("autohide_maneuver_bar")->Applied <= 0.999)
    {
        CWinControl::Draw();
        return;
    }

    Transform xform;
    Vector ray;
    ControlBoxTransform(m_Frame, &xform);
    if (Win3DRayHitsAABBHalfExtents(&m_FrameHalfExtents, &xform, Win3DGetMouseRay(&ray)))
    {
        CWinControl::Draw();
        return;
    }
    ControlBoxTransform(m_Tab, &xform);
    if (Win3DRayHitsAABBHalfExtents(&m_TabHalfExtents, &xform, Win3DGetMouseRay(&ray)))
        CWinControl::Draw();
}

// Retail: 0x004d9820
bool CHUD_Maneuvers::HitTest(Vector const* ray)
{
    if (CWinControl::HitTest(ray))
        return true;
    Transform xform;
    ControlBoxTransform(m_Tab, &xform);
    return Win3DRayHitsAABBHalfExtents(&m_TabHalfExtents, &xform, ray);
}

// Retail: 0x004d8da0
intptr_t CHUD_Maneuvers::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                         uintptr_t /*value*/)
{
    if (event != WIN_NOTIFY_CLICK)
        return 0;
    IObjRW const* const player = GetPlayerObjRW();
    if (player == nullptr)
        return 0;

    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        if (m_Buttons[i] == sender)
        {
            ActivateManeuver(&m_Maneuvers.data()[i]);
            return 0;
        }
    }
    return 0;
}

// The active maneuver stays available. Dock also stays available at a disrupted trade lane, so that
// a click gives the warning.
bool CHUD_Maneuvers::IsManeuverAvailable(int behaviorID, IBehaviorManager* behavior)
{
    bool const active = behavior->GetCurrentBehaviorIndex() == behaviorID;
    if (behaviorID == BEHAVIOR_NONE || behaviorID == BEHAVIOR_DRASTIC_EVADE)
        return active;
    // Also for the active maneuver: BEHAVIOR_FACE takes over the target of the player here.
    bool const possible = behavior->ExternalPlayerEvaluate(behaviorID) != EVAL_UNAVAILABLE;
    return active || possible || (behaviorID == BEHAVIOR_DOCK && IsTargetTradeLaneDisrupted());
}

// The gray mesh is for the active maneuver, the one under the mouse and those not available.
void CHUD_Maneuvers::ShowManeuverButton(CWinControl* button, HUDManeuver const* maneuver,
                                        IBehaviorManager* behavior)
{
    bool const available = IsManeuverAvailable(maneuver->BehaviorID, behavior);
    bool gray = !available;
    button->Show();
    button->SetColourOverride(g_NNPaletteGrey, !available);
    if (available)
    {
        bool const active = maneuver->BehaviorID == behavior->GetCurrentBehaviorIndex();
        button->SetLit(active);
        Vector ray;
        bool const highlighted =
            active || (!HUDIsMousePickBlocked() && button->HitTest(Win3DGetMouseRay(&ray)));
        gray = highlighted && maneuver->GrayMesh.Length != 0;
    }
    button->SetMesh(gray ? maneuver->GrayMesh.Data : maneuver->Mesh.Data, nullptr);
    static_cast<CNNButtonControl*>(button)->MontageTile =
        gray ? maneuver->GrayMontageTile : maneuver->MontageTile;
}

// Places the buttons next to each other and chooses mesh and color.
// Retail: 0x004d88f0
void CHUD_Maneuvers::UpdateButtons()
{
    CShip const* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return;
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    SetFrameButtonCount(MANEUVER_BUTTON_COUNT);

    // Centered.
    float x = -MANEUVER_BUTTON_SPACING * (MANEUVER_BUTTON_COUNT - 1) / 2.0f;
    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        m_Buttons[i]->SetOwnOffset(Vector{x, 0.1777f, 0.5f});
        ShowManeuverButton(m_Buttons[i], &m_Maneuvers[i], behavior);
        x += MANEUVER_BUTTON_SPACING;
    }
    UpdateTabAndCruise(behavior->GetCurrentBehaviorIndex());
}

// Retail: 0x004d8bf0
void CHUD_Maneuvers::UpdateTabAndCruise(int behaviorID)
{
    if (behaviorID != BEHAVIOR_FREE_FLIGHT && behaviorID != BEHAVIOR_GOTO && behaviorID != BEHAVIOR_TRAIL && behaviorID != BEHAVIOR_EVADE &&
        behaviorID != BEHAVIOR_DOCK)
    {
        m_Tab->Hide();
        m_CruiseButton->Hide();
        return;
    }

    m_Tab->Show();

    // The tab sits at the button of the maneuver.
    CWinControl const* anchor = m_Buttons[0];
    if (behaviorID == BEHAVIOR_GOTO)
        anchor = m_Buttons[1];
    else if (behaviorID == BEHAVIOR_DOCK)
        anchor = m_Buttons[2];
    Vector offset = anchor->Offset;

    offset.x = offset.x + offset.x;
    offset.y = 0.294f;
    offset.z = -1.0f;
    m_Tab->SetOwnOffset(offset);

    m_CruiseButton->Show();
    if (behaviorID != BEHAVIOR_GOTO && behaviorID != BEHAVIOR_FREE_FLIGHT && behaviorID != BEHAVIOR_DOCK)
        offset.x = offset.x - 0.032f;

    offset.y = 0.297f;
    offset.z = 0.0f;
    m_CruiseButton->SetOwnOffset(offset);
    m_CruiseButton->SetLit(GetPlayerEngineCruiseActive());
}

// Sends the directive to the ship and the maneuver to the server. A formation is first requested,
// and starts when OnResult gets the answer.
// Retail: 0x004d8e20
bool CHUD_Maneuvers::RequestManeuver(int behaviorID, bool formationAccepted)
{
    CShip const* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return false;
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();

    bool const formationRequest = behaviorID == BEHAVIOR_FORMATION && !formationAccepted;
    if (formationRequest && m_FormationState != FORMATION_STATE_REQUESTED)
    {
        RequestFormation(ship, behavior);
        return true;
    }
    bool const result = !formationRequest && StartDirective(behaviorID, ship, behavior);

    IObjRW const* const target = ship->GetTarget();
    if (target == nullptr)
        return result;

    SetManeuverInfo maneuver;
    maneuver.ShipFrom = WatchedObject(CHUDItem::m_Target)->GetID();
    maneuver.ObjectID = target->GetID();
    maneuver.ManeuverID = (unsigned)behaviorID;
    g_Server->SetManeuver(GetPlayerConnectionID(), maneuver);
    return result;
}

// False when the ship cannot do it, or when the maneuver needs a target and there is none.
bool CHUD_Maneuvers::StartDirective(int behaviorID, CShip const* ship, IBehaviorManager* behavior) const
{
    IDirectiveInfo const info = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, behaviorID);
    IObjRW const* const target = ship->GetTarget();

    switch (behaviorID)
    {
    case BEHAVIOR_NONE:
    case BEHAVIOR_FREE_FLIGHT:
    {
        IDirectiveInfo const freeFlight = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FREE_FLIGHT);
        bool const result = behavior->SetCurrentDirective(freeFlight, nullptr);
        ResetPlayerBehaviorDirection();
        return result;
    }

    case BEHAVIOR_TRAIL:
    {
        if (target == nullptr)
            return false;
        pub::AI::CDirectiveTrailOp op;
        op.TargetID = target->GetID();
        op.TrailDistance = m_TrailDistance;
        return behavior->SetCurrentDirective(info, &op);
    }

    case BEHAVIOR_STRAFE:
    {
        if (target == nullptr)
            return false;
        pub::AI::CDirectiveStrafeOp op;
        op.TargetID = target->GetID();
        return behavior->SetCurrentDirective(info, &op);
    }

    case BEHAVIOR_FACE:
    {
        pub::AI::CDirectiveFaceOp op = FaceDirective(ship, target);
        return behavior->SetCurrentDirective(info, &op);
    }

    case BEHAVIOR_GOTO:
    {
        pub::AI::CDirectiveGotoOp op = GotoDirective(ship, target);
        bool const result = behavior->SetCurrentDirective(info, &op);
        if (target == nullptr)
            ResetPlayerBehaviorDirection();
        return result;
    }

    case BEHAVIOR_FORMATION:
    {
        pub::AI::CDirectiveFormationOp op;
        return behavior->SetCurrentDirective(info, &op);
    }

    case BEHAVIOR_DOCK:
    {
        if (target == nullptr)
            return false;
        pub::AI::CDirectiveDockOp op;
        op.DockObjectID = target->GetID();
        return behavior->SetCurrentDirective(info, &op);
    }

    case BEHAVIOR_CRUISE:
    case BEHAVIOR_LOOT:
        return behavior->SetCurrentDirective(info, nullptr);

    default:
        // The others have no directive, only the message to the server.
        return false;
    }
}

// Asks the formation leader of the target, or the target itself. Nothing happens without a
// target.
void CHUD_Maneuvers::RequestFormation(CShip const* ship, IBehaviorManager* behavior)
{
    IObjRW const* const target = ship->GetTarget();
    m_FormationTarget.Set(target != nullptr ? static_cast<CWatchable const*>(target) : nullptr);
    if (m_FormationTarget.Target() == nullptr || WatchedObject(m_FormationTarget) == nullptr)
        return;
    IObjRW* leader = nullptr;
    WatchedObject(m_FormationTarget)->GetFormationLeader(leader);
    if (leader != nullptr)
        m_FormationTarget.Set(static_cast<CWatchable const*>(leader));
    m_FormationState = FORMATION_STATE_REQUESTED;
    if (behavior->GetCurrentBehaviorIndex() == BEHAVIOR_DOCK)
    {
        IDirectiveInfo const undock = MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, BEHAVIOR_FORMATION);
        behavior->SetCurrentDirective(undock, nullptr);
    }
    WorldObjectID const targetID = WatchedObject(m_FormationTarget)->GetID();
    IObjRW* const self = WatchedObject(CHUDItem::m_Target);
    static_cast<IObjAffect*>(self)->RequestEvent(REQUEST_EVENT_FORMATION, &targetID, &FORMATION_REQUEST_SECOND_ID, false,
                                            static_cast<IObjAffect::CRequestCB*>(this));
}

// From a button or a key. The voice is silent when the maneuver is active already.
// Retail: 0x004d9470
void CHUD_Maneuvers::ActivateManeuver(HUDManeuver const* maneuver)
{
    CShip const* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return;
    if (HUDIsMousePickBlocked())
        return;

    if (maneuver->BehaviorID == BEHAVIOR_NONE)
    {
        RequestManeuver(BEHAVIOR_NONE, false);
        QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
        return;
    }

    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    int const current = behavior->GetCurrentBehaviorIndex();
    int const id = maneuver->BehaviorID;
    if (current == id)
    {
        // Again with the present target.
        if (current == BEHAVIOR_NONE || current == BEHAVIOR_FREE_FLIGHT)
            return;
        RequestManeuver(id, false);
        return;
    }

    if (behavior->ExternalPlayerEvaluate(id) != EVAL_UNAVAILABLE)
    {
        NNVoiceEnqueueByName(maneuver->Name.Data);
        RequestManeuver(maneuver->BehaviorID, false);
        if (maneuver->BehaviorID == BEHAVIOR_TRAIL)
        {
            m_TrailDistance = DEFAULT_TRAIL_DISTANCE;
        }
        return;
    }

    if (maneuver->BehaviorID == BEHAVIOR_DOCK && IsTargetTradeLaneDisrupted())
        QueueManeuverVoice(MANEUVER_VOICE_TRADE_LANE_DISRUPTED);
}

// Retail: 0x004d95b0
void CHUD_Maneuvers::SetFrameButtonCount(int count)
{
    if (m_FrameButtonCount == count)
        return;
    m_FrameButtonCount = count;
    if (count > MAX_FRAME_BUTTON_COUNT)
        m_FrameButtonCount = MAX_FRAME_BUTTON_COUNT;
    m_Frame->SetMesh(FRAME_MESHES[m_FrameButtonCount], nullptr);
    WinControlHalfExtentsFromMesh(&m_FrameHalfExtents, &m_Frame->GetMeshHolder());

    // Larger than the mesh, so that the mouse finds the bar more easily.
    m_FrameHalfExtents.y = m_FrameHalfExtents.y * 2.5f;
    HalfExtents.x = 0.174f;
    m_FrameHalfExtents.x = m_FrameHalfExtents.x * 1.1f;
    HalfExtents.y = 0.036f;
    HalfExtents.z = 0.0f;
    m_HitOffset = {0.002f, 0.351f, 0.0f};
}

// Retail: 0x004d9750
bool CHUD_Maneuvers::IsTargetTradeLaneDisrupted()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return false;
    CShip const* const ship = PlayerShip(player);
    if (ship == nullptr)
        return false;
    IObjRW const* const target = ship->GetTarget();
    if (target == nullptr)
        return false;
    unsigned type = 0;
    if (target->GetType(type) != 0)
        return false;
    if ((type & OBJ_TRADELANE_RING) == 0)
        return false;
    CObject const* const object = target->Cobject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return false;
    float maxShield = 0.0f;
    float curShield = 0.0f;
    HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(object)), &maxShield,
                             &curShield, nullptr);
    return curShield <= 0.0f;
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Maneuvers> s_HUDManeuversFactory("Maneuvers");
} // namespace
