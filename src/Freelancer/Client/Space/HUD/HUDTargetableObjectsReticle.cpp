// The reticle of the target: brackets, bars, labels and lead mark, and the waypoints.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"

#include "HUDTargetBase.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Decomp/TextBuffer.h"
#include "Common/Archetype.h"
#include "Interface/UISounds.h"
#include "Space/Objects/GameObj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Common/Reputation.h"
#include "Core/FrameTimer.h"
#include "HUDComm.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"
#include "HUDTargetableObjectsInternal.h"

#include <algorithm>
#include <string>
#include <tuple>
#include <utility>

// Constants local to this file.
namespace
{
    // The label of a waypoint, in sizes of the bracket. The gap of a player's name, in pixels.
    constexpr float WAYPOINT_LABEL_RADII = 1.1f;
    constexpr float PLAYER_NAME_GAP = 2.0f;

    // As a fraction of the way from the centre to the border of the screen.
    constexpr float WAYPOINT_ARROW_EDGE_FRACTION = 0.945f;
    constexpr float WAYPOINT_ARROW_TILE_SIZE = 0.06f;

    constexpr int METRES_PER_KILOMETRE = 1000;
    constexpr int METRES_PER_TENTH_KILOMETRE = 100;

    constexpr float RETICLE_SHRINK = 0.25f;
    constexpr float SELECT_PULSE_START_SCALE = 0.25f;

    constexpr float RETICLE_CORNER_X = 0.08f;
    constexpr float RETICLE_CORNER_Y = 0.05f;
    constexpr float RETICLE_HAT_X = 0.091f;

    constexpr float RETICLE_CORNER_TILE_SIZE = 0.04f;
    constexpr float RETICLE_HAT_TILE_SIZE = 0.04f;
    constexpr float WAYPOINT_TILE_SIZE = 0.25f;

    // The tile of a waypoint is transparent in the centre of the screen. d is the distance from
    // the centre: alpha grows with d * d * FACTOR - START.
    constexpr float WAYPOINT_FADE_FACTOR = 4.0f;
    constexpr float WAYPOINT_FADE_START = 0.01f;
    constexpr float WAYPOINT_FADE_RATE = 3.44828f;
    constexpr float WAYPOINT_TILE_CENTRE_ALPHA = 150.0f;

    // To the right and down.
    constexpr float WAYPOINT_BARS_OFFSET_X = 0.003f;
    constexpr float WAYPOINT_BARS_OFFSET_Y = 0.04f;

    // A trade lane ring's cached caption expires after this many seconds.
    constexpr float TRADELANE_CAPTION_SECONDS = 5.0f;

    constexpr int TOUGHNESS_DISPLAY_LIMIT = 10000;
} // namespace

// Helpers local to this file.
namespace
{
    // Meters.
    float s_PlayerNameDistance = 3000.0f;

    // Seconds for the brackets to close on a new target, meters up to which the range is not in
    // km, and the corners that are drawn.
    float s_SelectPulseSeconds = 0.3f;
    int s_RangeMetresLimit = 2000;
    bool s_ShowTopRightCorner = true;
    bool s_ShowBottomLeftCorner = true;
    bool s_ShowTopLeftCorner = true;
    bool s_ShowBottomRightCorner = true;

    // Which targets get a lead mark.
    const int TARGET_LEAD_MARK_ALWAYS = 0;
    const int TARGET_LEAD_MARK_NOT_SOLARS = 1;
    const int TARGET_LEAD_MARK_NEVER = 2;
    int s_TargetLeadMark = TARGET_LEAD_MARK_NOT_SOLARS;

    const DecompExtended::EnumName TARGET_LEAD_MARK_NAMES[] = {
        {"always", TARGET_LEAD_MARK_ALWAYS},
        {"not_solars", TARGET_LEAD_MARK_NOT_SOLARS},
        {"never", TARGET_LEAD_MARK_NEVER},
    };

