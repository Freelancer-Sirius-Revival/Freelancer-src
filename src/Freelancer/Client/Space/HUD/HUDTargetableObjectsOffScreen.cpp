// CHUDTargetableObjects' off-screen contacts: the edge arrow of a contact outside the view.
// The class is declared in HUDTargetableObjects.h.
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
    // The off-screen arrows sit at this fraction of the side edge or of the top / bottom edge.
    constexpr float SIDE_EDGE_FRACTION = 0.89f;
    constexpr float TOP_EDGE_FRACTION = 0.855f;

    // Loot's off-screen arrow starts to fade beyond this distance; every fading arrow loses
    // this much alpha per metre.
    constexpr float LOOT_ARROW_FADE_START = 500.0f;
    constexpr double ARROW_FADE_PER_METRE = 0.001;

    // The arrow tiles' artwork points 45 degrees (pi/4) off the arrow's direction.
    constexpr float ARROW_TILE_ANGLE_OFFSET = 0.7853982f;

    // The arrow tile sizes: the target's and the other contacts'.
    constexpr float TARGET_ARROW_TILE_SIZE = 0.1f;
    constexpr float CONTACT_ARROW_TILE_SIZE = 0.05f;

    // The pick radius of a contact's off-screen arrow (see WAYPOINT_ARROW_PICK_SCALE).
    constexpr float CONTACT_ARROW_PICK_SCALE = 0.03f;
} // namespace

// Helpers local to this file.
namespace
{
    // The distance beyond which the off-screen arrow of a contact that is neither the target nor
    // loot starts to fade ([Hud] offscreen_arrow_fade_distance of decomp_extended.ini).
    float s_OffScreenFadeStart = 1500.0f;

