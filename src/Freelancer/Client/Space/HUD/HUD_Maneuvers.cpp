// The maneuver bar: the four maneuver buttons, the cruise button, and the handler of the
// maneuver key commands.
//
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
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // m_TrailDistance: its value after a trail starts, the step of
    // USER_MANEUVER_TRAIL_CLOSER / USER_MANEUVER_TRAIL_FARTHER and the range they keep it in.
    float const DEFAULT_TRAIL_DISTANCE = 100.0f;
    float const TRAIL_DISTANCE_STEP = 20.0f;
    float const MIN_TRAIL_DISTANCE = 20.0f;
    float const MAX_TRAIL_DISTANCE = 2000.0f;
    // The throttle change of one mouse-wheel notch.
    float const THROTTLE_WHEEL_STEP = 0.2f;
    // The goto maneuver's arrival range on a target, in target radii: fighters and
    // freighters, gunboats and transports, moons, planets, suns and black holes.
    float const SMALL_SHIP_ARRIVAL_RADII = 5.0f;
    float const MEDIUM_SHIP_ARRIVAL_RADII = 2.0f;
    float const PLANET_ARRIVAL_RADII = 0.5f;
    // The goto maneuver's least arrival range on a target, its range on a waypoint and on a
    // trade lane ring, and its range and distance ahead without a target.
    float const MIN_TARGET_ARRIVAL_RANGE = 100.0f;
    float const WAYPOINT_ARRIVAL_RANGE = 100.0f;
    float const TRADE_LANE_ARRIVAL_RANGE = 750.0f;
    float const POINT_ARRIVAL_RANGE = 500.0f;
    float const GOTO_POINT_DISTANCE = 100000.0f;
    // The distance ahead of the point the face maneuver turns to without a target.
    float const FACE_POINT_DISTANCE = 10000.0f;
    // The largest button count a frame mesh exists for.
    int const MAX_FRAME_BUTTON_COUNT = 9;
    // The distance between two maneuver buttons.
    float const MANEUVER_BUTTON_SPACING = 0.04f;

    CHUD_Maneuvers* s_HUDManeuvers = nullptr;

    unsigned const MANEUVER_VOICE_CANCELLED = CreateID("cancelled");
    unsigned const MANEUVER_VOICE_TRADE_LANE_DISRUPTED = CreateID("nnvoice_trade_lane_disrupted");

    // The behaviour name -> button command table (four entries).
    HUDNamedValue const MANEUVER_COMMANDS[] = {
        {"Dock", USER_MANEUVER_DOCK},
        {"Goto", USER_MANEUVER_GOTO},
        {"Formation", USER_MANEUVER_FORMATION},
        {"FreeFlight", USER_MANEUVER_FREE_FLIGHT},
    };

    // The four buttons' rest offsets.
    float const BUTTON_HOME_OFFSETS[MANEUVER_BUTTON_COUNT][3] = {
        {0.0f, 0.231f, 0.3f},
        {-0.12f, 0.231f, 0.015f},
        {-0.07f, 0.231f, 0.015f},
        {-0.03f, 0.231f, 0.015f},
    };

    // The frame mesh indexed by the button count (clamped to 9). Index 0 is never loaded:
    // UpdateButtons() counts every one of the four buttons, and the constructor leaves
    // m_FrameButtonCount at 0, which the equality test skips.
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

    // The tab mesh UpdateTabAndCruise() puts back.
    char const* const TAB_MESH = "Interface\\Baseside\\CITY_maneuvertab1.cmp";

    // The second id of the formation request.
    unsigned const FORMATION_REQUEST_SECOND_ID = 0;

    // The NN voice queue (NNMessaging.cpp).
    void QueueManeuverVoice(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, 0);
    }

    // The IDirectiveInfo {kind, DIR_PRI_NONE, behaviorID} RequestManeuver() builds.
    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, int behaviorID)
    {
        IDirectiveInfo info;
        info.Kind = kind;
        info.Priority = pub::AI::DIR_PRI_NONE;
        info.BehaviorID = (unsigned)behaviorID;
        return info;
    }

    // The ship's orientation's third column scaled by scale, plus its position. The x product
    // is stored as a float before the add; y and z are added unrounded.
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

    // The box transform the three hover tests share: identity with a zero position; a bound
    // instance supplies its whole transform, otherwise the position is Placement.translation +
    // Offset; then the hit offset is added. Unlike CWinControl::HitTest() there is no
    // orientation reset.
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
            outXform->translation.x = control->Placement.translation.x + control->Offset.x;
            outXform->translation.y = control->Placement.translation.y + control->Offset.y;
            outXform->translation.z = control->Placement.translation.z + control->Offset.z;
        }
        outXform->translation.x = outXform->translation.x + control->GetHitOffset().x;
        outXform->translation.y = outXform->translation.y + control->GetHitOffset().y;
        outXform->translation.z = outXform->translation.z + control->GetHitOffset().z;
    }

    // The player IObjRW's ship, or null.
    CShip* PlayerShip(IObjRW* player)
    {
        return HUDShipOfObjRw(player);
    }

    // Whether a strafe key of the side axis and one of the up axis held together strafe
    // diagonally ([Controls] diagonal_strafe).
    bool s_DiagonalStrafe = true;

    const DecompExtended::Key MANEUVER_KEYS[] = {
        DecompExtended::Bool("Controls", "diagonal_strafe", &s_DiagonalStrafe, true,
                             DecompExtended::SIDE_CLIENT,
                             "A left or right strafe key held together with an up or down "
                             "strafe key strafes diagonally, with the force of one strafe; "
                             "otherwise the last key pressed decides. In multiplayer this gives "
                             "the player diagonal strafing, which the stock game does not "
                             "allow."),
    };

    DecompExtended::Registration s_ManeuverKeysRegistration(MANEUVER_KEYS);

    // The strafe direction of one axis: the key just pressed when it belongs to the axis, else
    // the first of the axis' two keys still held (a key just released does not count).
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

    // The strafe direction of the held strafe keys of both axes, diagonal when both have one.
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
} // namespace