    const DecompExtended::Key RETICLE_KEYS[] = {
        DecompExtended::Enum("LeadMarks", "selected_target", &s_TargetLeadMark,
                           TARGET_LEAD_MARK_NOT_SOLARS, TARGET_LEAD_MARK_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Lead mark of the selected target: always (solars too), not_solars "
                           "(ships, loot, missiles, mines and other objects that are no solar), "
                           "never."),
        DecompExtended::Float("ContactMarkers", "player_name_distance", &s_PlayerNameDistance,
                            3000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Distance within which another player's ship shows its name above "
                            "its bracket. Multiplayer advantage: names at a longer range.")
            .AtLeast(0.0),
        DecompExtended::Float("TargetBracket", "select_pulse_time", &s_SelectPulseSeconds, 0.3f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Length of the target bracket's expansion after a target change; 0 "
                            "shows the bracket at once, without the lock sound.")
            .Range(0.0, 10.0),
        DecompExtended::Int("TargetBracket", "range_metres_limit", &s_RangeMetresLimit, 2000,
                          DecompExtended::SIDE_CLIENT, "m",
                          "The range under the target bracket is shown in metres up to this "
                          "distance and in kilometres above it.")
            .AtLeast(0.0),
        DecompExtended::Bool("TargetBracket", "show_top_right_corner", &s_ShowTopRightCorner, true,
                           DecompExtended::SIDE_CLIENT,
                           "The target bracket draws its top right corner."),
        DecompExtended::Bool("TargetBracket", "show_bottom_left_corner", &s_ShowBottomLeftCorner,
                           true, DecompExtended::SIDE_CLIENT,
                           "The target bracket draws its bottom left corner."),
        DecompExtended::Bool("TargetBracket", "show_top_left_corner", &s_ShowTopLeftCorner, true,
                           DecompExtended::SIDE_CLIENT,
                           "The target bracket draws its top left corner."),
        DecompExtended::Bool("TargetBracket", "show_bottom_right_corner", &s_ShowBottomRightCorner,
                           true, DecompExtended::SIDE_CLIENT,
                           "The target bracket draws its bottom right corner."),
    };

    DecompExtended::Registration s_ReticleKeysRegistration(RETICLE_KEYS);
} // namespace

// Helpers local to this file.
namespace
{
    Vector ReticleLabelPoint(float screenX, float screenY)
    {
        CSpaceCamera const* const ui = Win3DGetCamera();
        return {(screenX - ui->ScreenCenterX) / ui->XScale,
                (screenY - ui->ScreenCenterY) / ui->YScale, HUD_PLANE_DEPTH};
    }

    // Draws label with the text control of the range.
    void DrawReticleLabel(CWinControl* textControl, FontString* label, Vector const& point)
    {
        CNNTextControl* const text = static_cast<CNNTextControl*>(textControl);
        FontString* const saved = text->GetFontString();
        text->SetFontString(label);
        text->SetPosition(&point);
        text->Draw();
        text->SetFontString(saved);
    }

