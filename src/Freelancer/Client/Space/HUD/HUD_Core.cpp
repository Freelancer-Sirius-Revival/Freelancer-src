// The gauges under the crosshair: power, shield, hull, speed and thrust.
// The class is declared in HUD_Core.h; the player-status panel (HUD_Status) is in HUD_Status.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#include "HUD_Core.h"
#include "Decomp/BitCast.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Common/EShield.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"   // decomp-only
#include "Interface/EventHandler.h"
#include "HUDTargetableObjects.h"
#include "WeaponGroups.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <math.h>
#include <cstdio>
#include <cstring>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "HUD_Status.h"


// Constants local to this file.
namespace
{
    // The shield of this ship is not shown.
    const unsigned SHIELDLESS_SHIP_ID = CreateID("Ku07_02");

    const int GAUGE_CHIP_COUNT = 16;
    const float POWER_GAUGE_DESIGN_Y = 735.0f;
    const float SHIELD_GAUGE_DESIGN_Y = 745.0f;
    const float HULL_GAUGE_DESIGN_Y = 755.0f;
    // So that a ship that still moves does not show 0.
    const float MIN_ROUNDED_SPEED = 1.0e-5f;
    const double MIN_ROUNDED_REVERSE_SPEED = 1.0e-5;
    const int LOW_THRUST_PERCENT = 25;
    // Nothing shown yet.
    const int NO_SHOWN_SPEED = -999;
    const int NO_SHOWN_THRUST = -1;
} // namespace