// Search this entry and the following entries. A miss leaves the output unchanged.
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

        // The panel (Create(), OnEvent(), the click handler, UpdateButtons(),
        // UpdateTabAndCruise()) addresses exactly four buttons and four maneuvers, so the first
        // four lines are stored and further ones ignored. The original stores every line, and
        // UpdateButtons() reads m_Buttons[4] past the array for a fifth.
        if (m_Maneuvers.size() >= MANEUVER_BUTTON_COUNT)
            continue;

        // A zeroed local is appended; the rest is written on the new element.
        HUDManeuver const local = {};
        m_Maneuvers.push_back(local);
        HUDManeuver& maneuver = m_Maneuvers.back();

        maneuver.Name = reader.GetValueString(0);
        maneuver.ToolTipIDs = (int)reader.GetValueFloat(1);
        maneuver.IDs2 = (int)reader.GetValueFloat(2);
        maneuver.Mesh = reader.GetValueString(3);

        int command = 0;
        bool const found = MANEUVER_COMMANDS->Lookup(
            maneuver.Name.Data, &command, sizeof(MANEUVER_COMMANDS) / sizeof(MANEUVER_COMMANDS[0]));
        maneuver.CommandID = found ? command : 0;

        maneuver.BehaviorID = BehaviorTypes::GetBehaviorID(maneuver.Name.Data);
        maneuver.GrayMesh = reader.GetValueString(4);

        // The first lookup loads the button montage.
        maneuver.MontageTile = FindButtonMontageTile(std::string(maneuver.Mesh.Data));
        maneuver.GrayMontageTile = FindButtonMontageTile(std::string(maneuver.GrayMesh.Data));
    }

    // Fewer than four lines: the missing buttons get an empty maneuver of no behaviour, which the
    // panel shows as unavailable.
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

    CHUDItem::m_Name = "Maneuvers";
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Maneuvers");
    ClassName = "HUD_Maneuvers";
    m_FormationState = FORMATION_STATE_IDLE;
    m_FormationTarget.Set(nullptr);
    Field_0x3b0 = 0.0f;
    m_FrameButtonCount = 0;                      // Create left 9 here
    m_ThrottleRate = 0.0f;
    m_TrailDistance = DEFAULT_TRAIL_DISTANCE;
    m_TabMeshReset = 1;
}