    bool SameWorldPosition(Vector const& a, Vector const& b)
    {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
} // namespace

// The label of a player is made once for each ship.
void CHUDTargetableObjects::DrawPlayerNameLabel(CShip const* ship, Vector const& point)
{
    WorldObjectID const key = ship->GetID();
    std::map<WorldObjectID, HUDNameLabel>::iterator it = m_NameLabels.find(key);
    if (it == m_NameLabels.end())
    {
        it = m_NameLabels.emplace(std::piecewise_construct, std::forward_as_tuple(key),
                                  std::forward_as_tuple()).first;
        FontString* const label = &it->second.Text;
        label->SetFont(m_PlayerNameFont);
        label->SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
        label->SetText((HUDFactionPrefix(ship) + GetShipPilotName(ship)).c_str());
    }

    DrawReticleLabel(m_ReticleRangeText, &it->second.Text, point);
}

// Draws the waypoints, the contacts and the target. A target that is not on the scanner is drawn
// from its own data.
// Retail: 0x004ee260
void CHUDTargetableObjects::DrawTargetReticle()
{
    m_ReticleRangeText->Show();
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    bool targetIsBestPath = false;
    bool targetSeen = false;
    bool targetIsWaypoint = false;

    // Without a ship of the player the text stays as it is.
    IObjRW* const player = GetPlayerObjRW();
    if (m_Scanner == nullptr || player == nullptr)
    {
        m_ReticleRangeText->Hide();
        return;
    }
    CShip const* const playerShip = HUDShipOfObjRw(player);
    if (playerShip == nullptr)
        return;

    // A new target starts the closing brackets again.
    WorldObjectID targetID = NO_OBJECT_ID;
    bool waypointDone = false;
    IObjRW const* const target = playerShip->GetTarget();
    if (target != nullptr)
    {
        targetID = target->GetID();
        if (m_LastTargetID != targetID)
        {
            m_SelectPulse = 0.0f;
            m_LastTargetID = targetID;
        }
        if (m_WaypointRecord.Valid &&
            SameWorldPosition(target->GetPosition(), m_WaypointRecord.World))
        {
            waypointDone = true;
            targetSeen = true;
            targetIsWaypoint = true;
        }
        if (m_BestPathRecord.Valid &&
            SameWorldPosition(target->GetPosition(), m_BestPathRecord.World))
        {
            targetIsBestPath = true;
            targetSeen = true;
            targetIsWaypoint = true;
        }
    }
    else
    {
        m_LastTargetID = NO_OBJECT_ID;
    }

    if (!waypointDone && m_WaypointRecord.Valid)
        DrawWaypoint(&m_WaypointRecord, &m_WaypointLabel);
    if (!targetIsBestPath && m_BestPathRecord.Valid)
        DrawWaypoint(&m_BestPathRecord, &m_BestPathLabel);

    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        IObjRW const* const contact =
            (watched != nullptr) ? ObjRwFromWatchable(watched) : nullptr;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (contact == nullptr)
            continue;
        bool const isTarget = contact->GetID() == targetID;
        if (isTarget)
            targetSeen = true;

        if (!record.OnScreen)
        {
            DrawOffScreenContact(contact, &record, contact->GetID() == targetID);
            continue;
        }
        // A target at a waypoint is drawn after the others.
        if (isTarget)
        {
            if (!targetIsWaypoint)
                DrawOnScreenTarget(contact, &record);
            continue;
        }

        if (!record.PlayerShip)
            continue;
        if (record.Distance >= s_PlayerNameDistance)
            continue;
        Vector const point = ReticleLabelPoint(
            record.Screen.x, record.Screen.y - record.ScreenRadius - PLAYER_NAME_GAP);
        CObject const* const object = contact->Cobject();
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
            continue;
        CShip const* const ship = static_cast<CShip const*>(object);

        DrawPlayerNameLabel(ship, point);
    }

    IObjRW const* const shipTarget = playerShip->GetTarget();
    if ((!targetSeen || targetIsWaypoint) && shipTarget != nullptr)
        DrawUnscannedTarget(shipTarget);

    m_ReticleRangeText->Hide();
}

// Outside of the screen an arrow at the border shows the direction.
void CHUDTargetableObjects::DrawWaypoint(HUDContactRecord const* record, FontString* label)
{
    if (!record->OnScreen)
    {
        DrawWaypointArrow(record);
        return;
    }
    DrawWaypointMarker(record, NN_PALETTE_VIOLET);
    Vector const point = ReticleLabelPoint(
        record->Screen.x, record->Screen.y - record->ScreenRadius * WAYPOINT_LABEL_RADII);
    DrawReticleLabel(m_ReticleRangeText, label, point);
}