// Retail: 0x004d4b50
void HUDSampleShieldHitPoints(const CEqObj* object, float* outMax, float* outCur, bool* outAnyActive)
{
    *outMax = 0.0f;
    *outCur = 0.0f;
    if (object->GetID() == SHIELDLESS_SHIP_ID)
    {
        return;
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    while (const CEquip* item = object->GetEquipManager().Traverse(walk))
    {
        const CEShield* const shield = CEShield::Cast(item);
        if (shield != nullptr)
        {
            const float cap = shield->GetMaxHitPoints();
            const float floor = (float)(int)((double)shield->GetOfflineThreshold() * cap);
            *outMax += std::max<float>(cap - floor, 0.0f);

            if (shield->IsActive() && outAnyActive != nullptr)
            {
                *outAnyActive = true;
            }

            if (shield->IsFunctioning())
            {
                *outCur += std::max<float>(shield->GetHitPoints() - floor, 0.0f);
            }
        }
    }
}

CHUDTarget* g_HUDTargetPanel = nullptr;

// Helpers local to this file.
namespace
{
    // The first two are fractions of the screen, s_ChipFill is the part of a step that is filled.
    double s_ChipHalfHeight = 0.005208333333333333;
    double s_ChipStep = 0.01068115234375;
    double s_ChipFill = 0.8;
    int s_SpeedTextMax = 99999;
    float s_CruiseSpeedTextCap = 99999.0f;
    unsigned long s_PowerBarColour = 0xffa7a15e;
    unsigned long s_ShieldBarColour = 0xff3e3db5;
    unsigned long s_HullBarColour = 0xff782a33;

    const DecompExtended::Key GAUGE_KEYS[] = {
        DecompExtended::Colour("Gauges", "power_colour", &s_PowerBarColour,
                             DecompExtended::Rgba(167, 161, 94, 255), DecompExtended::COLOUR_BGRA,
                             DecompExtended::SIDE_CLIENT, "Colour of the power (energy) gauge."),
        DecompExtended::Colour("Gauges", "shield_colour", &s_ShieldBarColour,
                             DecompExtended::Rgba(62, 61, 181, 255), DecompExtended::COLOUR_BGRA,
                             DecompExtended::SIDE_CLIENT, "Colour of the shield gauge."),
        DecompExtended::Colour("Gauges", "hull_colour", &s_HullBarColour,
                             DecompExtended::Rgba(120, 42, 51, 255), DecompExtended::COLOUR_BGRA,
                             DecompExtended::SIDE_CLIENT, "Colour of the hull gauge."),
        DecompExtended::Double("Gauges", "chip_half_height", &s_ChipHalfHeight,
                             0.005208333333333333, DecompExtended::SIDE_CLIENT,
                             "screen heights",
                             "Half the height of the power, shield and hull gauge chips.")
            .Range(0.0, 1.0),
        DecompExtended::Double("Gauges", "chip_step", &s_ChipStep, 0.01068115234375,
                             DecompExtended::SIDE_CLIENT, "4:3 screen widths",
                             "Distance from one gauge chip to the next; a gauge is 16 steps "
                             "long.")
            .Range(0.0, 1.0),
        DecompExtended::Double("Gauges", "chip_fill", &s_ChipFill, 0.8, DecompExtended::SIDE_CLIENT,
                             "steps",
                             "Width of a gauge chip as a fraction of the step; 1 leaves no gap.")
            .AtLeast(0.0),
        DecompExtended::Int("Gauges", "speed_text_max", &s_SpeedTextMax, 99999,
                          DecompExtended::SIDE_CLIENT, "m/s",
                          "Display dashes above this speed. Original: 999."),
        DecompExtended::Float("Gauges", "cruise_speed_text_cap", &s_CruiseSpeedTextCap, 99999.0f,
                            DecompExtended::SIDE_CLIENT, "m/s",
                            "Highest speed shown during cruise; a faster ship shows this value. "
                            "Original: 300.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_GaugeKeysRegistration(GAUGE_KEYS);

    const double DESIGN_LINE_TO_SCREEN = 0.0013020833333333333;

    // -1: the list of the current material key.
    unsigned long s_HUDCoreListKey = 0xffffffff;

    // At most 1. 0 without a shield.
    float ShieldRatio(const CBase* base)
    {
        float shieldMax = 0.0f;
        float shieldCur = 0.0f;
        if (base != nullptr && base->Cobject() != nullptr &&
            IsObjectClass(base->Cobject(), CObject::CLASS_EQ_OBJ))
        {
            HUDSampleShieldHitPoints(static_cast<CEqObj*>(base->Cobject()), &shieldMax, &shieldCur,
                                     nullptr);
        }
        if (shieldMax <= 0.0f)
        {
            return 0.0f;
        }
        return std::min<float>(shieldCur / shieldMax, 1.0f);
    }

    // Speed along the forward axis of the ship, or in the trade lane. A speed between 0 and 1 is
    // shown as 1.
    int DisplayedSpeed(const CShip* ship)
    {
        float speed = 0.0f;
        if (ship->IsUsingTradelane())
        {
            speed = ship->GetTradelaneSpeed();
        }
        else
        {
            const Vector axis = GetMatrixColumn(ship->GetOrientation(), 2);
            const Vector velocity = ship->GetVelocity();
            speed = (float)-((double)axis.z * velocity.z + (double)axis.y * velocity.y +
                             (double)axis.x * velocity.x);
            if (ship->IsCruiseActive() && speed > s_CruiseSpeedTextCap)
            {
                return (int)s_CruiseSpeedTextCap;
            }
        }

        if (speed > MIN_ROUNDED_SPEED && speed < 1.0f)
        {
            return 1;
        }
        if (speed < -MIN_ROUNDED_REVERSE_SPEED && speed > -1.0f)
        {
            return -1;
        }
        return (int)speed;
    }
} // namespace

// Retail: 0x004d4db0
CHUD_Core::CHUD_Core(INIReader& /*reader*/)
    : m_HealthBar(nullptr)
    , m_ShieldBar(nullptr)
    , m_PowerBar(nullptr)
    , m_VelocityText(nullptr)
    , m_ThrustText(nullptr)
    , m_LastVelocity(NO_SHOWN_SPEED)
    , m_LastThrust(NO_SHOWN_THRUST)
    , m_NumberBoxes(nullptr)
{
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Core");
    ClassName = "HUD_Core";
}

// Retail: 0x004d4f20
CHUD_Core::~CHUD_Core()
{
}

// Retail: 0x004d4fa0
bool CHUD_Core::Create(CWin3D* newParent, void* data)
{
    SetMesh("Interface\\hud\\HUD_guagewindow.cmp", 0);

    const Vector zero = {0.0f, 0.0f, 0.0f};

    const Vector backgroundPos = {0.005f, -0.365f, -1.0f};
    m_NumberBoxes = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                        "Background2", "Interface\\hud\\HUD_numberboxes.cmp",
                                        &backgroundPos, nullptr, &zero, &zero);

    const Vector barHalf = {0.085f, 0.0055f, 0.0f};

    const Vector healthPos = {0.005f, -0.376f, -1.0f};
    m_HealthBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "HealthBar", "Interface\\hud\\HUD_hullgauge.3db", &healthPos,
                                      nullptr, &barHalf, &zero);
    m_HealthBar->SetToolTipIDs(IDS_TIP_PLAYER_SHIP_HULL_HEALTH);

    const Vector shieldPos = {0.005f, -0.366f, -1.0f};
    m_ShieldBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "ShieldBar", "Interface\\hud\\HUD_shieldgauge.3db",
                                      &shieldPos, nullptr, &barHalf, &zero);
    m_ShieldBar->SetToolTipIDs(IDS_TIP_PLAYER_SHIELD_STATUS);

    const Vector powerPos = {0.005f, -0.355f, -1.0f};
    m_PowerBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                     "PowerBar", "Interface\\hud\\HUD_energygauge.3db", &powerPos,
                                     nullptr, &barHalf, &zero);
    m_PowerBar->SetToolTipIDs(IDS_TIP_AVAILABLE_POWER);

    const Vector velocityPos = {0.108f, 0.008f, 0.0f};
    m_VelocityText = CreateTextControl("VelocityText", "Normal", &velocityPos, nullptr, 0.056f,
                                       0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                       TEXT_ANCHOR_TOP_LEFT);

    const Vector thrustPos = {-0.16f, 0.008f, 0.0f};
    m_ThrustText = CreateTextControl("ThrustText", "Normal", &thrustPos, nullptr, 0.056f, 0.03f,
                                     NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    HalfExtents = {0.1f, 0.02f, 0.0f};
    m_HitOffset = {0.005f, 0.0f, 0.0f};

    RegisterEvent(USER_MINIMIZE_HUD);

    SetOffset(0.005f, -0.365f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Opens the status panel and the target panel, or closes those that are open.
// Retail: 0x004d5370
bool CHUD_Core::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    if (msgID != USER_MINIMIZE_HUD)
    {
        return false;
    }

    CHUD_Status* const status = GetHUDStatus();
    CHUDTargetBase* target = g_HUDTargetPanel;
    const bool statusOpen = status->GetExpanded();
    if (!statusOpen && !target->GetExpanded())
    {
        static_cast<CEventHandler*>(status)->OnEvent(USER_MINIMIZE_HUD);
        static_cast<CEventHandler*>(g_HUDTargetPanel)->OnEvent(USER_MINIMIZE_HUD);
        NNMainButtonOnModalOpen();
        return true;
    }

    if (statusOpen)
    {
        static_cast<CEventHandler*>(status)->OnEvent(USER_MINIMIZE_HUD);
        target = g_HUDTargetPanel;
    }
    if (target->GetExpanded())
    {
        static_cast<CEventHandler*>(target)->OnEvent(USER_MINIMIZE_HUD);
    }
    NNMainButtonOnModalOpen();
    return true;
}

// Draws a row of chips that is filled up to ratio. designY is a line of a 768-line display.
// Retail: 0x004d5410
void CHUD_Core::DrawBars(float designY, unsigned long color, float ratio)
{
    const int surfaceWidth = (int)g_RenderSurfaceWidth;
    const int surfaceHeight = (int)g_RenderSurfaceHeight;

    const float thickness = (float)(surfaceHeight * s_ChipHalfHeight * 2.0);
    // Decomp-only: the bars keep the size of a 4:3 screen in the middle of a wide screen.
    // Freelancer 1.1 uses the full width.
    const int segmentWidth = (int)(WidescreenEquivalentSurfaceWidth() * s_ChipStep);
    const float chipWidth = (float)(segmentWidth * s_ChipFill);
    const float span = (float)(segmentWidth * GAUGE_CHIP_COUNT);

    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("core_bars"));
    ScreenQuadBeginBatchFrame(&SCREEN_QUAD_DEFAULT_FRAME, SCREEN_QUAD_BLEND_OPAQUE, false);

    float left = surfaceWidth / 2 - span * 0.5f + segmentWidth * 0.5f;
    const float y0 = (float)(designY * DESIGN_LINE_TO_SCREEN * surfaceHeight);
    const float y1 = y0 + thickness;
    const float fillEnd = left + span * ratio;

    for (int chip = 0; chip < GAUGE_CHIP_COUNT; ++chip)
    {
        ScreenQuadRecord record;
        record.x0 = left;
        record.y0 = y0;
        record.x1 = std::min<float>(left + chipWidth, fillEnd);
        record.y1 = y1;
        record.z = 1.0f;
        record.rhw = 1.0f;
        record.u0 = SCREEN_QUAD_DEFAULT_FRAME.U0;
        record.v0 = SCREEN_QUAD_DEFAULT_FRAME.V0;
        record.u1 = SCREEN_QUAD_DEFAULT_FRAME.U1;
        record.v1 = SCREEN_QUAD_DEFAULT_FRAME.V1;
        record.ColorBits = color;
        ScreenQuadAppendRecord(record);
        left += segmentWidth;
        if (left > fillEnd)
        {
            break;
        }
    }

    // Always visible, also behind other parts of the interface.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved = 0;
    pipe->GetRenderState(D3DRS_ZFUNC, &saved);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ScreenQuadFlush(pipe, s_HUDCoreListKey);
    pipe->SetRenderState(D3DRS_ZFUNC, saved);
}