// Retail: 0x004d7a70
CHUD_Maneuvers::~CHUD_Maneuvers()
{
    // Then the member and base destructors.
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

    // The first four elements (the constructor fills the vector to four).
    Vector const buttonHalf = {0.014f, 0.014f, 0.0f};
    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        char buttonName[0x64];
        sprintf(buttonName, "ManeuverButton%d", i);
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

    // Registered in this order.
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

// Process brake and strafe releases even while the UI blocks other flight commands.
// Retail: 0x004d7f60
bool CHUD_Maneuvers::OnEvent(unsigned msgID)
{
    // Brake key up.
    if (msgID == USER_MANEUVER_BRAKE_REVERSE && HUDCommandRecord()->KeyDown == 0)
    {
        SetPlayerBrakeReverse(false);
        return true;
    }

    // With the pick blocked or the letterbox up only the strafe key-ups get through.
    if (HUDIsMousePickBlocked() || IsLetterboxVisible())
    {
        if (msgID != USER_MANEUVER_SLIDE_EVADE_LEFT && msgID != USER_MANEUVER_SLIDE_EVADE_RIGHT &&
            msgID != USER_MANEUVER_SLIDE_EVADE_UP && msgID != USER_MANEUVER_SLIDE_EVADE_DOWN)
            return false;
        if (HUDCommandRecord()->KeyDown != 0)
            return false;
        SetPlayerStrafeBurst(STRAFE_NONE);
        return true;
    }

    CShip* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return false;
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
        return false;
    int const current = behavior->GetCurrentBehaviorIndex();

    switch (msgID)
    {
    case USER_MANEUVER_TRAIL_CLOSER:
        // Trail closer; the unrounded difference is compared.
        if (current == BEHAVIOR_TRAIL)
        {
            double const closer = (double)m_TrailDistance - TRAIL_DISTANCE_STEP;
            m_TrailDistance = (float)closer;
            if (closer < MIN_TRAIL_DISTANCE)
                m_TrailDistance = MIN_TRAIL_DISTANCE;
            SetPlayerBehaviorDirectionGated(0.0f, 0.0f, m_TrailDistance);
        }
        return true;

    case USER_MANEUVER_TRAIL_FARTHER:
        // Trail farther; clamped only when above MAX_TRAIL_DISTANCE.
        if (current == BEHAVIOR_TRAIL)
        {
            double const farther = TRAIL_DISTANCE_STEP + (double)m_TrailDistance;
            m_TrailDistance = (float)farther;
            if (farther > MAX_TRAIL_DISTANCE)
                m_TrailDistance = MAX_TRAIL_DISTANCE;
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
        // With diagonal_strafe the held keys of both axes combine.
        if (s_DiagonalStrafe)
        {
            SetPlayerStrafeBurst(HeldDiagonalStrafe(msgID, HUDCommandRecord()->KeyDown != 0));
            return true;
        }
        // Key down -- the direction of the key; key up -- the first strafe key still held,
        // else none.
        if (HUDCommandRecord()->KeyDown != 0)
        {
            SetPlayerStrafeBurst((StrafeDir)(msgID - USER_MANEUVER_SLIDE_EVADE));
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_LEFT))
        {
            SetPlayerStrafeBurst(STRAFE_LEFT);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_RIGHT))
        {
            SetPlayerStrafeBurst(STRAFE_RIGHT);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_UP))
        {
            SetPlayerStrafeBurst(STRAFE_UP);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_DOWN))
        {
            SetPlayerStrafeBurst(STRAFE_DOWN);
            return true;
        }
        SetPlayerStrafeBurst(STRAFE_NONE);
        return true;

    case USER_CRUISE:
        SetPlayerCruise(!GetPlayerEngineCruiseActive());
        return true;

    case USER_CANCEL:
    {
        if (NNMainButtonHasActivePanel())
            return false;
        if (!HUDStatusIsRearView() && HUDStatusIsTurretView())
        {
            HUDPostCommand(USER_AUTO_TURRET, 0);
            return true;
        }
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return true;
        // A non-ship player object gives a null CShip, which goes to IsLaunching() as it is.
        CShip* const playerShipNow = PlayerShip(player);
        if (playerShipNow->IsLaunching())
            return true;
        bool cancelled = false;
        int const now = playerShipNow->GetBehaviorInterface()->GetCurrentBehaviorIndex();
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

    case USER_MANEUVER_ENGINEKILL:
        SetPlayerEngageEngine(!GetPlayerEngineIsActive());
        return true;

    case USER_MANEUVER_BRAKE_REVERSE:
        // Key up was handled above; the record is read again here.
        if (HUDCommandRecord()->KeyDown == 0)
        {
            SetPlayerBrakeReverse(false);
            return true;
        }
        SetPlayerBrakeReverse(true);
        return true;

    case USER_INC_THROTTLE:
        m_ThrottleRate = HUDCommandRecord()->KeyDown != 0 ? 1.0f : 0.0f;
        return true;

    case USER_DEC_THROTTLE:
        if (GetPlayerEngineCruiseActive())
            SetPlayerCruise(false);
        m_ThrottleRate = HUDCommandRecord()->KeyDown != 0 ? -1.0f : 0.0f;
        return true;

    case USER_WHEEL:
    {
        // The mouse wheel steps the throttle by 0.2; the unrounded value is clamped.
        int const wheel = GetClientMouseWheel();
        if (wheel < 0)
        {
            double const lower = (double)GetLastPlayerThrottle() -
                                 (double)THROTTLE_WHEEL_STEP;
            float throttle = (float)lower;
            if (lower < 0.0)
                throttle = 0.0f;
            SetPlayerThrottle(throttle);
        }
        else if (wheel > 0)
        {
            double const higher = (double)GetLastPlayerThrottle() +
                                  (double)THROTTLE_WHEEL_STEP;
            float throttle = (float)higher;
            if (higher > 1.0)
                throttle = 1.0f;
            SetPlayerThrottle(throttle);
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
    {
        // The first of the first four maneuvers whose command this is.
        HUDManeuver* const first = m_Maneuvers.data();
        for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
        {
            if (first[i].CommandID == (int)msgID)
            {
                ActivateManeuver(&first[i]);
                return true;
            }
        }
        return true;
    }

    default:
        // Includes USER_MANEUVER_SLIDE_EVADE: registered by Create() but not handled.
        return false;
    }
}

// Apply an accepted formation request without sending another request. Returning false
// lets the ship clear the pending callback.
// Retail: 0x004d9410
bool CHUD_Maneuvers::OnResult(int requestType, int response, int extra)
{
    (void)extra;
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
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr &&
        !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
        // The buttons are set up before the panel is first drawn; otherwise it shows a few
        // frames unset after an undock.
        UpdateButtons();
    }
    CWin3D::UpdateInactive();
}