void CHUDTargetableObjects::DrawUnscannedTarget(IObjRW const* shipTarget)
{
    HUDContactRecord targetRecord;
    targetRecord.Valid = true;
    shipTarget->GetType(targetRecord.TypeFlags);
    targetRecord.World = shipTarget->GetPosition();
    if ((targetRecord.TypeFlags & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0)
    {
        CClientGameobj const* const gameobj = ClientObjDB_FindObject(shipTarget->GetID(), ANY_GAMEOBJ_KIND);
        if (gameobj != nullptr)
            targetRecord.WatchListed = gameobj->GetWatchListed();
    }
    CObject const* const targetObject = shipTarget->Cobject();
    if (targetObject != nullptr &&
        IsObjectClass(targetObject, CObject::CLASS_SHIP) &&
        static_cast<CShip const*>(targetObject)->IsPlayer())
    {
        targetRecord.PlayerShip = true;
    }

    Vector const center = shipTarget->GetCenterOfMass();
    Vector partCenter;
    float projectedRadius = shipTarget->Cobject()->GetPhysicalRadiusR(partCenter);
    float distance = 0.0f;
    Vector screen;
    bool const onScreen =
        ProjectContact(&center, projectedRadius, &screen, &projectedRadius, &distance);

    if (onScreen)
    {
        targetRecord.Screen = screen;
        targetRecord.ScreenRadius = projectedRadius;
    }
    targetRecord.Distance = distance;
    targetRecord.OnBestPath =
        m_BestPathRecord.Valid &&
        SameWorldPosition(shipTarget->GetPosition(), m_BestPathRecord.World);
    targetRecord.AtWaypoint =
        m_WaypointRecord.Valid &&
        SameWorldPosition(shipTarget->GetPosition(), m_WaypointRecord.World);
    if (onScreen)
        DrawOnScreenTarget(shipTarget, &targetRecord);
    else
        DrawOffScreenContact(shipTarget, &targetRecord, true);
}

// At the border of the screen. With the mouse over the arrow a click selects the waypoint.
// Retail: 0x004f0620
void CHUDTargetableObjects::DrawWaypointArrow(HUDContactRecord const* record)
{
    ICamera const* const listener = GetClientSoundListenerObject();
    const Transform frame = listener->GetTransform();
    Vector const local = InverseTransformPoint(frame, record->World);

    Vector const arrowPos =
        EdgeArrowPoint(local, WAYPOINT_ARROW_EDGE_FRACTION, WAYPOINT_ARROW_EDGE_FRACTION);

    DrawEdgeArrowTiles(m_WaypointArrowBackground, m_WaypointArrow, arrowPos, NN_PALETTE_VIOLET,
                       WAYPOINT_ARROW_TILE_SIZE, 0.0f);

    if (IsCursorOverEdgeArrow(arrowPos, WAYPOINT_ARROW_PICK_SCALE))
        m_HoveredArrow = record->AtWaypoint ? HoveredArrow::WAYPOINT : HoveredArrow::BEST_PATH;
}

// Helpers local to this file.
namespace
{
    void EmitReticleBarQuad(HUDMeshRect const& rect, float fraction, bool fill)
    {
        float const right = rect.Left + (fill ? fraction * rect.Width : rect.Width);
        Win3DVertex3f(rect.Left, rect.Bottom, 0.0f);
        Win3DVertex3f(right, rect.Bottom, 0.0f);
        Win3DVertex3f(right, rect.Top, 0.0f);
        Win3DVertex3f(rect.Left, rect.Top, 0.0f);
    }

    void SetReticleBarColor(ColorRGBA8 const& colour, bool dimmed)
    {
        if (dimmed)
        {
            Win3DColor4Ub((unsigned char)(((int)colour.r * 3) / 4),
                          (unsigned char)(((int)colour.g * 3) / 4),
                          (unsigned char)(((int)colour.b * 3) / 4), 0xff);
        }
        else
        {
            Win3DColor4Ub(colour.r, colour.g, colour.b, 0xff);
        }
    }

    Vector WithY(Vector const& p, float y)
    {
        return {p.x, y, p.z};
    }
} // namespace

// Meters to the hull, or km with one digit. A radius of 0 gives the distance to the centre.
// Retail: 0x004eef50
void CHUDTargetableObjects::DrawRangeLabel(float radius, int distance, Vector const* point)
{
    int range = distance;
    if (radius > 0.0f)
    {
        range = (int)((double)distance - radius);
        if (range < 0)
            range = 0;
    }

    char text[0x20];
    if (range <= s_RangeMetresLimit)
        FormatToBuffer(text, "%d M", range);
    else
        FormatToBuffer(text, "%d.%d K", range / METRES_PER_KILOMETRE,
                       (range % METRES_PER_KILOMETRE) / METRES_PER_TENTH_KILOMETRE);

    m_ReticleRangeText->SetNumberText(text);

    m_ReticleRangeText->SetPosition(point);
    m_ReticleRangeText->Draw();
}

ColorRGBA8 ContactMarkerColor(IObjRW const* object, bool waypoint)
{
    if (HUDCommIsWatchedObjectID(object->GetID()))
        return g_NNPaletteAmber;
    return waypoint ? NN_PALETTE_VIOLET : HUDTargetMarkerColor(object);
}

HUDTargetBars GetTargetBars(CObject const* object)
{
    HUDTargetBars bars;
    CSimple const* const simple = ObjectCast<CSimple>(object, CObject::CLASS_SIMPLE);
    if (simple == nullptr)
        return bars;

    CSolar const* const solar = ObjectCast<CSolar>(object, CObject::CLASS_SOLAR);
    bool const indestructible = solar != nullptr && solar->GetArchetype() != nullptr &&
        !static_cast<Archetype::CSolarArchetype const*>(solar->GetArchetype())->Destructible;
    bars.HasHealth = !indestructible && (simple->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0;
    bars.Health = (float)simple->GetRelativeHealth();

    CEqObj const* const eqObj = ObjectCast<CEqObj>(object, CObject::CLASS_EQ_OBJ);
    if (eqObj != nullptr)
    {
        float shieldMax = 0.0f;
        float shieldCur = 0.0f;
        HUDSampleShieldHitPoints(eqObj, &shieldMax, &shieldCur, &bars.HasShield);
        if (shieldMax > 0.0f)
            bars.Shield = shieldCur / shieldMax;
    }
    return bars;
}

// The brackets of a new target close in from the centre with a sound. Returns their part of the
// way, 1 at the end.
float CHUDTargetableObjects::AdvanceSelectPulse()
{
    if (m_SelectPulse >= s_SelectPulseSeconds)
        return 1.0f;
    if (m_SelectPulse == 0.0f)
        PlayOrRewindUISoundSlot(UI_SOUND_TARGET_EXPAND_BRACKETS);
    m_SelectPulse = (float)(GetClientFrameTimeCapped() + m_SelectPulse);
    return (std::min)(m_SelectPulse / s_SelectPulseSeconds, 1.0f);
}

// The brackets, bars and labels of a target on the screen.
// Retail: 0x004ef030
void CHUDTargetableObjects::DrawOnScreenTarget(IObjRW const* object, HUDContactRecord const* record)
{
    if ((record->TypeFlags & OBJ_SHIP_MASK) != 0 && !IsShipWithAffiliation(object))
        return;

    bool const waypointObject = HUDIsWaypointObjectID(object->GetID());
    bool const waypoint = waypointObject || (record->TypeFlags & OBJ_WAYPOINT) != 0;

    float scale = 1.0f - (1.0f - record->ScreenRadius / PROJECT_RADIUS_MAX) * RETICLE_SHRINK;
    float const pulse = AdvanceSelectPulse();
    if (pulse < 1.0f && scale > SELECT_PULSE_START_SCALE)
        scale = SELECT_PULSE_START_SCALE + (scale - SELECT_PULSE_START_SCALE) * pulse;

    Vector const p = ReticleLabelPoint(record->Screen.x, record->Screen.y);
    ColorRGBA8 const color = ContactMarkerColor(object, waypoint || record->OnBestPath);
    if (!waypoint)
        DrawTargetBrackets(record, p, scale, pulse, color);
    else if (m_WaypointTarget != nullptr)
        DrawWaypointTile(p, scale, color);

    Transform reticle;
    MatrixSetIdentity(reticle.rotation);
    reticle.rotation = ScaleMatrix(reticle.rotation, scale);
    reticle.translation = p;
    if (waypoint)
        reticle.translation += Vector{WAYPOINT_BARS_OFFSET_X, -WAYPOINT_BARS_OFFSET_Y, 0.0f};
    DrawReticleBars(reticle, GetTargetBars(object->Cobject()));

    // A waypoint has only the range and its name.
    float const reticleHeight = m_ReticleRect.Top;
    if ((record->TypeFlags & OBJ_WAYPOINT) != 0)
    {
        Vector const rangePoint = WithY(p, p.y + reticleHeight * 0.4f * scale);
        DrawRangeLabel(0.0f, (int)record->Distance, &rangePoint);
        Vector const captionPoint = WithY(p, p.y + reticleHeight * 0.8f * scale);
        DrawReticleLabel(m_ReticleRangeText,
                         record->AtWaypoint ? &m_WaypointLabel : &m_BestPathLabel, captionPoint);
        return;
    }

    Vector const rangePoint = WithY(p, p.y + reticleHeight * (0.5f - 0.1f) * scale);
    float radius = 0.0f;
    if (object->Cobject() != nullptr)
    {
        Vector radiusCenter;
        radius = object->Cobject()->GetPhysicalRadiusR(radiusCenter);
    }
    DrawRangeLabel(radius, (int)record->Distance, &rangePoint);

    CSimple const* const simple = ObjectCast<CSimple>(object->Cobject(), CObject::CLASS_SIMPLE);
    if (simple != nullptr)
        DrawTargetCaption(record, simple, p, scale, waypointObject);
    if (ObjectCast<CShip>(object->Cobject(), CObject::CLASS_SHIP) != nullptr)
        DrawShipToughness(object, p, scale);

    // By default not for solars.
    bool const leadMark = s_TargetLeadMark == TARGET_LEAD_MARK_ALWAYS ||
                          (s_TargetLeadMark == TARGET_LEAD_MARK_NOT_SOLARS &&
                           (record->TypeFlags & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0);
    if (leadMark)
        AddLeadMarker(object, HUDShipOfObjRw(GetPlayerObjRW()));
}

// Marked objects and those on the route also have a mark on each side.
void CHUDTargetableObjects::DrawTargetBrackets(HUDContactRecord const* record, Vector const& p, float scale,
                                               float pulse, ColorRGBA8 const& color)
{
    if (m_CurrentTargetCorner != nullptr)
        DrawReticleCorners(p, Vector{RETICLE_CORNER_X, RETICLE_CORNER_Y, 0.0f} * pulse, scale, color);

    if (!record->WatchListed && !record->OnBestPath)
        return;
    Vector const hatOffset = {RETICLE_HAT_X * pulse, 0.0f, 0.0f};
    Vector const hatLeft = p - hatOffset;
    NNMontageDrawTileAt(m_CurrentTargetHat, &hatLeft, color, RETICLE_HAT_TILE_SIZE, MONTAGE_MIRROR_NONE, 0.0f);
    Vector const hatRight = p + hatOffset;
    NNMontageDrawTileAt(m_CurrentTargetHat, &hatRight, color, RETICLE_HAT_TILE_SIZE, MONTAGE_MIRROR_HORIZONTAL, 0.0f);
}

// One tile, mirrored for each corner.
void CHUDTargetableObjects::DrawReticleCorners(Vector const& p, Vector const& corner, float scale,
                                               ColorRGBA8 const& color)
{
    float const size = scale * RETICLE_CORNER_TILE_SIZE;
    Vector const topRight = p + corner;
    if (s_ShowTopRightCorner)
        NNMontageDrawTileAt(m_CurrentTargetCorner, &topRight, color, size, MONTAGE_MIRROR_HORIZONTAL, 0.0f);
    Vector const bottomLeft = p - corner;
    if (s_ShowBottomLeftCorner)
        NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomLeft, color, size, MONTAGE_MIRROR_VERTICAL, 0.0f);
    Vector const topLeft = p + Vector{-corner.x, corner.y, 0.0f};
    if (s_ShowTopLeftCorner)
        NNMontageDrawTileAt(m_CurrentTargetCorner, &topLeft, color, size, MONTAGE_MIRROR_NONE, 0.0f);
    Vector const bottomRight = p + Vector{corner.x, -corner.y, 0.0f};
    if (s_ShowBottomRightCorner)
        NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomRight, color, size, MONTAGE_MIRROR_BOTH, 0.0f);
}

// More transparent near the centre of the screen.
void CHUDTargetableObjects::DrawWaypointTile(Vector const& p, float scale, ColorRGBA8 const& color)
{
    float const size = scale * WAYPOINT_TILE_SIZE;
    float const centreDistanceSq = p.x * p.x + p.y * p.y;
    float const fade = std::clamp(
        (centreDistanceSq * WAYPOINT_FADE_FACTOR - WAYPOINT_FADE_START) * WAYPOINT_FADE_RATE, 0.0f, 1.0f);
    ColorRGBA8 waypointColor = color;
    waypointColor.a = (unsigned char)((1.0f - fade) * WAYPOINT_TILE_CENTRE_ALPHA + fade * 255.0f);
    NNMontageDrawTileAt(m_WaypointTarget, &p, waypointColor, size, MONTAGE_MIRROR_NONE, 0.0f);
}

void CHUDTargetableObjects::DrawReticleBars(Transform const& reticle, HUDTargetBars const& bars)
{
    // The bars are drawn with the transform of the reticle: background, fill and frame.
    Transform const modelView = MultiplyTransforms(reticle, Win3DGetCamera()->WorldXform);
    Win3DBindModelview(nullptr, &modelView);
    Win3DBegin(WIN3D_QUADS);
    Win3DColor4Ub(0, 0, 0, 0xff);

    if (bars.HasHealth)
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
    if (bars.HasShield)
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);

    if (bars.HasHealth && bars.Health > 0.0f)
    {
        SetReticleBarColor(NN_PALETTE_RED, false);
        EmitReticleBarQuad(m_ReticleHealthRect, bars.Health, true);
    }
    if (bars.HasShield && bars.Shield > 0.0f)
    {
        SetReticleBarColor(NN_PALETTE_BLUE, false);
        EmitReticleBarQuad(m_ReticleShieldsRect, bars.Shield, true);
    }
    Win3DEnd();

    if (bars.HasHealth)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(NN_PALETTE_RED, true);
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
        Win3DEnd();
    }
    if (bars.HasShield)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(NN_PALETTE_BLUE, true);
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);
        Win3DEnd();
    }
}

