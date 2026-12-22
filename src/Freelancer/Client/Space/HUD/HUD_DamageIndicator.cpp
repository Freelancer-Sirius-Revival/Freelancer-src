// The damage indicator element: four edge sprites that flash on the side of the screen a hit
// came from.
//
// The class is declared in HUD_DamageIndicator.h.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#include "HUD_DamageIndicator.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Interface/Win3D.h"
#include "Math/Math3D.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "RendComp/RendComp.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <math.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The live indicator.
    CHUD_DamageIndicator* s_HUDDamageIndicator = nullptr;

    char const DAMAGE_BOTTOM_MESH[] = "interface\\hud\\HUD_damagebottom.3db";

    // The keys of [DamageIndicator]. s_FlashSeconds is both the flash a hit adds and Draw()'s
    // divisor.
    float s_FlashSeconds = 0.7f;
    float s_MaxAlpha = 0.8f;

    const DecompExtended::Key DAMAGE_INDICATOR_KEYS[] = {
        DecompExtended::Float("DamageIndicator", "fade_time", &s_FlashSeconds, 0.7f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Time a hit arrow takes to fade out. A hit adds this much flash, up "
                            "to 1 s in all.")
            .Range(0.01, 1000.0),
        DecompExtended::Float("DamageIndicator", "max_alpha", &s_MaxAlpha, 0.8f,
                            DecompExtended::SIDE_CLIENT, "fraction",
                            "Highest opacity of a hit arrow.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_DamageIndicatorKeysRegistration(DAMAGE_INDICATOR_KEYS);

    float const FLASH_AHEAD = 0.35f;    // FlashTowards()' straight-ahead bonus
    float const FLASH_MAX = 1.0f;
    float const QUADRANT_TURN = PI_FLOAT / 8.0f;

    void AddFlash(float& flash, float amount)
    {
        flash = std::min<float>(flash + amount, FLASH_MAX);
    }

    // The fade step of Update() / UpdateInactive(): above zero it loses the frame time,
    // otherwise it is set to 0.
    void FadeFlash(float& flash, double frameTime)
    {
        if (flash > 0.0f)
        {
            flash = (float)(flash - frameTime);
        }
        else
        {
            flash = 0.0f;
        }
    }

    // Draw's alpha for one arrow: Flash / s_FlashSeconds (0.7) when above zero, capped at
    // s_MaxAlpha (0.8). False when the arrow is not drawn (zero or negative).
    bool FlashAlpha(float flash, float* outAlpha)
    {
        if (!(flash > 0.0f))
        {
            return false;
        }
        *outAlpha = std::min<float>(flash / s_FlashSeconds, s_MaxAlpha);
        return true;
    }

    // The tint and draw tail shared by all four arrows: the colour into the holder, then the
    // instance drawn with the Win3D camera.
    void DrawPart(HUDDamageIndicatorPart& part, ColorRGBA8 const& colour)
    {
        part.Holder.SetColor(colour);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), part.Holder.EngineInstance, 1.0f, 0, nullptr,
                               nullptr);
    }

    // g_NNPaletteRed's red, green and blue with the alpha.
    ColorRGBA8 ArrowColour(float alpha)
    {
        ColorRGBA8 colour = g_NNPaletteRed;
        colour.a = (unsigned char)(alpha * 255.0f);
        return colour;
    }
} // namespace

CHUD_DamageIndicator* GetHUDDamageIndicator()
{
    return s_HUDDamageIndicator;
}

// ============================================================================================
// HUDDamageIndicatorPart
// ============================================================================================

// Retail: 0x004d72a0
HUDDamageIndicatorPart::HUDDamageIndicatorPart(char const* path, float degrees)
    : Flash(0.0f)
{
    Holder.LoadFromPath(path, 0, true);
    if (!Holder.HasInstance())
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: HUD_DamageIndicator is missing: %s.",
              __FILE__, __LINE__, path);
    }

    Transform xform;
    xform.rotation = RotationZ(degrees * DEGREES_TO_RADIANS_FLOAT);
    xform.translation = {0.0f, 0.0f, -1.0f};
    // The instance is used as it is, -1 included.
    DALib::g_Engine->SetInstanceMatrix(Holder.EngineInstance, &xform);
    DALib::g_Engine->UpdateInstance(Holder.EngineInstance, 0, 0.0f);
}

// Retail: 0x004d7400
HUDDamageIndicatorPart::~HUDDamageIndicatorPart()
{
    // Release with an instance bound; the holder's own destructor then runs the same release
    // again and finds nothing.
    if (Holder.HasInstance())
    {
        Holder.ReleaseWithAnim();
    }
}

// ============================================================================================
// CHUD_DamageIndicator
// ============================================================================================

// Retail: 0x004d62d0
CHUD_DamageIndicator::CHUD_DamageIndicator(INIReader& /*reader*/)
    : m_PartDeg180(DAMAGE_BOTTOM_MESH, 180.0f)
    , m_PartDeg0(DAMAGE_BOTTOM_MESH, 0.0f)
    , m_PartDegMinus90(DAMAGE_BOTTOM_MESH, -90.0f)
    , m_PartDeg90(DAMAGE_BOTTOM_MESH, 90.0f)
{
    // Create()'s body is repeated here (CWin3D::Create() called directly). Flags are not
    // touched.
    s_HUDDamageIndicator = this;
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    CWin3D::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_DamageIndicator");
    ClassName = "HUD_DamageIndicator";
}