// Apply held throttle input before deciding whether the bar is visible.
// Retail: 0x004d85c0
void CHUD_Maneuvers::Update()
{
    // Skipped only when the rate compares equal to 0 (NaN goes on).
    if (!(m_ThrottleRate == 0.0f))
    {
        float const last = GetLastPlayerThrottle();
        double const sum =
            GetClientFrameTimeCapped() * (double)m_ThrottleRate + (double)last;
        float throttle = (float)sum;
        if (sum > 1.0)
            throttle = 1.0f;
        if ((double)throttle < 0.0)
            throttle = 0.0f;
        SetPlayerThrottle(throttle);
    }

    if (GetClientMouseCursorDrawFlag() != 0 && GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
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

    // Without the auto-hide option (Applied <= 0.999, or NaN) the bar is drawn as it is.
    if (!((double)FindPerfOption("autohide_maneuver_bar")->Applied > 0.999))
    {
        CWinControl::Draw();
        return;
    }

    // Otherwise only while the mouse ray is over the frame or the tab.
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
intptr_t CHUD_Maneuvers::SetProperty(int msg, uintptr_t control, uintptr_t param3)
{
    // Only WIN_NOTIFY_CLICK is handled; nothing is forwarded to CWinControl.
    (void)param3;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return 0;
    // The behaviour manager is fetched and not used.
    CShip* const ship = PlayerShip(player);
    (void)ship->GetBehaviorInterface();

    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        if (reinterpret_cast<uintptr_t>(m_Buttons[i]) == control)
        {
            ActivateManeuver(&m_Maneuvers.data()[i]);
            return 0;
        }
    }
    return 0;
}

// Evaluate the buttons in a fixed order, then lay them out in INI order.
// Unavailable buttons still take up space.
// Retail: 0x004d88f0
void CHUD_Maneuvers::UpdateButtons()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
    int const current = behavior->GetCurrentBehaviorIndex();
    int const maneuverCount = (int)m_Maneuvers.size();

    int const order[MANEUVER_BUTTON_COUNT] = {0, 2, 1, 3};
    HUDManeuver* lastAvailable = nullptr;
    int shown = 0;
    for (int i = 0; i < MANEUVER_BUTTON_COUNT; ++i)
    {
        int const index = order[i];
        HUDManeuver* const maneuver = &m_Maneuvers.data()[index];
        int const id = maneuver->BehaviorID;
        maneuver->Selected = 0;

        // Keep the active maneuver visible. A disrupted lane also keeps its
        // Dock button so the player can get the disruption warning.
        bool available = true;
        if ((id == BEHAVIOR_NONE || id == BEHAVIOR_DRASTIC_EVADE) && current != id)
        {
            available = false;
        }
        else if (behavior->ExternalPlayerEvaluate(id) == EVAL_UNAVAILABLE)
        {
            if ((maneuver->BehaviorID != BEHAVIOR_DOCK || !IsTargetTradeLaneDisrupted()) &&
                current != maneuver->BehaviorID)
            {
                available = false;
            }
        }

        CWinControl* const button = m_Buttons[index];
        if (available)
        {
            ++shown;
            button->Show();
            lastAvailable = maneuver;
            button->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteGrey), 0);
            bool const currentFlag = maneuver->BehaviorID == current;
            button->SetProperty(WIN_PROP_LIT, currentFlag ? 1u : 0u, 0);

            bool gray = currentFlag;
            if (!gray && !HUDIsMousePickBlocked())
            {
                Vector ray;
                gray = button->HitTest(Win3DGetMouseRay(&ray));
            }
            // The montage tile goes straight into the button's MontageTile.
            if (gray && maneuver->GrayMesh.Length != 0)
            {
                button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->GrayMesh.Data), 0);
                static_cast<CNNButtonControl*>(button)->MontageTile = maneuver->GrayMontageTile;
            }
            else
            {
                button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->Mesh.Data), 0);
                static_cast<CNNButtonControl*>(button)->MontageTile = maneuver->MontageTile;
            }
        }
        else
        {
            // Shown too, gray, and tinted with param3 = 1.
            button->Show();
            button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->GrayMesh.Data), 0);
            static_cast<CNNButtonControl*>(button)->MontageTile = maneuver->GrayMontageTile;
            button->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteGrey), 1);
            ++shown;
        }
    }
    if (lastAvailable != nullptr)
        lastAvailable->Selected = 1;

    SetFrameButtonCount(shown);

    // The visible buttons laid out left to right, 0.04 apart, centred (an even count starts
    // half a step to the right).
    float const start = (shown & 1) != 0 ? 0.0f : MANEUVER_BUTTON_SPACING / 2.0f;
    float x = (float)((double)start -
                                 (double)(shown / 2) * (double)MANEUVER_BUTTON_SPACING);
    for (int i = 0; i < maneuverCount; ++i)
    {
        // m_Buttons[] is walked as far as the vector's size (the constructor keeps at most
        // four lines).
        CWinControl* const button = m_Buttons[i];
        if (!button->HasFlag(WIN3D_VISIBLE))
            continue;
        Vector const pos = {x, 0.1777f, 0.5f};
        button->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
        x = x + MANEUVER_BUTTON_SPACING;
    }

    UpdateTabAndCruise(current);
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

    // The offset of the button the tab sits under (Goto: button 1, Dock: button 2, anything
    // else: button 0), read through WIN_PROP_GET_OFFSET.
    Vector offset = {0.0f, 0.0f, 0.0f};
    CWinControl* anchor = m_Buttons[0];
    if (behaviorID == BEHAVIOR_GOTO)
        anchor = m_Buttons[1];
    else if (behaviorID == BEHAVIOR_DOCK)
        anchor = m_Buttons[2];
    anchor->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);

    if (m_TabMeshReset != 1)
    {
        m_TabMeshReset = 1;
        m_Tab->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(TAB_MESH), 0);
        WinControlHalfExtentsFromMesh(&m_TabHalfExtents, &m_Tab->GetMeshHolder());
    }

    offset.x = offset.x + offset.x;
    offset.y = 0.294f;
    offset.z = -1.0f;
    m_Tab->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);

    // The cruise button is shown either way; away from Goto, FreeFlight and Dock it moves left
    // by 0.032.
    m_CruiseButton->Show();
    if (behaviorID != BEHAVIOR_GOTO && behaviorID != BEHAVIOR_FREE_FLIGHT && behaviorID != BEHAVIOR_DOCK)
        offset.x = offset.x - 0.032f;

    offset.y = 0.297f;
    offset.z = 0.0f;
    m_CruiseButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    m_CruiseButton->SetProperty(WIN_PROP_LIT, GetPlayerEngineCruiseActive() ? 1u : 0u, 0);
}

