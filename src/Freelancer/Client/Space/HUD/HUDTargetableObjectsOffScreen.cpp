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

bool IsCursorOverEdgeArrow(const Vector& arrowPos, float scale)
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
    const double deltaX = screenX - (float)cursorX;
    const double deltaY = (double)screenY - cursorY;
    const double cursorDistance = std::sqrt(deltaY * deltaY + deltaX * deltaX);
    const double pickRadius =
        (double)HUD_PLANE_DEPTH / EDGE_ARROW_DEPTH * scale / ui->ZNear * ui->ZNear * ui->XScale;
    return pickRadius >= cursorDistance;
}

// Helpers local to this file.
namespace
{
    // With fill only the left part of the bar.
    void EmitBarQuad(const HUDMeshRect& rect, float fraction, bool fill)
    {
        const float right = rect.Left + (fill ? fraction * rect.Width : rect.Width);
        Win3DVertex3f(rect.Left, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Top);
        Win3DVertex3f(rect.Left, 0.0f, rect.Top);
    }

    void SetDimmedPaletteColor(const ColorRGBA8& colour)
    {
        Win3DColor3Ub((unsigned char)(((int)colour.r * 3) / 4),
                      (unsigned char)(((int)colour.g * 3) / 4),
                      (unsigned char)(((int)colour.b * 3) / 4));
    }

} // namespace

// Through the side when the direction is flatter than the view, otherwise through the top or
// bottom.
Vector EdgeArrowPoint(const Vector& local, float sideFraction, float topFraction)
{
    const CSpaceCamera* const ui = Win3DGetCamera();
    const double slope = (double)local.y / local.x;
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
    unsigned char EdgeArrowAlpha(const HUDContactRecord* record, bool isTarget)
    {
        float fade = 1.0f;
        if (!isTarget)
        {
            const bool loot = (record->TypeFlags & OBJ_LOOT) != 0;
            const float start = loot ? LOOT_ARROW_FADE_START : s_OffScreenFadeStart;
            if (record->Distance > start)
                fade = std::max<float>(1.0f - (record->Distance - start) * ARROW_FADE_PER_METRE, 0.0f);
        }
        return (unsigned char)(fade * 255.0f);
    }
} // namespace