    const DecompExtended::Key OFFSCREEN_KEYS[] = {
        DecompExtended::Float("Hud", "offscreen_arrow_fade_distance", &s_OffScreenFadeStart, 1500.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Distance beyond which the off-screen arrow of a contact that is "
                            "neither the target nor loot fades out, by 0.001 per metre.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_OffScreenKeysRegistration(OFFSCREEN_KEYS);

    // DrawOffScreenContact's cursor test, the same shape as DrawWaypointArrow's: arrowPos
    // through the Win3D camera (a failure is "not under the cursor"), then its distance to the
    // cursor compared with the pick radius. An unordered or "radius below distance" compare is a
    // miss.
    bool IsCursorOverEdgeArrow(Vector const& arrowPos, float scale)
    {
        float screenX = 0.0f;
        float screenY = 0.0f;
        float screenZ = 0.0f;
        Vector point = arrowPos;
        if ((AsCamera(Win3DGetCamera())->Project(&screenX, &screenY, &screenZ, &point) & 0xff) == 0)
            return false;
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
        float const screenZCopy = screenZ;
        float const deltaX = (float)((double)screenX - cursorX);
        double const deltaY = (double)screenY - cursorY;
        double const deltaZ = (double)screenZ - (double)screenZCopy;
        double const cursorDistance =
            std::sqrt(deltaZ * deltaZ + deltaY * deltaY +
                      (double)deltaX * (double)deltaX);
        CSpaceCamera const* const ui = Win3DGetCamera();
        double const pickRadius = (double)HUD_PLANE_DEPTH / (double)EDGE_ARROW_DEPTH *
                                  (double)scale / (double)ui->ZNear *
                                  (double)ui->ZNear * (double)ui->XScale;
        return pickRadius >= cursorDistance;
    }

    // One bar of the off-screen target: four vertices Left/Bottom, right/Bottom, right/Top,
    // Left/Top at y = 0, right being fraction * Width + Left for a fill, else Left + Width
    // (fraction not read).
    void EmitBarQuad(HUDMeshRect const& rect, float fraction, bool fill)
    {
        float right;
        if (fill)
            right = (float)((double)fraction * (double)rect.Width +
                                       (double)rect.Left);
        else
            right = (float)((double)rect.Left +
                                       (double)rect.Width);
        Win3DVertex3f(rect.Left, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Bottom);
        Win3DVertex3f(right, 0.0f, rect.Top);
        Win3DVertex3f(rect.Left, 0.0f, rect.Top);
    }

    // A palette colour at three quarters (each byte * 3 / 4 as a signed division) as the
    // current colour.
    void SetDimmedPaletteColor(ColorRGBA8 const& colour)
    {
        Win3DColor3Ub((unsigned char)(((int)colour.r * 3) / 4),
                      (unsigned char)(((int)colour.g * 3) / 4),
                      (unsigned char)(((int)colour.b * 3) / 4));
    }

    Vector EdgeArrowPoint(Vector const& local)
    {
        // The arrow point at depth -1.3, as in DrawWaypointArrow but at 0.89 of the side edge or
        // 0.855 of the top / bottom.
        CSpaceCamera const* const ui = Win3DGetCamera();
        double const absX = std::fabs((double)local.x);
        double const absYAspect =
            std::fabs((double)local.y) * (double)ui->Aspect;
        Vector arrowPos;
        arrowPos.z = EDGE_ARROW_DEPTH;
        if (absYAspect < absX)
        {
            double edge = std::tan((double)ui->HalfFovXDeg *
                                   (double)HUD_DEGREES_TO_RADIANS) *
                          (double)(-EDGE_ARROW_DEPTH) * (double)SIDE_EDGE_FRACTION;
            // Decomp-only Hor+: HalfFovXDeg is the 4:3 angle; the screen edge is the widened one.
            edge *= SpaceCameraHorPlusScale(ui);
            if (!(local.x > 0.0f))
                edge = -edge;
            arrowPos.y = (float)(
                ((double)local.y / (double)local.x) * edge);
            arrowPos.x = (float)edge;
        }
        else
        {
            double edge = std::tan((double)ui->FovYDeg *
                                   (double)HUD_DEGREES_TO_RADIANS) *
                          (double)(-EDGE_ARROW_DEPTH) * (double)TOP_EDGE_FRACTION;
            if (!(local.y > 0.0f))
                edge = -edge;
            arrowPos.y = (float)edge;
            arrowPos.x = (float)(
                (double)arrowPos.y /
                ((double)local.y / (double)local.x));
        }
        return arrowPos;
    }
} // namespace

// Draw a contact at the screen edge and record cursor hits for the next pick.
// The selected target stays opaque and resets the selection pulse.
// Retail: 0x004f0900
void CHUDTargetableObjects::DrawOffScreenContact(IObjRW* object, HUDContactRecord const* record,
                                                bool isTarget)
{
    // A ship-typed record (OBJ_SHIP_MASK) needs a ship CObject whose vibe has an affiliation.
    unsigned affiliation = 0;
    if ((record->TypeFlags & OBJ_SHIP_MASK) != 0)
    {
        CObject const* const shipObject = object->Cobject();
        if (shipObject == nullptr)
            return;
        if (!IsObjectClass(shipObject, CObject::CLASS_SHIP))
            return;
        int const vibe = (int)static_cast<CEqObj const*>(shipObject)->GetVibe();
        if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) != 0)
            return;
    }

    // The type bits the arrow depends on.
    unsigned const typeFlags = record->TypeFlags;
    bool const loot = (typeFlags & OBJ_LOOT) != 0;
    bool const dockingRing = (typeFlags & OBJ_DOCKING_RING) != 0;
    bool const jumpGate = (typeFlags & OBJ_JUMP_GATE) != 0;
    bool const playerShip = record->PlayerShip != 0;
    bool const planet = (typeFlags & OBJ_PLANET) != 0;
    bool const watched = HUDCommIsWatchedObjectID(object->GetID());
    bool const hat = record->WatchListed != 0 || record->IsBestPath != 0;
    bool waypoint = (typeFlags & OBJ_WAYPOINT) != 0;

    // The contact's attitude towards the player, 0 without one.
    float attitude = 0.0f;
    if (GetPlayerObjRW() != nullptr)
        object->GetAttitudeTowards(attitude, GetPlayerObjRW());

