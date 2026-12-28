// The arrows at the border of the screen for contacts outside of the view.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"
#include "Common/Archetype.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Reputation.h"
#include "Common/DecompExtended.h"
#include "HUDComm.h"
#include "HUD_Core.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "HUDTargetBase.h"
#include "HUDTargetableObjectsInternal.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <tuple>
#include <utility>

// Constants local to this file.
namespace
{
    // As a fraction of the way from the centre to the border.
    constexpr float SIDE_EDGE_FRACTION = 0.89f;
    constexpr float TOP_EDGE_FRACTION = 0.855f;

    // Meters, and loss of alpha per meter for every arrow.
    constexpr float LOOT_ARROW_FADE_START = 500.0f;
    constexpr float ARROW_FADE_PER_METRE = 0.001f;

    // The picture of the arrow points to the corner of its tile.
    constexpr float ARROW_TILE_ANGLE_OFFSET = 0.7853982f;

    constexpr float TARGET_ARROW_TILE_SIZE = 0.1f;
    constexpr float CONTACT_ARROW_TILE_SIZE = 0.05f;

    // In units at EDGE_ARROW_DEPTH.
    constexpr float CONTACT_ARROW_PICK_SCALE = 0.03f;
} // namespace

// Helpers local to this file.
namespace
{
    // Meters.
    float s_OffScreenFadeStart = 1500.0f;