// Draws the arrow, and stores the object when the mouse is over it.
// Retail: 0x004f0900
void CHUDTargetableObjects::DrawOffScreenContact(const IObjRW* object, const HUDContactRecord* record,
                                                bool isTarget)
{
    if ((record->TypeFlags & OBJ_SHIP_MASK) != 0 && !IsShipWithAffiliation(object))
        return;

    const unsigned typeFlags = record->TypeFlags;
    const bool loot = (typeFlags & OBJ_LOOT) != 0;
    const bool dockingRing = (typeFlags & OBJ_DOCKING_RING) != 0;
    const bool jumpGate = (typeFlags & OBJ_JUMP_GATE) != 0;
    const bool playerShip = record->PlayerShip;
    const bool planet = (typeFlags & OBJ_PLANET) != 0;
    const bool watched = HUDCommIsWatchedObjectID(object->GetID());
    const bool hat = record->WatchListed || record->OnBestPath;
    bool waypoint = (typeFlags & OBJ_WAYPOINT) != 0;

    float attitude = 0.0f;
    if (GetPlayerObjRW() != nullptr)
        object->GetAttitudeTowards(attitude, GetPlayerObjRW());

    if (!isTarget)
    {
        // Of the others only hostile ones have an arrow.
        if (!hat && !playerShip && attitude > REP_HOSTILE_THRESHOLD)
            return;
        // These never have an arrow.
        if (planet || dockingRing || jumpGate || record->OnBestPath ||
            record->AtWaypoint)
        {
            return;
        }
    }
    else
    {
        if (HUDIsWaypointObjectID(object->GetID()))
            waypoint = true;
        m_SelectPulse = 0.0f;
    }

    const unsigned char alpha = EdgeArrowAlpha(record, isTarget);
    const ColorRGBA8 background = {0x0c, 0x3e, 0x7a, alpha};

    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    CEngineLight::ClearRegisteredList();

    // An object that speaks in the comm window is amber.
    ColorRGBA8 color;
    if (waypoint)
    {
        color = g_NNPaletteViolet;
    }
    else
    {
        color = HUDTargetMarkerColor(object);
    }
    if (watched)
        color = g_NNPaletteAmber;
    color.a = alpha;

    const ICamera* const listener = GetClientSoundListenerObject();
    const Vector center = object->GetCenterOfMass();
    const Transform frame = listener->GetTransform();
    const Vector local = InverseTransformPoint(frame, center);

    Vector flat;
    flat.x = local.x;
    flat.y = local.y;
    flat.z = 0.0f;
    Vector spin = {0.0f, 0.0f, 180.0f};
    const Matrix rotation = RotateMatrix(spin);
    const Matrix look = LookMatrix(flat);
    Transform arrowXform;
    arrowXform.rotation = MultiplyMatrices(look, rotation);

    const Vector arrowPos = EdgeArrowPoint(local, SIDE_EDGE_FRACTION, TOP_EDGE_FRACTION);
    arrowXform.translation = arrowPos;

    // Waypoints do not turn.
    float roll = 0.0f;
    if (!waypoint)
        roll = HUDVectorAngle(arrowXform.rotation.e[0][2], arrowXform.rotation.e[1][2]);
    const float angle = roll + PI_FLOAT - ARROW_TILE_ANGLE_OFFSET;
    const Vector* const point = &arrowPos;

    // Loot and players have arrows of their own.
    if (!isTarget)
    {
        bool playerTiles = false;
        if (loot)
        {
            if (m_LootArrowTile != nullptr && m_LootArrowBackground != nullptr)
            {
                NNMontageDrawTileAt(m_LootArrowBackground, point, background, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
                NNMontageDrawTileAt(m_LootArrowTile, point, color, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
            }
            playerTiles = playerShip;
        }
        else if (waypoint)
        {
            playerTiles = playerShip;
        }
        else if (playerShip)
        {
            playerTiles = true;
        }
        else if (m_NSTargetArrow != nullptr && m_NSArrowBackground != nullptr)
        {
            NNMontageDrawTileAt(m_NSArrowBackground, point, background, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
            NNMontageDrawTileAt(m_NSTargetArrow, point, color, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
        }
        if (playerTiles && m_PlayerArrow != nullptr && m_PlayerArrowBackground != nullptr)
        {
            NNMontageDrawTileAt(m_PlayerArrowBackground, point, background, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
            NNMontageDrawTileAt(m_PlayerArrow, point, color, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
        }
    }

    if (waypoint)
    {
        // With the mouse over the arrow a click selects the waypoint. The target has no other
        // arrow.
        if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
        {
            const float size = isTarget ? TARGET_ARROW_TILE_SIZE : CONTACT_ARROW_TILE_SIZE;
            NNMontageDrawTileAt(m_WaypointArrowBackground, point, background, size, MONTAGE_MIRROR_NONE, 0.0f);
            NNMontageDrawTileAt(m_WaypointArrow, point, color, size, MONTAGE_MIRROR_NONE, 0.0f);
            if (IsCursorOverEdgeArrow(arrowPos, WAYPOINT_ARROW_PICK_SCALE))
            {
                m_HoveredArrow = record->AtWaypoint   ? HoveredArrow::WAYPOINT
                                 : record->OnBestPath ? HoveredArrow::BEST_PATH
                                                      : HoveredArrow::NONE;
            }
        }
        if (isTarget)
            return;
    }
    else if (isTarget)
    {
        // The hat marks a mission object or the waypoint of the route.
        if (m_CurrentTargetArrow != nullptr && m_CurrentTargetArrowOutline != nullptr &&
            m_PlayerArrow != nullptr && m_CurrentTargetArrowHat != nullptr)
        {
            if (hat)
            {
                ColorRGBA8 hatColor = color;
                hatColor.a = (unsigned char)alpha;
                NNMontageDrawTileAt(m_CurrentTargetArrowHat, point, hatColor, TARGET_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE,
                                    angle);
            }
            const ButtonMontageTile* second;
            if (playerShip)
            {
                NNMontageDrawTileAt(m_PlayerArrow, point, background, TARGET_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
                second = m_PlayerArrow;
            }
            else
            {
                NNMontageDrawTileAt(m_CurrentTargetArrow, point, background, TARGET_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
                second = m_CurrentTargetArrowOutline;
            }
            NNMontageDrawTileAt(second, point, color, TARGET_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
        }

        DrawOffScreenTargetBars(object, arrowXform);
        return;
    }
    else if (hat && m_NSTargetHat != nullptr)
    {
        ColorRGBA8 hatColor = color;
        hatColor.a = (unsigned char)alpha;
        NNMontageDrawTileAt(m_NSTargetHat, point, hatColor, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
    }

    if (IsCursorOverEdgeArrow(arrowPos, CONTACT_ARROW_PICK_SCALE))
    {
        m_HoveredArrow = HoveredArrow::CONTACT;
        m_HoveredObjectID = record->ObjectID;
    }
}

void CHUDTargetableObjects::DrawOffScreenTargetBars(const IObjRW* object, const Transform& arrowXform)
{
    const CObject* const barObject = object->Cobject();
    bool healthBar = false;
    if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
    {
        const unsigned classValue = (unsigned)barObject->ObjectClass;
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->GetArchetype() != nullptr &&
            !static_cast<const Archetype::CSolarArchetype*>(barObject->GetArchetype())->Destructible)
        {
            indestructible = true;
        }
        if (!indestructible &&
            (static_cast<const CSimple*>(barObject)->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0)
        {
            healthBar = true;
        }
    }

    // The shield counts only when it has hit points at all.
    bool shieldActive = false;
    const CObject* healthObject = object->Cobject();
    if (healthObject != nullptr && !IsObjectClass(healthObject, CObject::CLASS_SIMPLE))
        healthObject = nullptr;
    float health = 0.0f;
    float shieldFraction = 0.0f;
    if (healthObject != nullptr)
    {
        health = (float)static_cast<const CSimple*>(healthObject)->GetRelativeHealth();
        if (IsObjectClass(healthObject, CObject::CLASS_EQ_OBJ))
        {
            float shieldMax = 0.0f;
            float shieldCur = 0.0f;
            HUDSampleShieldHitPoints(
                const_cast<CEqObj*>(static_cast<const CEqObj*>(healthObject)), &shieldMax,
                &shieldCur, &shieldActive);
            if (shieldMax > 0.0f)
                shieldFraction = shieldCur / shieldMax;
        }
    }

    Transform barXform = MultiplyTransforms(arrowXform, Win3DGetCamera()->WorldXform);
    Win3DBindModelview(nullptr, &barXform);
    Win3DBegin(WIN3D_QUADS);
    Win3DColor3Ub(0, 0, 0);

    if (healthBar)
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
    if (shieldActive)
        EmitBarQuad(m_ShieldBarRect, 0.0f, false);

    if (healthBar && health > 0.0f)
    {
        Win3DColor3Ub(g_NNPaletteRed.r, g_NNPaletteRed.g, g_NNPaletteRed.b);
        EmitBarQuad(m_HealthBarRect, health, true);
    }
    if (shieldActive && shieldFraction > 0.0f)
    {
        Win3DColor3Ub(g_NNPaletteBlue.r, g_NNPaletteBlue.g, g_NNPaletteBlue.b);
        EmitBarQuad(m_ShieldBarRect, shieldFraction, true);
    }
    Win3DEnd();

    if (healthBar)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetDimmedPaletteColor(g_NNPaletteRed);
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
        Win3DEnd();
    }
    if (!shieldActive)
        return;

    Win3DBegin(WIN3D_LINE_LOOP);
    SetDimmedPaletteColor(g_NNPaletteBlue);
    EmitBarQuad(m_ShieldBarRect, 0.0f, false);
    Win3DEnd();
}