// The label is kept while the object, the amount of loot and the visit state are the same. The
// name of a trade lane can change its direction, so it is made again after some time.
void CHUDTargetableObjects::DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple,
                                              Vector const& p, float scale, bool waypointObject)
{
    CShip const* const ship = ObjectCast<CShip>(simple, CObject::CLASS_SHIP);
    bool const playerOwned = ship != nullptr && ship->GetOwnerPlayer() != NO_CLIENT_ID;
    FontString* const captionText = playerOwned ? &m_TargetInfoText : &m_TargetNameText;

    int lootUnits = 1;
    if (IsObjectClass(simple, CObject::CLASS_LOOT))
        lootUnits = (int)(static_cast<CLoot const*>(simple)->GetUnits());
    int visited = 1;
    if (HUDIsUnvisitedSolar(simple))
        visited = 0;
    bool const tradeLaneRing = (simple->GetType() & OBJ_TRADELANE_RING) != 0;
    bool const jumpGate = (simple->GetType() & OBJ_JUMP_GATE) != 0;

    if (m_NameCacheSimpleID != simple->GetID() || m_NameCacheLootUnits != lootUnits ||
        m_NameCacheVisited != visited)
    {
        // Ships, objects that belong to a base, trade lanes and jump gates show the second line
        // of the caption.
        bool const docked = IsObjectClass(simple, CObject::CLASS_EQ_OBJ) &&
                             static_cast<CEqObj const*>(simple)->GetBase() != NO_BASE_ID;
        HUDCaptionMode const mode =
            (ship != nullptr || docked || tradeLaneRing || jumpGate) ? CAPTION_LOCATION : CAPTION_NAME;
        std::wstring caption;
        if (HUDBuildObjectCaption(simple, caption, mode, false))
        {
            // An unvisited object shows its type, a ship its faction first.
            if (ship != nullptr)
                caption = HUDFactionPrefix(ship) + caption;
            else if (visited == 0)
                caption = GetIDsText(HUDObjectTypeIDs(simple));

            m_NameCacheVisited = visited;
            m_NameCacheSimpleID = simple->GetID();
            m_NameCacheLootUnits = lootUnits;
            m_NameCacheTimer = 0.0f;
            captionText->SetFont(playerOwned ? m_PlayerNameFont : m_SmallFont);
            captionText->SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
            captionText->SetText(caption.c_str());
        }
        else
        {
            m_NameCacheLootUnits = NAME_CACHE_NONE;
            m_NameCacheVisited = NAME_CACHE_NONE;
            m_NameCacheSimpleID = NO_OBJECT_ID;
            m_NameCacheTimer = 0.0f;
            captionText->ClearContents();
        }
    }

    // The caption of a trade lane ring is built again after TRADELANE_CAPTION_SECONDS.
    if (tradeLaneRing)
    {
        m_NameCacheTimer += (float)GetClientFrameTimeCapped();
        if (m_NameCacheTimer > TRADELANE_CAPTION_SECONDS)
            m_NameCacheSimpleID = NO_OBJECT_ID;
    }

    float const reticleHeight = m_ReticleRect.Top;
    float captionY = p.y + reticleHeight * (0.05f + 0.5f) * scale;
    if (waypointObject)
        captionY += 0.03f;
    DrawReticleLabel(m_ReticleRangeText, captionText, WithY(p, captionY));

    if (record->OnBestPath)
    {
        float const heightFraction = waypointObject ? 1.0f : 0.2f + 0.5f;
        DrawReticleLabel(m_ReticleRangeText, &m_BestPathLabel,
                         WithY(p, p.y + reticleHeight * heightFraction * scale));
    }
}