// Apply the local directive and report the maneuver if a target remains.
// Joining formation first waits for a reply through OnResult.
// Retail: 0x004d8e20
bool CHUD_Maneuvers::RequestManeuver(int behaviorID, bool formationAccepted)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return false;
    // A non-ship player object gives a null CShip, which goes to GetBehaviorInterface() as it
    // is.
    CShip* const ship = PlayerShip(player);
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();

    IDirectiveInfo const info = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, behaviorID);
    bool result = false;

    switch (behaviorID)
    {
    case BEHAVIOR_NONE:
    case BEHAVIOR_FREE_FLIGHT:
    {
        // Free flight with no op, then the steering reset.
        IDirectiveInfo const freeFlight = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FREE_FLIGHT);
        result = behavior->SetCurrentDirective(freeFlight, nullptr);
        ResetPlayerBehaviorDirection();
        break;
    }

    case BEHAVIOR_TRAIL:
    {
        // Trail the ship's target.
        pub::AI::CDirectiveTrailOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.TargetID = target->GetID();
        op.TrailDistance = m_TrailDistance;
        op.Field_0x14 = Field_0x3b0;
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_STRAFE:
    {
        // Strafe past the target.
        pub::AI::CDirectiveStrafeOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.TargetID = target->GetID();
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_FACE:
    {
        // Face the target (FACE_KIND_OBJECT), or a point 10000 ahead (FACE_KIND_POINT).
        pub::AI::CDirectiveFaceOp op;
        IObjRW* const target = ship->GetTarget();
        if (target != nullptr)
        {
            op.TargetID = target->GetID();
            op.Mode = FACE_KIND_OBJECT;
            op.KillEngine = 1;
        }
        else
        {
            Vector point;
            PointAlongShipZ(ship, -FACE_POINT_DISTANCE, &point);
            op.Mode = FACE_KIND_POINT;
            op.TargetID = 0;
            op.KillEngine = 1;
            op.FacePoint = point;
        }
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_GOTO:
    {
        // Go to the target, or to a point 100000 ahead.
        pub::AI::CDirectiveGotoOp op;
        op.FlyThrough = 0;
        IObjRW* const target = ship->GetTarget();
        if (target != nullptr)
        {
            op.GotoKind = GOTO_KIND_OBJECT;
            op.TargetID = (int32_t)target->GetID();
            float radius = 0.0f;
            Vector center;
            target->GetPhysicalRadius(radius, center);
            // GetType()'s result is not tested; the type word starts at 0 and is read either way.
            unsigned type = 0;
            target->GetType(type);
            float factor = 1.0f;
            if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
                factor = SMALL_SHIP_ARRIVAL_RADII;
            else if ((type & (OBJ_GUNBOAT | OBJ_TRANSPORT)) != 0)
                factor = MEDIUM_SHIP_ARRIVAL_RADII;
            else if ((type & (OBJ_CRUISER | OBJ_CAPITAL | OBJ_MINING)) != 0)
                factor = 1.0f;
            else if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
                factor = PLANET_ARRIVAL_RADII;
            else if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                factor = 1.0f;
            double const range = (double)factor * (double)radius;
            op.ArrivalRange = (float)range;
            if (range < MIN_TARGET_ARRIVAL_RANGE)
                op.ArrivalRange = MIN_TARGET_ARRIVAL_RANGE;
            if (type == OBJ_WAYPOINT)
                op.ArrivalRange = WAYPOINT_ARRIVAL_RANGE;
            else if (type == OBJ_TRADELANE_RING)
                op.ArrivalRange = TRADE_LANE_ARRIVAL_RANGE;
        }
        else
        {
            op.GotoKind = GOTO_KIND_POINT;
            op.ArrivalRange = POINT_ARRIVAL_RANGE;
            Vector point;
            PointAlongShipZ(ship, -GOTO_POINT_DISTANCE, &point);
            op.Destination = point;
        }
        result = behavior->SetCurrentDirective(info, &op);
        if (target == nullptr)
            ResetPlayerBehaviorDirection();
        break;
    }

    case BEHAVIOR_FORMATION:
    {
        // Formation.
        if (formationAccepted)
        {
            // The accepted request -- the op is set, the result is not kept.
            pub::AI::CDirectiveFormationOp op;
            behavior->SetCurrentDirective(info, &op);
            break;
        }
        if (m_FormationState == FORMATION_STATE_REQUESTED)
            break;

        // Watch the target (or its formation leader), then ask the player's ship for a
        // formation request (IObjAffect::RequestEvent()) and return at once.
        IObjRW* const target = ship->GetTarget();
        m_FormationTarget.Set(target != nullptr ? static_cast<CWatchable const*>(target) : nullptr);
        if (m_FormationTarget.Target() == nullptr || WatchedObject(m_FormationTarget) == nullptr)
            return true;
        IObjRW* leader = nullptr;
        WatchedObject(m_FormationTarget)->GetFormationLeader(leader);
        if (leader != nullptr)
            m_FormationTarget.Set(static_cast<CWatchable const*>(leader));
        m_FormationState = FORMATION_STATE_REQUESTED;
        if (behavior->GetCurrentBehaviorIndex() == BEHAVIOR_DOCK)
        {
            IDirectiveInfo const undock = MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, behaviorID);
            behavior->SetCurrentDirective(undock, nullptr);
        }
        unsigned const targetID = WatchedObject(m_FormationTarget)->GetID();
        IObjRW* const self = WatchedObject(CHUDItem::m_Target);
        static_cast<IObjAffect*>(self)->RequestEvent(REQUEST_EVENT_FORMATION, &targetID, &FORMATION_REQUEST_SECOND_ID, 0,
                                                static_cast<IObjAffect::CRequestCB*>(this));
        return true;
    }

    case BEHAVIOR_DOCK:
    {
        // Dock with the target.
        pub::AI::CDirectiveDockOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.DockObjectID = target->GetID();
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_CRUISE:
    case BEHAVIOR_LOOT:
        // The directive with no op.
        result = behavior->SetCurrentDirective(info, nullptr);
        break;

    default:
        // Any other id (BEHAVIOR_EVADE among them, from the corkscrew evade key): no directive,
        // only the server call.
        break;
    }

    // With a target, IServer::SetManeuver() on the player's connection with
    // {this panel's object id, the target's id, behaviorID}.
    IObjRW* const target = ship->GetTarget();
    if (target == nullptr)
        return result;

    SetManeuverInfo maneuver;
    maneuver.ShipFrom = WatchedObject(CHUDItem::m_Target)->GetID();
    maneuver.ObjectID = target->GetID();
    maneuver.ManeuverID = (unsigned)behaviorID;
    g_Server->SetManeuver(GetPlayerConnectionID(), maneuver);
    return result;
}

// Buttons and keys share this path. Repeating an active maneuver skips its voice prompt.
// Retail: 0x004d9470
void CHUD_Maneuvers::ActivateManeuver(HUDManeuver* maneuver)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    if (HUDIsMousePickBlocked())
        return;

    if (maneuver->BehaviorID == BEHAVIOR_NONE)
    {
        RequestManeuver(BEHAVIOR_NONE, false);
        QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
        return;
    }

    IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
    int const current = behavior->GetCurrentBehaviorIndex();
    int const id = maneuver->BehaviorID;
    if (current == id)
    {
        // The running maneuver again -- re-sent unless it is none / free flight.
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
            Field_0x3b0 = 0.0f;
        }
        return;
    }

    // Refused -- a dock at a trade-lane ring with its shield down says why.
    if (maneuver->BehaviorID == BEHAVIOR_DOCK && IsTargetTradeLaneDisrupted())
        QueueManeuverVoice(MANEUVER_VOICE_TRADE_LANE_DISRUPTED);
}

