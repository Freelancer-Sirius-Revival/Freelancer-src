// The gauge window (HUD_Core): the power / shield / hull chip bars and the speed and thrust
// read-outs under the crosshair, and the shield hit point helper other HUD elements share.
//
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
#include "Core/Widescreen.h"   // decomp-only (widescreen)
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

#include <math.h>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "HUD_Status.h"


// ---------------------------------------------------------------------------------------------
// Shield sampler
// ---------------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    // HUDSampleShieldHitPoints() is its only reader.
    unsigned const SHIELDLESS_SHIP_ID = CreateID("Ku07_02");

    // The chips of one gauge.
    int const GAUGE_CHIP_COUNT = 16;
    // The gauges' rows, in lines of a 768-line display.
    float const POWER_GAUGE_DESIGN_Y = 735.0f;
    float const SHIELD_GAUGE_DESIGN_Y = 745.0f;
    float const HULL_GAUGE_DESIGN_Y = 755.0f;
    // A forward speed above MIN_ROUNDED_SPEED and below 1 is shown as 1; a reverse speed below
    // -MIN_ROUNDED_REVERSE_SPEED and above -1 as -1.
    float const MIN_ROUNDED_SPEED = 1.0e-5f;
    double const MIN_ROUNDED_REVERSE_SPEED = 1.0e-5;
    // Thrust percentages below this are shown red.
    int const LOW_THRUST_PERCENT = 25;
    // m_LastVelocity / m_LastThrust before the first reading is shown.
    int const NO_SHOWN_SPEED = -999;
    int const NO_SHOWN_THRUST = -1;
} // namespace