    const DecompExtended::Key OFFSCREEN_KEYS[] = {
        DecompExtended::Float("Hud", "offscreen_arrow_fade_distance", &s_OffScreenFadeStart, 1500.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Distance beyond which the off-screen arrow of a contact that is "
                            "neither the target nor loot fades out, by 0.001 per metre.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_OffScreenKeysRegistration(OFFSCREEN_KEYS);
} // namespace

bool IsCursorOverEdgeArrow(Vector const& arrowPos, float scale)
{
    float screenX = 0.0f;
    float screenY = 0.0f;
    float screenZ = 0.0f;
    CSpaceCamera* const ui = Win3DGetCamera();
    Vector point = arrowPos;
    if (!AsCamera(ui)->Project(&screenX, &screenY, &screenZ, &point))
        return false;
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const deltaX = screenX - (float)cursorX;
    double const deltaY = (double)screenY - cursorY;
    double const cursorDistance = std::sqrt(deltaY * deltaY + deltaX * deltaX);
    double const pickRadius =
        (double)HUD_PLANE_DEPTH / EDGE_ARROW_DEPTH * scale / ui->ZNear * ui->ZNear * ui->XScale;
    return pickRadius >= cursorDistance;
}

// Helpers local to this file.
namespace
{
    // With fill only the left part of the bar.
    void EmitBarQuad(HUDMeshRect const& rect, float fraction, bool fill)
    {
        float const right = rect.Left + (fill ? fraction * rect.Width : rect.Width);
        Win3DVertex3f(rect.Left, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Top);
        Win3DVertex3f(rect.Left, 0.0f, rect.Top);
    }

    void SetDimmedPaletteColor(ColorRGBA8 const& colour)
    {
        Win3DColor3Ub((unsigned char)(((int)colour.r * 3) / 4),
                      (unsigned char)(((int)colour.g * 3) / 4),
                      (unsigned char)(((int)colour.b * 3) / 4));
    }

} // namespace

// Through the side when the direction is flatter than the view, otherwise through the top or
// bottom.
Vector EdgeArrowPoint(Vector const& local, float sideFraction, float topFraction)
{
    CSpaceCamera const* const ui = Win3DGetCamera();
    double const slope = (double)local.y / local.x;
    Vector arrowPos;
    arrowPos.z = EDGE_ARROW_DEPTH;
    if (std::fabs(local.y) * (double)ui->Aspect < std::fabs(local.x))
    {
        double edge = std::tan((double)ui->HalfFovXDeg * HUD_DEGREES_TO_RADIANS) *
                      -EDGE_ARROW_DEPTH * sideFraction;
        // HalfFovXDeg is the angle of a 4:3 screen.
        edge *= SpaceCameraHorPlusScale(ui);
        if (local.x <= 0.0f)
            edge = -edge;
        arrowPos.x = (float)edge;
        arrowPos.y = (float)(slope * edge);
    }
    else
    {
        double edge = std::tan((double)ui->FovYDeg * HUD_DEGREES_TO_RADIANS) *
                      -EDGE_ARROW_DEPTH * topFraction;
        if (local.y <= 0.0f)
            edge = -edge;
        arrowPos.y = (float)edge;
        arrowPos.x = (float)(arrowPos.y / slope);
    }
    return arrowPos;
}

// Helpers local to this file.
namespace
{
    // The arrow of the target does not fade.
    unsigned char EdgeArrowAlpha(HUDContactRecord const* record, bool isTarget)
    {
        float fade = 1.0f;
        if (!isTarget)
        {
            bool const loot = (record->TypeFlags & OBJ_LOOT) != 0;
            float const start = loot ? LOOT_ARROW_FADE_START : s_OffScreenFadeStart;
            if (record->Distance > start)
                fade = std::max<float>(1.0f - (record->Distance - start) * ARROW_FADE_PER_METRE, 0.0f);
        }
        return (unsigned char)(fade * 255.0f);
    }

    // Only hostile objects, players and mission objects have an arrow. Planets, docks and the two
    // waypoints never have one.
    bool HasEdgeArrow(IObjRW const* object, HUDContactRecord const* record)
    {
        if ((record->TypeFlags & (OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE)) != 0)
            return false;
        if (record->OnBestPath || record->AtWaypoint)
            return false;
        if (record->WatchListed || record->PlayerShip)
            return true;
        float attitude = 0.0f;
        if (GetPlayerObjRW() != nullptr)
            object->GetAttitudeTowards(attitude, GetPlayerObjRW());
        return attitude <= REP_HOSTILE_THRESHOLD;
    }
} // namespace

void DrawEdgeArrowTiles(ButtonMontageTile const* background, ButtonMontageTile const* arrow,
                        Vector const& pos, ColorRGBA8 const& color, float size, float angle)
{
    if (background == nullptr || arrow == nullptr)
        return;
    ColorRGBA8 const backgroundColor = {0x0c, 0x3e, 0x7a, color.a};
    NNMontageDrawTileAt(background, &pos, backgroundColor, size, MONTAGE_MIRROR_NONE, angle);
    NNMontageDrawTileAt(arrow, &pos, color, size, MONTAGE_MIRROR_NONE, angle);
}

// Draws the arrow, and stores the object when the mouse is over it.
// Retail: 0x004f0900
void CHUDTargetableObjects::DrawOffScreenContact(IObjRW const* object, HUDContactRecord const* record,
                                                bool isTarget)
{
    if ((record->TypeFlags & OBJ_SHIP_MASK) != 0 && !IsShipWithAffiliation(object))
        return;
    if (isTarget)
        m_SelectPulse = 0.0f;
    else if (!HasEdgeArrow(object, record))
        return;

    bool const waypoint = (record->TypeFlags & OBJ_WAYPOINT) != 0 ||
        (isTarget && HUDIsWaypointObjectID(object->GetID()));
    ColorRGBA8 color = ContactMarkerColor(object, waypoint);
    color.a = EdgeArrowAlpha(record, isTarget);

    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    CEngineLight::ClearRegisteredList();

    Vector const local = InverseTransformPoint(GetClientSoundListenerObject()->GetTransform(),
                                               object->GetCenterOfMass());
    Transform arrowXform;
    arrowXform.rotation = MultiplyMatrices(LookMatrix(Vector{local.x, local.y, 0.0f}),
                                           RotateMatrix(Vector{0.0f, 0.0f, 180.0f}));
    arrowXform.translation = EdgeArrowPoint(local, SIDE_EDGE_FRACTION, TOP_EDGE_FRACTION);
    Vector const& arrowPos = arrowXform.translation;

    // Waypoints do not turn. The target at a waypoint has no other arrow.
    if (waypoint)
        DrawOffScreenWaypoint(record, arrowPos, color, isTarget ? TARGET_ARROW_TILE_SIZE : CONTACT_ARROW_TILE_SIZE);
    float const roll =
        waypoint ? 0.0f : HUDVectorAngle(arrowXform.rotation.e[0][2], arrowXform.rotation.e[1][2]);
    float const angle = roll + PI_FLOAT - ARROW_TILE_ANGLE_OFFSET;
    if (isTarget)
    {
        if (!waypoint)
            DrawOffScreenTarget(object, record, arrowXform, color, angle);
        return;
    }

    DrawContactArrow(record, arrowPos, color, angle);
    if (IsCursorOverEdgeArrow(arrowPos, CONTACT_ARROW_PICK_SCALE))
    {
        m_HoveredArrow = HoveredArrow::CONTACT;
        m_HoveredObjectID = record->ObjectID;
    }
}

// Loot and players have arrows of their own. The hat marks a mission object.
void CHUDTargetableObjects::DrawContactArrow(HUDContactRecord const* record, Vector const& arrowPos,
                                             ColorRGBA8 const& color, float angle)
{
    bool const waypoint = (record->TypeFlags & OBJ_WAYPOINT) != 0;
    if ((record->TypeFlags & OBJ_LOOT) != 0)
        DrawEdgeArrowTiles(m_LootArrowBackground, m_LootArrowTile, arrowPos, color, CONTACT_ARROW_TILE_SIZE, angle);
    else if (!waypoint && !record->PlayerShip)
        DrawEdgeArrowTiles(m_NSArrowBackground, m_NSTargetArrow, arrowPos, color, CONTACT_ARROW_TILE_SIZE, angle);
    if (record->PlayerShip)
        DrawEdgeArrowTiles(m_PlayerArrowBackground, m_PlayerArrow, arrowPos, color, CONTACT_ARROW_TILE_SIZE, angle);

    if (record->WatchListed && !waypoint && m_NSTargetHat != nullptr)
        NNMontageDrawTileAt(m_NSTargetHat, &arrowPos, color, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
}

// With the mouse over the arrow a click selects the waypoint.
void CHUDTargetableObjects::DrawOffScreenWaypoint(HUDContactRecord const* record, Vector const& arrowPos,
                                                  ColorRGBA8 const& color, float size)
{
    if (m_WaypointArrow == nullptr || m_WaypointArrowBackground == nullptr)
        return;
    DrawEdgeArrowTiles(m_WaypointArrowBackground, m_WaypointArrow, arrowPos, color, size, 0.0f);
    if (!IsCursorOverEdgeArrow(arrowPos, WAYPOINT_ARROW_PICK_SCALE))
        return;
    if (record->AtWaypoint)
        m_HoveredArrow = HoveredArrow::WAYPOINT;
    else
        m_HoveredArrow = record->OnBestPath ? HoveredArrow::BEST_PATH : HoveredArrow::NONE;
}

// The hat marks a mission object or the waypoint of the route.
void CHUDTargetableObjects::DrawOffScreenTarget(IObjRW const* object, HUDContactRecord const* record,
                                                Transform const& arrowXform, ColorRGBA8 const& color,
                                                float angle)
{
    if (m_CurrentTargetArrow != nullptr && m_CurrentTargetArrowOutline != nullptr &&
        m_PlayerArrow != nullptr && m_CurrentTargetArrowHat != nullptr)
    {
        Vector const& arrowPos = arrowXform.translation;
        if (record->WatchListed || record->OnBestPath)
        {
            NNMontageDrawTileAt(m_CurrentTargetArrowHat, &arrowPos, color, TARGET_ARROW_TILE_SIZE,
                                MONTAGE_MIRROR_NONE, angle);
        }
        ButtonMontageTile const* const filled = record->PlayerShip ? m_PlayerArrow : m_CurrentTargetArrow;
        ButtonMontageTile const* const outline =
            record->PlayerShip ? m_PlayerArrow : m_CurrentTargetArrowOutline;
        DrawEdgeArrowTiles(filled, outline, arrowPos, color, TARGET_ARROW_TILE_SIZE, angle);
    }
    DrawOffScreenTargetBars(object, arrowXform);
}

void CHUDTargetableObjects::DrawOffScreenTargetBars(IObjRW const* object, Transform const& arrowXform)
{
    HUDTargetBars const bars = GetTargetBars(object->Cobject());

    Transform const barXform = MultiplyTransforms(arrowXform, Win3DGetCamera()->WorldXform);
    Win3DBindModelview(nullptr, &barXform);
    Win3DBegin(WIN3D_QUADS);
    Win3DColor3Ub(0, 0, 0);

    if (bars.HasHealth)
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
    if (bars.HasShield)
        EmitBarQuad(m_ShieldBarRect, 0.0f, false);

    if (bars.HasHealth && bars.Health > 0.0f)
    {
        Win3DColor3Ub(NN_PALETTE_RED.r, NN_PALETTE_RED.g, NN_PALETTE_RED.b);
        EmitBarQuad(m_HealthBarRect, bars.Health, true);
    }
    if (bars.HasShield && bars.Shield > 0.0f)
    {
        Win3DColor3Ub(NN_PALETTE_BLUE.r, NN_PALETTE_BLUE.g, NN_PALETTE_BLUE.b);
        EmitBarQuad(m_ShieldBarRect, bars.Shield, true);
    }
    Win3DEnd();

    if (bars.HasHealth)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetDimmedPaletteColor(NN_PALETTE_RED);
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
        Win3DEnd();
    }
    if (!bars.HasShield)
        return;

    Win3DBegin(WIN3D_LINE_LOOP);
    SetDimmedPaletteColor(NN_PALETTE_BLUE);
    EmitBarQuad(m_ShieldBarRect, 0.0f, false);
    Win3DEnd();
}