// No number for a value outside of the range.
void CHUDTargetableObjects::DrawShipToughness(IObjRW const* object, Vector const& p, float scale)
{
    int const toughness = object->GetToughness();
    if (toughness != m_CachedToughness)
    {
        std::wstring toughnessText;
        if (toughness >= 0 && toughness < TOUGHNESS_DISPLAY_LIMIT)
        {
            toughnessText = std::to_wstring(toughness);
            m_CachedToughness = toughness;
        }
        m_ToughnessText.SetFont(m_SmallFont);
        m_ToughnessText.SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
        m_ToughnessText.SetText(toughnessText.c_str());
    }
    Vector const offset = {m_ReticleRect.Width * (0.5f - 0.13f) * scale,
                           m_ReticleRect.Top * (0.5f - 0.16f) * scale, 0.0f};
    DrawReticleLabel(m_ReticleRangeText, &m_ToughnessText, p + offset);
}

// Nothing without a point where the shots of the player hit.
void CHUDTargetableObjects::AddLeadMarker(IObjRW const* object, CShip const* playerShip)
{
    Vector lead;
    if (playerShip == nullptr || !playerShip->GetTgtLeadFirePos(object, lead))
        return;
    HUDLeadMarker& marker = m_LeadMarkers.emplace_back();
    marker.Target.Set(object);
    marker.LeadWorld = lead;
    // A point that cannot be projected lies at 0, 0.
    GetClientSoundListenerObject()->ProjectVec(&marker.LeadScreen, &lead);
}