// Sum shield capacity and remaining hit points above the offline threshold.
// The optional active flag is only set, never cleared, so it must start false.
// Retail: 0x004d4b50
void HUDSampleShieldHitPoints(CEqObj* object, float* outMax, float* outCur, bool* outAnyActive)
{
    *outMax = 0.0f;
    *outCur = 0.0f;
    if (object->GetID() == SHIELDLESS_SHIP_ID)
    {
        return;
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    CEquip* item = object->GetEquipManager().Traverse(walk);
    while (item != nullptr)
    {
        CEShield* const shield = CEShield::Cast(item);
        if (shield != nullptr)
        {
            // The floor is truncated to an integer and stored back as a float. The product of
            // two floats is exact in a double.
            float const cap = shield->GetMaxHitPoints();
            int const floorInt = (int)((double)shield->GetOfflineThreshold() *
                                                  (double)cap);
            float const floor = (float)floorInt;

            // A difference that is >= 0 or unordered is kept; anything below 0 becomes 0.
            double spare = (double)cap - (double)floor;
            if (spare < 0.0)
            {
                spare = 0.0;
            }
            *outMax = (float)(spare + (double)(*outMax));

            if (shield->IsActive() && outAnyActive != nullptr)
            {
                *outAnyActive = true;
            }

            if (shield->IsFunctioning())
            {
                double left = (double)shield->GetHitPoints() -
                              (double)floor;
                if (left < 0.0)
                {
                    left = 0.0;
                }
                *outCur = (float)(left + (double)(*outCur));
            }
        }
        item = object->GetEquipManager().Traverse(walk);
    }
}

// ---------------------------------------------------------------------------------------------
// Panel singletons
// ---------------------------------------------------------------------------------------------

CHUDTarget* g_HUDTargetPanel = nullptr;

// ---------------------------------------------------------------------------------------------
// CHUD_Core
// ---------------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The keys of [Gauges]. s_ChipStep is the product of 0.08544921875 and 0.125 (the second a
    // power of two, so the product is exact).
    double s_ChipHalfHeight = 0.005208333333333333;
    double s_ChipStep = 0.01068115234375;
    double s_ChipFill = 0.8;
    int s_SpeedTextMax = 99999;
    float s_CruiseSpeedTextCap = 99999.0f;
    // The bar colours DrawBars gets (D3DCOLOR 0xAARRGGBB).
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
                          "Display dashes "
                          "above this speed."),
        DecompExtended::Float("Gauges", "cruise_speed_text_cap", &s_CruiseSpeedTextCap, 99999.0f,
                            DecompExtended::SIDE_CLIENT, "m/s",
                            "Cap the displayed forward speed during "
                            "cruise. The ship's actual speed is unchanged.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_GaugeKeysRegistration(GAUGE_KEYS);

    // DrawBars() constants.
    double const HALF = 0.5;
    double const DESIGN_LINE_TO_SCREEN = 0.0013020833333333333;

    // The screen-quad list key DrawBars() flushes; nothing changes it. -1 is ScreenQuadFlush()'s
    // "current list" key, so the flush takes the container of the current material key, the
    // one the chips were just queued on.
    unsigned long s_HUDCoreListKey = 0xffffffff;

    // The shield's hit points over its maximum, at most 1; 0 without a shield.
    float ShieldRatio(CBase* base)
    {
        float shieldMax = 0.0f;
        float shieldCur = 0.0f;
        if (base != nullptr && base->Cobject() != nullptr &&
            IsObjectClass(base->Cobject(), CObject::CLASS_EQ_OBJ))
        {
            HUDSampleShieldHitPoints(static_cast<CEqObj*>(base->Cobject()), &shieldMax, &shieldCur,
                                     nullptr);
        }
        if (!(shieldMax > 0.0f))
        {
            return 0.0f;
        }
        double const quotient = (double)shieldCur / (double)shieldMax;
        return quotient > 1.0 ? 1.0f : (float)quotient;
    }

    // The speed to display: along the ship's forward axis (orientation column 2), capped at
    // s_CruiseSpeedTextCap in cruise, or the tradelane speed in a lane. A small speed is moved
    // away from 0 to +-1.
    int DisplayedSpeed(CShip* ship)
    {
        float speed = 0.0f;
        if (ship->IsUsingTradelane())
        {
            speed = ship->GetTradelaneSpeed();
        }
        else
        {
            float const axisX = ship->GetOrientation().e[0][2];
            float const axisY = ship->GetOrientation().e[1][2];
            float const axisZ = ship->GetOrientation().e[2][2];
            Vector const velocity = ship->GetVelocity();
            double dot = (double)axisZ * (double)velocity.z +
                         (double)axisY * (double)velocity.y;
            dot += (double)axisX * (double)velocity.x;
            speed = (float)(-dot);
            if (ship->IsCruiseActive() && speed > s_CruiseSpeedTextCap)
            {
                return (int)s_CruiseSpeedTextCap;
            }
        }

        if (speed > MIN_ROUNDED_SPEED && speed < 1.0f)
        {
            return 1;
        }
        if ((double)speed < -MIN_ROUNDED_REVERSE_SPEED && speed > -1.0f)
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
    // Create(nullptr, nullptr) is a direct (non-virtual) call.
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Core");
    ClassName = "HUD_Core";
}

// Retail: 0x004d4f20
CHUD_Core::~CHUD_Core()
{
    // Only the base destructors.
}

// Retail: 0x004d4fa0
bool CHUD_Core::Create(CWin3D* newParent, void* data)
{
    SetMesh("Interface\\hud\\HUD_guagewindow.cmp", 0);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const backgroundPos = {0.005f, -0.365f, -1.0f};
    m_NumberBoxes = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                        "Background2", "Interface\\hud\\HUD_numberboxes.cmp",
                                        &backgroundPos, nullptr, &zero, &zero);

    Vector const barHalf = {0.085f, 0.0055f, 0.0f};

    Vector const healthPos = {0.005f, -0.376f, -1.0f};
    m_HealthBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "HealthBar", "Interface\\hud\\HUD_hullgauge.3db", &healthPos,
                                      nullptr, &barHalf, &zero);
    m_HealthBar->SetProperty(WIN_PROP_TOOL_TIP, IDS_TIP_PLAYER_SHIP_HULL_HEALTH, 0);

    Vector const shieldPos = {0.005f, -0.366f, -1.0f};
    m_ShieldBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                      "ShieldBar", "Interface\\hud\\HUD_shieldgauge.3db",
                                      &shieldPos, nullptr, &barHalf, &zero);
    m_ShieldBar->SetProperty(WIN_PROP_TOOL_TIP, IDS_TIP_PLAYER_SHIELD_STATUS, 0);

    Vector const powerPos = {0.005f, -0.355f, -1.0f};
    m_PowerBar = CreateStaticControl(STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER,
                                     "PowerBar", "Interface\\hud\\HUD_energygauge.3db", &powerPos,
                                     nullptr, &barHalf, &zero);
    m_PowerBar->SetProperty(WIN_PROP_TOOL_TIP, IDS_TIP_AVAILABLE_POWER, 0);

    Vector const velocityPos = {0.108f, 0.008f, 0.0f};
    m_VelocityText = CreateTextControl("VelocityText", "Normal", &velocityPos, nullptr, 0.056f,
                                       0.03f, 1.0f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                       TEXT_ANCHOR_TOP_LEFT);

    Vector const thrustPos = {-0.16f, 0.008f, 0.0f};
    m_ThrustText = CreateTextControl("ThrustText", "Normal", &thrustPos, nullptr, 0.056f, 0.03f,
                                     1.0f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                     TEXT_ANCHOR_TOP_LEFT);

    HalfExtents = {0.1f, 0.02f, 0.0f};
    m_HitOffset = {0.005f, 0.0f, 0.0f};

    RegisterEvent(USER_MINIMIZE_HUD);

    SetOffset(0.005f, -0.365f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Open both panels when both are closed. Otherwise close only the open panels.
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
    bool const statusOpen = status->GetExpanded();
    if (!statusOpen && !target->GetExpanded())
    {
        // Both closed -- both open, the target panel read again from g_HUDTargetPanel.
        static_cast<CEventHandler*>(status)->OnEvent(USER_MINIMIZE_HUD);
        static_cast<CEventHandler*>(g_HUDTargetPanel)->OnEvent(USER_MINIMIZE_HUD);
        NNMainButtonOnModalOpen();
        return true;
    }

    // Close whichever is open (the target flag read after the status panel has handled the
    // command, from g_HUDTargetPanel again when the status panel was open).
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

// Draw up to sixteen chips at a Y coordinate measured on a 768-line display.
// An exact fill boundary still submits the next chip with zero width.
// Retail: 0x004d5410
void CHUD_Core::DrawBars(float designY, unsigned long color, float ratio)
{
    // The surface size is read as signed.
    int const surfaceWidth = (int)g_RenderSurfaceWidth;
    int const surfaceHeight = (int)g_RenderSurfaceHeight;

    float const halfThickness =
        (float)((double)surfaceHeight * s_ChipHalfHeight);
    // Decomp-only Hor+: the bars keep their 4:3 size (height-scaled) and stay centred on the
    // full surface below (the original takes the segment width from the surface width itself).
    int const segmentWidth = (int)(WidescreenEquivalentSurfaceWidth() * s_ChipStep);
    int const spanInt = segmentWidth << 4;  // GAUGE_CHIP_COUNT steps
    double const segmentWidthD = (double)segmentWidth;
    float const firstChip = (float)(segmentWidthD * s_ChipFill);
    float const span = (float)spanInt;
    float const halfSpan = (float)((double)spanInt * HALF);

    // SCREEN_QUAD_DEFAULT_FRAME is the constant {no texture, UV 0,0,1,1} descriptor.
    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("core_bars"));
    ScreenQuadBeginBatchFrame(&SCREEN_QUAD_DEFAULT_FRAME, SCREEN_QUAD_BLEND_OPAQUE, false);

    float left = (float)(
        ((double)(surfaceWidth / 2) - (double)halfSpan) +
        segmentWidthD * HALF);
    float const y0 = (float)((double)designY * DESIGN_LINE_TO_SCREEN *
                                        (double)surfaceHeight);
    float right = (float)((double)left + (double)firstChip);
    float const y1 = (float)((double)halfThickness * 2.0 +
                                        (double)y0);
    float const fillEnd = (float)(
        (double)span * (double)ratio + (double)left);

    if (right > fillEnd)
    {
        right = fillEnd;
    }

    // One record per chip, with no test of its extents: {old left, y0, right, y1, 1.0f, 1.0f,
    // 0, 0, 1, 1, the colour}.
    float const step = (float)segmentWidth;
    int chip = 0;
    do
    {
        float const chipLeft = left;
        double const nextLeft = (double)step + (double)left;
        left = (float)nextLeft;
        ScreenQuadRecord record;
        record.x0 = chipLeft;
        record.y0 = y0;
        record.x1 = right;
        record.y1 = y1;
        record.z = 1.0f;
        record.rhw = 1.0f;
        record.u0 = SCREEN_QUAD_DEFAULT_FRAME.U0;
        record.v0 = SCREEN_QUAD_DEFAULT_FRAME.V0;
        record.u1 = SCREEN_QUAD_DEFAULT_FRAME.U1;
        record.v1 = SCREEN_QUAD_DEFAULT_FRAME.V1;
        record.ColorBits = color;
        ScreenQuadAppendRecord(record);
        // Only a strictly greater (ordered) next left edge ends the row.
        if (nextLeft > (double)fillEnd)
        {
            break;
        }
        double const nextRight = (double)step + (double)right;
        right = (float)nextRight;
        if (nextRight > (double)fillEnd)
        {
            right = fillEnd;
        }
        ++chip;
    } while (chip < GAUGE_CHIP_COUNT);

    // ZFUNC saved, forced to D3DCMP_ALWAYS around the flush and put back, whatever
    // GetRenderState() returned. The saved value starts at 0 for a failed call.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved = 0;
    pipe->GetRenderState(D3DRS_ZFUNC, &saved);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ScreenQuadFlush(pipe, s_HUDCoreListKey);
    pipe->SetRenderState(D3DRS_ZFUNC, saved);
}