    if (!isTarget)
    {
        // Without the hat or a player ship, only a hostile (attitude <= -0.6; NaN leaves) is
        // shown.
        if (!hat && !playerShip && !(attitude <= REP_HOSTILE_THRESHOLD))
            return;
        // Planets, docking rings, jump gates and waypoint records never.
        if (planet || dockingRing || jumpGate || record->IsBestPath != 0 ||
            record->IsWaypoint != 0)
        {
            return;
        }
    }
    else
    {
        // The target counts as a waypoint when the HUD waypoint points at it; its select pulse
        // restarts.
        if (HUDIsWaypointObjectID(object->GetID()))
            waypoint = true;
        m_SelectPulse = 0.0f;
    }

    // The alpha. A non-target fades from 500 (loot) or s_OffScreenFadeStart out by 0.001 per unit
    // (NaN keeps 1); clamped to [0, 1], times 255 truncated.
    double fade = 1.0;
    if (!isTarget)
    {
        float const start = loot ? LOOT_ARROW_FADE_START : s_OffScreenFadeStart;
        if (record->Distance > start)
            fade = 1.0 - ((double)record->Distance - (double)start) * ARROW_FADE_PER_METRE;
    }
    if (fade < 0.0)
        fade = 0.0;
    if (fade > 1.0)
        fade = 1.0;
    int const alpha = (int)(fade * (double)255.0f);
    ColorRGBA8 const background = {0x0c, 0x3e, 0x7a, (unsigned char)alpha};

    // GetPlayerObjRW's result is not used.
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    CEngineLight::ClearRegisteredList();
    GetPlayerObjRW();

    // Violet for a waypoint, else the marker colour; an object the comm watches is amber over
    // either; the alpha byte replaced.
    ColorRGBA8 color;
    if (waypoint)
    {
        color = g_NNPaletteViolet;
    }
    else
    {
        ColorRGBA8 marker = {0, 0, 0, 0};
        color = *HUDTargetMarkerColor(&marker, object);
    }
    if (watched)
        color = g_NNPaletteAmber;
    color.a = (unsigned char)alpha;

    // The contact's centre in the listener camera's frame through g_HUDObjectsMath's
    // InverseTransform.
    ICamera* const listener = GetClientSoundListenerObject();
    Vector const center = object->GetCenterOfMass();
    const Transform frame = listener->GetTransform();
    Vector local;
    MathEngineCached(g_HUDObjectsMath)->InverseTransform(local, frame, center);

    // The arrow's orientation: the rotation of the transform whose position is the arrow point
    // below.
    Vector flat;
    flat.x = local.x;
    flat.y = local.y;
    flat.z = 0.0f;
    Vector spin = {0.0f, 0.0f, 180.0f};
    Matrix const rotation = RotateMatrix(spin);
    Matrix const look = LookMatrix(flat);
    Transform arrowXform;
    MathEngineCached(g_HUDObjectsMath)->MulMatrix(arrowXform.rotation, look, rotation);

    Vector const arrowPos = EdgeArrowPoint(local);
    arrowXform.translation = arrowPos;

    // The arrow's roll -- 0 for a waypoint, else HUDVectorAngle of the orientation's third
    // column (rows 0 and 1). Every tile below except the waypoint pair turns by
    // roll + pi - pi/4.
    float roll = 0.0f;
    if (!waypoint)
        roll = HUDVectorAngle(arrowXform.rotation.e[0][2], arrowXform.rotation.e[1][2]);
    float const angle = (float)((double)roll + (double)PI_FLOAT - (double)ARROW_TILE_ANGLE_OFFSET);
    float const* const point = &arrowPos.x;