// The texts are set only when the shown number changes.
// Retail: 0x004d56d0
void CHUD_Core::Draw()
{
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    if (!GetClientMouseCursorDrawFlag())
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    m_NumberBoxes->Draw();
    DrawStaticMesh();

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject());
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    const CShip* const ship = static_cast<CShip*>(object);

    float powerRatio = 0.0f;
    if (ship->GetMaxPower() > 0.0f)
    {
        powerRatio = ship->GetPower() / ship->GetMaxPower();
    }
    DrawBars(POWER_GAUGE_DESIGN_Y, s_PowerBarColour, powerRatio);

    const CBase* const base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(player));
    DrawBars(SHIELD_GAUGE_DESIGN_Y, s_ShieldBarColour, ShieldRatio(base));

    if (base == nullptr)
    {
        return;
    }
    CObject* const hullObject = base->Cobject();
    if (hullObject == nullptr)
    {
        return;
    }
    if (!IsObjectClass(hullObject, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    const float hull = (float)static_cast<CSimple*>(hullObject)->GetRelativeHealth();
    DrawBars(HULL_GAUGE_DESIGN_Y, s_HullBarColour, hull);

    const int speed = DisplayedSpeed(ship);
    char text[32];
    if (m_LastVelocity != speed)
    {
        m_LastVelocity = speed;
        if (speed > s_SpeedTextMax)
        {
            m_VelocityText->SetTextIDs(IDS_VELOCITY_DASHES);
        }
        else
        {
            sprintf(text, "%d", speed);
            // The control uses this text as a printf format.
            m_VelocityText->SetNumberText(text);
        }
    }

    double thrustRatio = 0.0;
    if (ship->GetMaxThrustPower() > 0.0f)
    {
        thrustRatio = (double)ship->GetThrustPower() / ship->GetMaxThrustPower();
    }
    const int thrust = (int)(thrustRatio * 100.0);
    if (m_LastThrust != thrust)
    {
        m_LastThrust = thrust;
        if (thrust < LOW_THRUST_PERCENT)
        {
            m_ThrustText->SetColourOverride(g_NNPaletteRed, true);
        }
        else
        {
            m_ThrustText->SetColourOverride(g_NNPaletteCyan, true);
        }
        sprintf(text, "%d%%%%", thrust);
        // The control uses this text as a printf format, so "%%" becomes "%".
        m_ThrustText->SetNumberText(text);
    }

    m_VelocityText->Draw();
    m_ThrustText->Draw();
    PostDraw();
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Core> s_HUDCoreFactory("Core");
} // namespace