// Choose the frame mesh and resize its hit box. A count of -1 asks for available maneuvers.
// Retail: 0x004d95b0
void CHUD_Maneuvers::SetFrameButtonCount(int count)
{
    if (count == -1)
    {
        // Count the maneuvers the manager does not refuse.
        count = 0;
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;
        IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
        int const maneuverCount = (int)m_Maneuvers.size();
        for (int i = 0; i < maneuverCount; ++i)
        {
            int const id = m_Maneuvers[i].BehaviorID;
            if (id != BEHAVIOR_NONE && behavior->ExternalPlayerEvaluate(id) != EVAL_UNAVAILABLE)
                ++count;
        }
    }

    if (m_FrameButtonCount == count)
        return;
    m_FrameButtonCount = count;
    if (count > MAX_FRAME_BUTTON_COUNT)
        m_FrameButtonCount = MAX_FRAME_BUTTON_COUNT;
    m_Frame->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(FRAME_MESHES[m_FrameButtonCount]), 0);
    WinControlHalfExtentsFromMesh(&m_FrameHalfExtents, &m_Frame->GetMeshHolder());

    // The frame box grows (x1.1, y2.5); this window's own box and hit offset are fixed.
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
    CShip* const ship = PlayerShip(player);
    if (ship == nullptr)
        return false;
    IObjRW* const target = ship->GetTarget();
    if (target == nullptr)
        return false;
    unsigned type = 0;
    if (target->GetType(type) != 0)
        return false;
    // A trade-lane ring.
    if ((type & OBJ_TRADELANE_RING) == 0)
        return false;
    CObject const* const object = target->Cobject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return false;
    float maxShield = 0.0f;
    float curShield = 0.0f;
    HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(object)), &maxShield,
                             &curShield, nullptr);
    // True when the shield is at or below zero (or NaN).
    return !((double)curShield > 0.0);
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Maneuvers> s_HUDManeuversFactory("Maneuvers");
} // namespace