    // A non-target's arrow at 0.05, unmirrored: the background then the arrow in color -- loot tiles
    // for loot (then the player tiles for a player ship), the player tiles for a player ship,
    // else (and not a waypoint) the NS tiles.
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
        // The waypoint pair, unturned, at 0.1 for the target or 0.05; the cursor over it makes
        // the record the hover pick. The target stops here.
        if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
        {
            float const size = isTarget ? TARGET_ARROW_TILE_SIZE : CONTACT_ARROW_TILE_SIZE;
            NNMontageDrawTileAt(m_WaypointArrowBackground, point, background, size, MONTAGE_MIRROR_NONE, 0.0f);
            NNMontageDrawTileAt(m_WaypointArrow, point, color, size, MONTAGE_MIRROR_NONE, 0.0f);
            if (IsCursorOverEdgeArrow(arrowPos, WAYPOINT_ARROW_PICK_SCALE))
            {
                g_HUDHoverRecord = record;
                g_HUDPickOverrideID = 0;
            }
        }
        if (isTarget)
            return;
    }
    else if (isTarget)
    {
        // With all four target tiles, the hat when watch-listed or best path, then the
        // background and the arrow at 0.1 -- the player arrow twice for a player ship, else the
        // target arrow and its outline.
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
            ButtonMontageTile const* second;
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
        // A watch-listed / best-path non-target's hat at 0.05.
        ColorRGBA8 hatColor = color;
        hatColor.a = (unsigned char)alpha;
        NNMontageDrawTileAt(m_NSTargetHat, point, hatColor, CONTACT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, angle);
    }

    // The cursor over the arrow makes the object the forced pick and clears the hover record.
    if (IsCursorOverEdgeArrow(arrowPos, CONTACT_ARROW_PICK_SCALE))
    {
        g_HUDPickOverrideID = record->ObjectID;
        g_HUDHoverRecord = nullptr;
    }
}

// The bars turn with the edge arrow and use the mesh extents in its XZ plane.
void CHUDTargetableObjects::DrawOffScreenTargetBars(IObjRW* object, Transform const& arrowXform)
{
    // The health bars, under the same rule as DrawOnScreenTarget's.
    CObject const* const barObject = object->Cobject();
    bool healthBar = false;
    if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
    {
        unsigned const classValue = (unsigned)barObject->ObjectClass;
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->GetArchetype() != nullptr &&
            !static_cast<Archetype::CSolarArchetype const*>(barObject->GetArchetype())->Destructible)
        {
            indestructible = true;
        }
        if (!indestructible &&
            (static_cast<CSimple const*>(barObject)->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0)
        {
            healthBar = true;
        }
    }

    // Relative health; for a CEqObj the shield (HUDSampleShieldHitPoints), its fraction only above a
    // positive maximum (ordered).
    bool shieldActive = false;
    CObject const* healthObject = object->Cobject();
    if (healthObject != nullptr && !IsObjectClass(healthObject, CObject::CLASS_SIMPLE))
        healthObject = nullptr;
    float health = 0.0f;
    float shieldFraction = 0.0f;
    if (healthObject != nullptr)
    {
        health = static_cast<CSimple const*>(healthObject)->GetRelativeHealth();
        if (IsObjectClass(healthObject, CObject::CLASS_EQ_OBJ))
        {
            float shieldMax = 0.0f;
            float shieldCur = 0.0f;
            HUDSampleShieldHitPoints(
                const_cast<CEqObj*>(static_cast<CEqObj const*>(healthObject)), &shieldMax,
                &shieldCur, &shieldActive);
            if (shieldMax > 0.0f)
                shieldFraction = (float)((double)shieldCur /
                                                    (double)shieldMax);
        }
    }

    // The arrow transform times the Win3D camera's as the model-view, quads in black.
    Transform barXform;
    MathEngineCached(g_HUDObjectsMath)->MulTransform(
        barXform, arrowXform,
        Win3DGetCamera()->WorldXform);
    Win3DBindModelview(nullptr, &barXform);
    Win3DBegin(WIN3D_QUADS);
    Win3DColor3Ub(0, 0, 0);

    // The black backs of both bars.
    if (healthBar)
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
    if (shieldActive)
        EmitBarQuad(m_ShieldBarRect, 0.0f, false);

    // The fills -- health in red, shield in blue -- each only above 0 (ordered).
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

    // Each bar's frame as a line loop in its colour at 3/4.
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