// Draw the gauges each frame and rebuild the speed and thrust text only on integer changes.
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
    if (GetClientMouseCursorDrawFlag() == 0)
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
    CShip* const ship = static_cast<CShip*>(object);

    // Power; divides when GetMaxPower() is above 0 or NaN.
    float powerRatio = 0.0f;
    if (!(ship->GetMaxPower() <= 0.0f))
    {
        powerRatio = (float)((double)ship->GetPower() /
                                        (double)ship->GetMaxPower());
    }
    DrawBars(POWER_GAUGE_DESIGN_Y, s_PowerBarColour, powerRatio);

    // Shield, through the IObjInspectImpl's CBase object.
    CBase* const base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(player));
    DrawBars(SHIELD_GAUGE_DESIGN_Y, s_ShieldBarColour, ShieldRatio(base));

    // Hull.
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
    float const hull = static_cast<CSimple*>(hullObject)->GetRelativeHealth();
    DrawBars(HULL_GAUGE_DESIGN_Y, s_HullBarColour, hull);

    // Speed.
    int const speed = DisplayedSpeed(ship);
    char text[32];
    if (m_LastVelocity != speed)
    {
        m_LastVelocity = speed;
        if (speed > s_SpeedTextMax)
        {
            m_VelocityText->SetProperty(TEXT_PROP_SET_IDS, IDS_VELOCITY_DASHES, 0);
        }
        else
        {
            sprintf(text, "%d", speed);
            // text is used as a printf format by the NumberString child.
            m_VelocityText->SetNumberText(text);
        }
    }

    // Thrust percentage.
    double thrustRatio = 0.0;
    if (!(ship->GetMaxThrustPower() <= 0.0f))
    {
        thrustRatio = (double)ship->GetThrustPower() / (double)ship->GetMaxThrustPower();
    }
    int const thrust = (int)(thrustRatio * 100.0);
    if (m_LastThrust != thrust)
    {
        m_LastThrust = thrust;
        if (thrust < LOW_THRUST_PERCENT)
        {
            m_ThrustText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), 1);
        }
        else
        {
            m_ThrustText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteCyan), 1);
        }
        sprintf(text, "%d%%%%", thrust);
        // "NN%%" prints as "NN%" through the NumberString's own printf.
        m_ThrustText->SetNumberText(text);
    }

    m_VelocityText->Draw();
    m_ThrustText->Draw();
    PostDraw();
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Core> s_HUDCoreFactory("Core");
} // namespace