// Retail: 0x004d64c0
CHUD_DamageIndicator::~CHUD_DamageIndicator()
{
    // Then the member and base destructors.
    s_HUDDamageIndicator = nullptr;
}

// Retail: 0x004f3d70
bool CHUD_DamageIndicator::Create(CWin3D* newParent, void* data)
{
    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004d6af0
void CHUD_DamageIndicator::Update()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.Flash, frameTime);
    FadeFlash(m_PartDeg180.Flash, frameTime);
    FadeFlash(m_PartDegMinus90.Flash, frameTime);
    FadeFlash(m_PartDeg90.Flash, frameTime);
    CWin3D::Update();
}

// Continue fading the arrows while the indicator is inactive.
// Retail: 0x004d6be0
void CHUD_DamageIndicator::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    double const frameTime = GetClientFrameTimeCapped();
    FadeFlash(m_PartDeg0.Flash, frameTime);
    FadeFlash(m_PartDeg180.Flash, frameTime);
    FadeFlash(m_PartDegMinus90.Flash, frameTime);
    FadeFlash(m_PartDeg90.Flash, frameTime);
    CWin3D::UpdateInactive();
}

// Retail: 0x004d65f0
void CHUD_DamageIndicator::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }

    for (HUDDamageIndicatorPart* const part :
         {&m_PartDeg0, &m_PartDeg180, &m_PartDegMinus90, &m_PartDeg90})
    {
        float alpha = 0.0f;
        if (FlashAlpha(part->Flash, &alpha))
        {
            DrawPart(*part, ArrowColour(alpha));
        }
    }
}

// Choose a single quadrant relative to the ship origin, regardless of depth.
// Retail: 0x004d6d40
void CHUD_DamageIndicator::FlashFromPosition(Vector const* worldPos)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    Transform const& shipXform = player->GetTransform();
    Vector const source = InverseTransformPoint(shipXform, *worldPos);
    Vector const turned = InverseRotateVector(RotationZ(QUADRANT_TURN), source);

    // y, then x: <= 0 and NaN go the "no" way.
    if (turned.y > 0.0f)
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg180.Flash, s_FlashSeconds);
        }
        else
        {
            AddFlash(m_PartDegMinus90.Flash, s_FlashSeconds);
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.Flash, s_FlashSeconds);
        }
        else
        {
            AddFlash(m_PartDeg0.Flash, s_FlashSeconds);
        }
    }
}

// Trace back along the incoming direction to estimate the hit source.
// Retail: 0x004d6cd0
void CHUD_DamageIndicator::FlashAlongRay(Vector const* origin, Vector const* direction)
{
    float const BACKTRACK = -1000.0f;
    Vector const point = *origin + *direction * BACKTRACK;
    FlashTowards(&point);
}

// Retail: 0x004d6f00
void CHUD_DamageIndicator::FlashTowardsPoint(Vector const* point, float /*radius*/)
{
    FlashTowards(point);
}

// Measure from the shifted physical centre. A dominant positive Z flashes all four
// arrows before the quadrant flash. A dominant negative Z gives no flash.
// Retail: 0x004d6f10
void CHUD_DamageIndicator::FlashTowards(Vector const* point)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    float radius = 0.0f;
    Vector center;
    player->GetPhysicalRadius(radius, center);
    Transform const& shipXform = player->GetTransform();

    // The ship's rotation at its physical centre, pushed back by (0, 0, -Radius).
    Transform frame;
    frame.rotation = shipXform.rotation;
    frame.translation = center + RotateVector(shipXform.rotation, {0.0f, 0.0f, -radius});

    Vector const local = InverseTransformPoint(frame, *point);

    // A hit from straight ahead -- |z| above |x| and above |y| (NaN fails both) and z not below
    // zero -- adds 0.35 to all four arrows; z below zero leaves without touching anything.
    float const absX = fabsf(local.x);
    float const absY = fabsf(local.y);
    float const absZ = fabsf(local.z);
    if (absZ > absX && absZ > absY)
    {
        if (local.z < 0.0f)
        {
            return;
        }
        AddFlash(m_PartDeg180.Flash, FLASH_AHEAD);
        AddFlash(m_PartDeg0.Flash, FLASH_AHEAD);
        AddFlash(m_PartDegMinus90.Flash, FLASH_AHEAD);
        AddFlash(m_PartDeg90.Flash, FLASH_AHEAD);
    }

    // The same quadrant pick as FlashFromPosition().
    Vector const turned = InverseRotateVector(RotationZ(QUADRANT_TURN), local);
    if (turned.y > 0.0f)
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg180.Flash, s_FlashSeconds);
        }
        else
        {
            AddFlash(m_PartDegMinus90.Flash, s_FlashSeconds);
        }
    }
    else
    {
        if (turned.x > 0.0f)
        {
            AddFlash(m_PartDeg90.Flash, s_FlashSeconds);
        }
        else
        {
            AddFlash(m_PartDeg0.Flash, s_FlashSeconds);
        }
    }
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_DamageIndicator> s_HUDDamageIndicatorFactory("DamageIndicator");
} // namespace
