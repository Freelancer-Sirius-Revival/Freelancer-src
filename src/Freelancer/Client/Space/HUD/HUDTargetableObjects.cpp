// The marks on objects in space: brackets, waypoints, lead marks, the reticle of the target, the
// alert icons, and the pick with the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "HUDTargetableObjects.h"
#include "HUDTargetBase.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Solar.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Archetype.h"
#include "DALib/Net.h"
#include "Core/GameOptions.h"
#include "Interface/UISounds.h"
#include "NeuroNet/NNMessaging.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Common/Reputation.h"
#include "Common/Fonts/FontImp.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
#include "HUDComm.h"
#include "Interface/EventHandler.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "HUD_Waypoint.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Letterbox.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"
#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"
#include "HUDTargetableObjectsInternal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <utility>

// Constants local to this file.
namespace
{

    // Meters for a waypoint without an object, and pixels.
    constexpr float WAYPOINT_RADIUS = 40.0f;
    constexpr float WAYPOINT_MIN_SCREEN_RADIUS = 30.0f;

    constexpr int NO_HOT_CONTACT = -1;
    constexpr float NO_HOT_SCREEN_RADIUS = 1.0e8f;

    constexpr float RADIATION_BLINK_SECONDS = 0.7f;

    constexpr float BRACKET_LINE_WIDTH = 2.0f;

    // The length of the lines of a bracket, as a fraction of its size. It gets smaller up to
    // PROJECT_RADIUS_MAX.
    constexpr float BRACKET_ARM_FRACTION = 0.2f;
    constexpr float BRACKET_ARM_FRACTION_DROP = 0.15f;

    // 0xRRGGBB for players that are marked.
    constexpr unsigned long WATCH_LISTED_BLUE = 0x000000ff;

} // namespace

// Helpers local to this file.
namespace
{
    // The size of a bracket comes from the distance in radii of the object.
    constexpr float PROJECT_SCALE_MUL = 10.0f;
    constexpr float PROJECT_SCALE_GATE = 100.0f;
    constexpr double PROJECT_NUMER_NEAR_MUL = 10.0;
    constexpr double PROJECT_NUMER_NEAR_ADD = 2000.0;

    // Size of the bracket of a distant object.
    float s_ProjectNumerFar = 3000.0f;

    // Pixels.
    float s_BracketRadiusMin = 10.0f;

    // The marks fade with the distance: alpha = intercept - meters * slope.
    float s_MarkerFadeIntercept = 1.25f;
    float s_MarkerFadeSlope = 0.0004f;

    // Marks without the mouse over them, all marks, and marks at all.
    bool s_ShowUnhoveredMarkers = true;
    bool s_DrawContactMarkers = true;
    bool s_MarkObjects = true;

    // Which other objects get a lead mark. A missile that follows the player always gets one.
    const int CONTACT_LEAD_MARKS_ALL = 0;
    const int CONTACT_LEAD_MARKS_HOSTILE = 1;
    const int CONTACT_LEAD_MARKS_MISSILES_ONLY = 2;
    int s_ContactLeadMarks = CONTACT_LEAD_MARKS_HOSTILE;

    const DecompExtended::EnumName CONTACT_LEAD_MARK_NAMES[] = {
        {"all", CONTACT_LEAD_MARKS_ALL},
        {"hostile", CONTACT_LEAD_MARKS_HOSTILE},
        {"missiles_only", CONTACT_LEAD_MARKS_MISSILES_ONLY},
    };

    const DecompExtended::Key TARGETABLE_OBJECTS_KEYS[] = {
        DecompExtended::Enum("LeadMarks", "other_contacts", &s_ContactLeadMarks,
                           CONTACT_LEAD_MARKS_HOSTILE, CONTACT_LEAD_MARK_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Contacts on screen with a lead mark. hostile: hostile ships and "
                           "mines. all: every ship and object except missiles. Missiles that "
                           "home in on the player always have one. Multiplayer advantage (all): "
                           "marks on every ship."),
        DecompExtended::Float("ContactMarkers", "far_size_factor", &s_ProjectNumerFar, 3000.0f,
                            DecompExtended::SIDE_CLIENT, "pixels x 100",
                            "Bracket size of a contact farther than ten of its own radii: the "
                            "screen radius is this x radius / (10 x distance), clamped to "
                            "[min_screen_radius, 100]; 3000 joins the near formula without a step.")
            .AtLeast(0.0),
        DecompExtended::Float("ContactMarkers", "min_screen_radius", &s_BracketRadiusMin, 10.0f,
                            DecompExtended::SIDE_CLIENT, "pixels",
                            "Smallest screen radius of a contact bracket; from this radius up to "
                            "100 the bracket's corner arms shorten.")
            .Range(0.0, 99.0),
        DecompExtended::Float("ContactMarkers", "alpha_at_zero_distance", &s_MarkerFadeIntercept,
                            1.25f, DecompExtended::SIDE_CLIENT, "alpha",
                            "Alpha of an idle contact's bracket at distance 0 before the clamp to "
                            "1 (halved for loot); at the defaults the bracket is opaque up to "
                            "625 m and gone at 3125 m."),
        DecompExtended::Float("ContactMarkers", "alpha_loss_per_metre", &s_MarkerFadeSlope,
                            0.0004f, DecompExtended::SIDE_CLIENT, "alpha per m",
                            "Alpha an idle contact's bracket loses per metre of distance; 0 keeps "
                            "it from fading."),
        DecompExtended::Bool("ContactMarkers", "show_unhovered", &s_ShowUnhoveredMarkers, true,
                           DecompExtended::SIDE_CLIENT,
                           "Contacts other than the target and the one under the mouse show "
                           "their bracket; false draws it fully transparent."),
        DecompExtended::Bool("ContactMarkers", "draw_markers", &s_DrawContactMarkers, true,
                           DecompExtended::SIDE_CLIENT,
                           "Contacts other than the target get brackets and lead marks; false "
                           "draws none."),
        DecompExtended::Bool("ContactMarkers", "mark_objects", &s_MarkObjects, true,
                           DecompExtended::SIDE_CLIENT,
                           "Create contact records for objects in space. Disabling "
                           "this removes brackets, lead marks and name labels."),
    };

    DecompExtended::Registration s_TargetableObjectsKeysRegistration(TARGETABLE_OBJECTS_KEYS);

    // The cursor is purple over a player who asks for a trade and pink over a member of the
    // group.
    void ApplyPlayerCursorColour(IObjRW const* player, IObjInspect const* object)
    {
        if (object == nullptr)
            return;
        CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ClientGameobjKind::SHIP);
        if (gameobj == nullptr || !gameobj->IsPlayer())
            return;
        if ((static_cast<CClientShipGameobj*>(gameobj)->GetShipFlags() & SHIP_FLAG_TRADE_REQUEST) != 0)
        {
            MouseUseTargetCursorVariant(TARGET_CURSOR_TRADE_REQUEST, NN_PALETTE_PURPLE);
            return;
        }
        if (IsPlayerGroupMember(player, gameobj))
            MouseUseTargetCursorVariant(TARGET_CURSOR_GROUP_MEMBER, NN_PALETTE_PINK);
    }

    // Without an id the icon has no tool tip.
    CWinControl* CreateAlert(CWinControl* parent, char const* name, char const* meshPath,
                            Vector const* position, unsigned ids)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        Vector const halfExtents = {0.018f, 0.018f, 0.0f};
        CWinControl* const alert = parent->CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name, meshPath, position,
            nullptr, &halfExtents, &zero);
        alert->SetMeshColours(NN_PALETTE_RED, NN_PALETTE_RED);
        if (ids != 0)
            alert->SetToolTipIDs(ids);
        alert->Hide();
        return alert;
    }
} // namespace

CClientGameobj* ParentSolarObject(CSolar const* solar)
{
    IDString const& parent = solar->GetParentNickname();
    return parent.IsEmpty() ? nullptr : ClientObjDB_FindObject((WorldObjectID)parent.ID, ClientGameobjKind::SOLAR);
}

bool IsShipWithAffiliation(IObjRW const* object)
{
    CObject const* const shipObject = object->Cobject();
    if (shipObject == nullptr || !IsObjectClass(shipObject, CObject::CLASS_SHIP))
        return false;
    int const vibe = (int)(static_cast<CEqObj const*>(shipObject)->GetVibe());
    ReputationGroupID affiliation = NO_AFFILIATION;
    return Reputation::Vibe::GetAffiliation(vibe, affiliation, false) == VIBE_RESULT_OK;
}

namespace
{
    // The kind of the objects that a mission can mark, NONE for the others.
    ClientGameobjKind MarkedObjectKind(unsigned type)
    {
        if ((type & OBJ_SHIP_MASK) != 0)
            return ClientGameobjKind::SHIP;
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
            return ClientGameobjKind::SOLAR;
        return (type & OBJ_LOOT) != 0 ? ClientGameobjKind::LOOT : ClientGameobjKind::NONE;
    }

    // While the HUD exists.
    CHUDTargetableObjects* s_HUDTargetableObjects = nullptr;
} // namespace

void CHUDTargetableObjects::LoadMeshes()
{
    m_TargetArrow.LoadFromPath("interface\\hud\\hud_targetarrow.3db", nullptr, true);
    m_TargetArrowHat.LoadFromPath("interface\\hud\\hud_targetarrowhat.3db", nullptr, true);
    m_TargetArrowPlayer.LoadFromPath("interface\\hud\\hud_targetarrowplayer.3db", nullptr,
                                   true);
    m_TargetHealth.LoadFromPath("interface\\hud\\hud_targethealth.3db", nullptr, true);
    m_TargetShields.LoadFromPath("interface\\hud\\hud_targetshields.3db", nullptr, true);
    m_TargetArrowQuotes.LoadFromPath("interface\\hud\\hud_targetarrowquotes.3db", nullptr,
                                   true);
    m_NonselectedArrow.LoadFromPath("interface\\hud\\hud_nonselectedarrow.3db", nullptr, true);
    m_NonselectedArrowHat.LoadFromPath("interface\\hud\\hud_nonselectedarrowhat.3db", nullptr,
                                     true);
    m_NonselectedPlayerArrow.LoadFromPath("interface\\hud\\hud_nonselectedplayerarrow.3db", nullptr, true);
    m_LootArrow.LoadFromPath("interface\\hud\\hud_lootarrow.3db", nullptr, true);
    m_NonselectedArrowQuotes.LoadFromPath("interface\\hud\\hud_nonselectedarrowquotes.3db", nullptr, true);
    m_Reticle.LoadFromPath("interface\\hud\\hud_reticle.3db", nullptr, true);
    m_ReticleQuotes.LoadFromPath("interface\\hud\\hud_reticle_quotes.3db", nullptr, true);
    m_ReticleArrows.LoadFromPath("interface\\hud\\hud_reticle_arrows.3db", nullptr, true);
    m_ReticleHealth.LoadFromPath("interface\\hud\\hud_reticle_health.3db", nullptr, true);
    m_ReticleShields.LoadFromPath("interface\\hud\\hud_reticle_shields.3db", nullptr, true);
    m_WaypointReticle.LoadFromPath("interface\\hud\\hud_waypointreticle.3db", nullptr, true);
    m_SelectedWaypoint.LoadFromPath("interface\\hud\\hud_selectedwaypoint.3db", nullptr, true);
    m_NonselectedWaypoint.LoadFromPath("interface\\hud\\hud_nonselectedwaypoint.3db", nullptr,
                                     true);
}

void CHUDTargetableObjects::MeasureMeshes()
{
    // The measures of the bars come from their meshes, in the order maxX, minX, maxY, minY, maxZ,
    // minZ. A mesh that is missing leaves the values of the one before.
    ClientMeshAABB extents;
    m_TargetHealth.QueryAABB(&extents);
    m_HealthBarRect.Left = extents.Values[1];
    m_HealthBarRect.Width = extents.Values[0] - extents.Values[1];
    m_HealthBarRect.Top = extents.Values[4];
    m_HealthBarRect.Bottom = extents.Values[5];
    m_TargetShields.QueryAABB(&extents);
    m_ShieldBarRect.Width = extents.Values[0] - extents.Values[1];
    m_ShieldBarRect.Bottom = extents.Values[5];
    m_ShieldBarRect.Left = extents.Values[1];
    m_ShieldBarRect.Top = extents.Values[4];

    m_WaypointReticle.QueryAABB(&extents);
    m_WaypointReticleWidth = extents.Values[0] - extents.Values[1];
    m_Reticle.QueryAABB(&extents);
    m_ReticleRect.Left = extents.Values[1];
    m_ReticleRect.Top = extents.Values[2] - extents.Values[3];
    m_ReticleRect.Bottom = extents.Values[3];
    m_ReticleRect.Width = extents.Values[0] - extents.Values[1];
    m_ReticleHealth.QueryAABB(&extents);
    m_ReticleHealthRect.Left = extents.Values[1];
    m_ReticleHealthRect.Width = extents.Values[0] - extents.Values[1];
    m_ReticleHealthRect.Top = extents.Values[2];
    m_ReticleHealthRect.Bottom = extents.Values[3];
    m_ReticleShields.QueryAABB(&extents);
    m_ReticleShieldsRect.Width = extents.Values[0] - extents.Values[1];
    m_ReticleShieldsRect.Left = extents.Values[1];
    m_ReticleShieldsRect.Bottom = extents.Values[3];
    m_ReticleShieldsRect.Top = extents.Values[2];
}

void CHUDTargetableObjects::FindTiles()
{
    m_CurrentTargetCorner = FindButtonMontageTile("CurrentTargetCorner");
    m_CurrentTargetHat = FindButtonMontageTile("CurrentTargetHat");
    m_WaypointTarget = FindButtonMontageTile("WaypointTarget");
    m_WaypointArrow = FindButtonMontageTile("WaypointArrow");
    m_LootArrowTile = FindButtonMontageTile("LootArrow");
    m_NSTargetArrow = FindButtonMontageTile("NSTargetArrow");
    m_NSTargetHat = FindButtonMontageTile("NSTargetHat");
    m_PlayerArrow = FindButtonMontageTile("PlayerArrow");
    m_CurrentTargetArrow = FindButtonMontageTile("CurrentTargetArrow");
    m_CurrentTargetArrowOutline = FindButtonMontageTile("CurrentTargetArrowOutline");
    m_CurrentTargetArrowHat = FindButtonMontageTile("CurrentTargetArrowHat");
    m_NSArrowBackground = FindButtonMontageTile("NSArrowBackground");
    m_LootArrowBackground = FindButtonMontageTile("LootArrowBackground");
    m_WaypointArrowBackground = FindButtonMontageTile("WaypointArrowBackground");
    m_PlayerArrowBackground = FindButtonMontageTile("PlayerArrowBackground");
}

// The label of a waypoint is twice as wide as its mesh.
void CHUDTargetableObjects::CreateLabels()
{
    m_SmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");

    m_WaypointLabel.SetFont(m_SmallFont);
    m_WaypointLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, HUD_PLANE_DEPTH);
    m_WaypointLabel.SetText(GetIDsText(IDS_WAYPOINT).c_str());
    m_BestPathLabel.SetFont(m_SmallFont);
    m_BestPathLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, HUD_PLANE_DEPTH);
    m_BestPathLabel.SetText(GetIDsText(IDS_MISSION_WAYPOINT).c_str());
}

void CHUDTargetableObjects::CreateAlerts()
{
    Vector const missilePos = {0.126f, 0.213f, -0.6f};
    m_MissileAlert = CreateAlert(this, "MissileAlert", "Interface\\hud\\HUD_missilealert.3db",
                               &missilePos, IDS_INCOMING_MISSILE);
    Vector const trailPos = {-0.126f, 0.213f, -0.6f};
    m_TrailAlert = CreateAlert(this, "TrailAlert", "Interface\\hud\\HUD_trailalert.3db", &trailPos,
                             IDS_TRAIL_ALERT);
    Vector const radiationPos = {0.126f, 0.177f, -0.6f};
    m_RadiationAlert = CreateAlert(this, "RadiationAlert", "Interface\\hud\\HUD_radiationalert.3db",
                                 &radiationPos, IDS_RADIATION_ALERT);
    Vector const lagPos = {-0.126f, 0.177f, -0.6f};
    m_LagAlert = CreateAlert(this, "LagAlert", "Interface\\multiplayer\\MULTI_lag.3db", &lagPos, 0);
}

// Retail: 0x004e8fe0
CHUDTargetableObjects::CHUDTargetableObjects(INIReader& /*reader*/)
    : m_MissileBlinkTimer(MISSILE_BLINK_MIN_PERIOD)
    , m_MissileBlinkPeriod(MISSILE_BLINK_MIN_PERIOD)
    , m_TrailBlinkTimer(TRAIL_BLINK_PERIOD)
    , m_TrailBlinkPeriod(TRAIL_BLINK_PERIOD)
    , m_RadiationBlinkTimer(RADIATION_BLINK_SECONDS)
    , m_LagTimer(LAG_CHECK_SECONDS)
    , m_NameCacheLootUnits(NAME_CACHE_NONE)
    , m_NameCacheVisited(NAME_CACHE_NONE)
    , m_CachedToughness(TOUGHNESS_NONE)
    , m_FireAttitude(ATTITUDE_NEUTRAL)
{
    m_WaypointRecord.Valid = true;
    m_WaypointRecord.AtWaypoint = true;
    m_WaypointRecord.TypeFlags = OBJ_WAYPOINT;
    m_BestPathRecord.Valid = true;
    m_BestPathRecord.OnBestPath = true;
    m_BestPathRecord.TypeFlags = OBJ_WAYPOINT;

    CClientMeshHolder* const holders[] = {
        &m_TargetArrow, &m_TargetArrowHat, &m_TargetArrowPlayer, &m_TargetHealth, &m_TargetShields,
        &m_TargetArrowQuotes, &m_NonselectedArrow, &m_NonselectedArrowHat, &m_NonselectedArrowQuotes,
        &m_NonselectedPlayerArrow, &m_LootArrow, &m_Reticle, &m_ReticleQuotes, &m_ReticleArrows,
        &m_ReticleHealth, &m_ReticleShields, &m_WaypointReticle, &m_SelectedWaypoint,
        &m_NonselectedWaypoint,
    };
    for (CClientMeshHolder* const holder : holders)
        holder->Construct();

    s_HUDTargetableObjects = this;
    SetPosition(&Placement.translation);
    if (CWin3D::Create(nullptr, nullptr))
        RegisterEvent(USER_BUTTON0);
    CWin3D::SetName("Targetable_Objects");
    ClassName = "Targetable_Objects";

    Vector const rangePos = {0.003f, 0.0f, 0.0f};
    m_ReticleRangeText = CreateTextControl("ReticleRangeText", "HudSmall", &rangePos, nullptr,
                                           LABEL_WIDTH, 0.03f, IDS_TARGET_RANGE, FONT_ALIGN_CENTER,
                                           NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_ReticleRangeText->Hide();
    ColorRGBA8 const white = {0xff, 0xff, 0xff, 0xff};
    m_ReticleRangeText->SetColourOverride(white, true);

    CreateAlerts();
    LoadMeshes();
    MeasureMeshes();
    FindTiles();
    CreateLabels();
}

// Retail: 0x004ea7b0
CHUDTargetableObjects::~CHUDTargetableObjects()
{
    m_WaypointLabel.ClearContents();
    m_BestPathLabel.ClearContents();
    m_TargetNameText.ClearContents();
    m_TargetInfoText.ClearContents();
    m_ToughnessText.ClearContents();

    for (std::pair<WorldObjectID const, HUDNameLabel>& label : m_NameLabels)
    {
        label.second.Text.ClearContents();
    }
    m_NameLabels.clear();

    m_TargetArrow.ReleaseWithAnim();
    m_TargetArrowHat.ReleaseWithAnim();
    m_TargetArrowPlayer.ReleaseWithAnim();
    m_TargetHealth.ReleaseWithAnim();
    m_TargetShields.ReleaseWithAnim();
    m_TargetArrowQuotes.ReleaseWithAnim();
    m_NonselectedArrow.ReleaseWithAnim();
    m_NonselectedPlayerArrow.ReleaseWithAnim();
    m_LootArrow.ReleaseWithAnim();
    m_NonselectedArrowHat.ReleaseWithAnim();
    m_NonselectedArrowQuotes.ReleaseWithAnim();
    m_Reticle.ReleaseWithAnim();
    m_ReticleQuotes.ReleaseWithAnim();
    m_ReticleArrows.ReleaseWithAnim();
    m_ReticleHealth.ReleaseWithAnim();
    m_ReticleShields.ReleaseWithAnim();
    m_WaypointReticle.ReleaseWithAnim();
    m_SelectedWaypoint.ReleaseWithAnim();
    m_NonselectedWaypoint.ReleaseWithAnim();

    s_HUDTargetableObjects = nullptr;
    m_LeadMarkers.clear();
}

// A target that is not a ship has no scanner.
// Retail: 0x004ead20
void CHUDTargetableObjects::SetTarget(IObjRW* target)
{
    CHUDItem::SetTarget(target);
    m_Scanner = nullptr;

    CWatchable const* const watched = CHUDItem::m_Target.Target();
    IObjRW* const objRW = ObjRwFromWatchable(watched);
    if (objRW == nullptr)
        return;

    CBase const* const base = static_cast<IObjInspectImpl*>(objRW);
    CShip const* const ship =
        (base != nullptr) ? ObjectCast<CShip>(base->Cobject(), CObject::CLASS_SHIP) : nullptr;
    if (ship == nullptr)
        return;
    CEquip const* const equip = ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER);
    m_Scanner = CEScanner::Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x004f17c0
bool CHUDTargetableObjects::Create(CWin3D* newParent, void* data)
{
    SetPosition(&Placement.translation);
    if (!CWin3D::Create(newParent, data))
        return false;
    RegisterEvent(USER_BUTTON0);
    return true;
}

// A press looks for the object, the release makes it the target. A double click does nothing.
// Retail: 0x004ed910
bool CHUDTargetableObjects::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;
    if (Win3DGetHover() != nullptr)
        return false;
    if (msgID != USER_BUTTON0)
        return false;
    if (IsMouseFlightHoldThresholdReached() && !IsMouseFlightLocked())
        return false;

    // Without a message of a waypoint that was hit.
    if (HUDCommandRecord()->KeyDown)
    {
        m_PickPending = PickUnderCursor(true);
        return false;
    }
    if (HUDCommandRecord()->DoubleClick)
        return false;

    if (m_PickID == NO_OBJECT_ID && !m_PickPending)
        PickUnderCursor(false);

    m_PickPending = false;
    if (m_PickID == NO_OBJECT_ID)
        return false;
    SpaceSendSetTarget(m_PickID, m_PickSubObjID);
    return true;
}

// Retail: 0x004f1da0
Vector HUDGetAimPoint()
{
    return s_HUDTargetableObjects->m_AimPoint;
}

void CHUDTargetableObjects::HideAlerts()
{
    m_MissileAlert->HideAndDeactivate();
    m_TrailAlert->HideAndDeactivate();
    m_RadiationAlert->HideAndDeactivate();
    m_LagAlert->HideAndDeactivate();
}

// Retail: 0x004ec400
void HUDTargetableObjectsHideAlertsInLetterbox()
{
    if (s_HUDTargetableObjects == nullptr)
        return;
    if (!IsLetterboxVisible())
        return;
    s_HUDTargetableObjects->HideAlerts();
}

// outDistance is always set, the others only when the point is on the screen.
// Retail: 0x004ecfd0
bool CHUDTargetableObjects::ProjectContact(Vector const* world, float radius, Vector* outScreen,
                                          float* outScreenRadius, float* outDistance)
{
    // The camera of the game.
    ICamera* const camera = GetClientSoundListenerObject();
    const Transform* const view = camera->GetViewTransform();
    Vector const worldPoint = {world->x, world->y, world->z};
    Vector const viewLocal = TransformPoint(*view, worldPoint);

    // Not in front of the near plane.
    float const negViewZ = -viewLocal.z;
    float const zNear = camera->GetZNear();
    bool onScreen = false;
    if (zNear <= negViewZ && camera->ProjectVec(outScreen, world))
    {
        int const maxX = (int)g_RenderSurfaceWidth - 1;
        int const maxY = (int)g_RenderSurfaceHeight - 1;
        bool clamped = false;
        if (outScreen->x < 0.0f)
        {
            outScreen->x = 0.0f;
            clamped = true;
        }
        else if ((float)maxX < outScreen->x)
        {
            outScreen->x = (float)maxX;
            clamped = true;
        }
        if (outScreen->y < 0.0f)
        {
            outScreen->y = 0.0f;
            clamped = true;
        }
        else if ((float)maxY < outScreen->y)
        {
            outScreen->y = (float)maxY;
            clamped = true;
        }
        onScreen = !clamped;
        outScreen->z = 0.0f;
    }

    IObjRW const* const player = GetPlayerObjRW();
    double const distance = LengthX87(player->GetPosition() - *world);
    *outDistance = (float)distance;
    if (!onScreen)
        return false;

    // An object that fills much of the screen gets a bracket that grows more slowly.
    double const scale = distance / radius * PROJECT_SCALE_MUL;
    double numer = s_ProjectNumerFar;
    if (scale < PROJECT_SCALE_GATE)
        numer = PROJECT_NUMER_NEAR_MUL * scale + PROJECT_NUMER_NEAR_ADD;
    double const screenRadius = numer / scale;
    *outScreenRadius = (float)screenRadius;
    if (screenRadius < s_BracketRadiusMin)
        *outScreenRadius = s_BracketRadiusMin;
    else if (screenRadius > PROJECT_RADIUS_MAX)
        *outScreenRadius = PROJECT_RADIUS_MAX;
    return true;
}

// The first waypoint of the player, when it lies in this system. A waypoint on an object has its
// position and size.
void CHUDTargetableObjects::UpdateNavWaypointRecord()
{
    m_WaypointRecord.OnScreen = false;
    m_WaypointRecord.Valid = false;
    m_WaypointRecord.ObjectID = NO_OBJECT_ID;
    if (GetPlayerWaypointCount() <= 0)
        return;
    PlayerWaypointRecord const* const waypoint = GetPlayerWaypoint(0);
    if (waypoint == nullptr || waypoint->SystemID != GetPlayerStarSystemID())
        return;

    Vector pos = waypoint->Pos;
    float radius = WAYPOINT_RADIUS;
    if (waypoint->ObjectID != NO_OBJECT_ID)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(waypoint->ObjectID, ANY_GAMEOBJ_KIND);
        if (gameobj != nullptr)
        {
            m_WaypointRecord.ObjectID = waypoint->ObjectID;
            CObject const* const object = CObjectOfObjRW(gameobj);
            radius = object->GetRadius();
            pos = object->GetPosition();
        }
    }
    m_WaypointRecord.World = pos;
    m_WaypointRecord.Valid = true;
    m_WaypointRecord.OnScreen =
        ProjectContact(&pos, radius, &m_WaypointRecord.Screen, &m_WaypointRecord.ScreenRadius,
                       &m_WaypointRecord.Distance);
    if (m_WaypointRecord.ScreenRadius < WAYPOINT_MIN_SCREEN_RADIUS)
        m_WaypointRecord.ScreenRadius = WAYPOINT_MIN_SCREEN_RADIUS;
}

// The first waypoint of the route, when it lies in this system.
void CHUDTargetableObjects::UpdateBestPathRecord()
{
    m_BestPathRecord.OnScreen = false;
    m_BestPathRecord.Valid = false;
    m_BestPathRecord.ObjectID = NO_OBJECT_ID;
    if (BestPathGetWaypointCount() <= 0)
        return;
    BestPathWaypoint const* const waypoint = BestPathGetWaypoint(0);
    if (waypoint == nullptr)
        return;

    Vector pos;
    StarSystemID system = NO_SYSTEM_ID;
    if (!waypoint->ResolvePosition(&pos, &system) || system != GetPlayerStarSystemID())
        return;
    m_BestPathRecord.World = pos;
    m_BestPathRecord.Valid = true;
    IObjRW const* const object = waypoint->ResolveObject();
    m_BestPathRecord.ObjectID = (object != nullptr) ? object->GetID() : NO_OBJECT_ID;
    m_BestPathRecord.OnScreen =
        ProjectContact(&pos, WAYPOINT_RADIUS, &m_BestPathRecord.Screen, &m_BestPathRecord.ScreenRadius,
                       &m_BestPathRecord.Distance);
    if (m_BestPathRecord.ScreenRadius < WAYPOINT_MIN_SCREEN_RADIUS)
        m_BestPathRecord.ScreenRadius = WAYPOINT_MIN_SCREEN_RADIUS;
}

HUDContactRecord CHUDTargetableObjects::MakeContactRecord(IObjRW const* object) const
{
    HUDContactRecord record;
    record.Valid = true;
    record.World = object->GetPosition();
    record.ObjectID = object->GetID();
    record.OnBestPath = m_BestPathRecord.Valid && record.ObjectID == m_BestPathRecord.ObjectID;
    record.AtWaypoint = m_WaypointRecord.Valid && record.ObjectID == m_WaypointRecord.ObjectID;

    unsigned type = 0;
    if (object->GetType(type) != 0)
        return record;
    CShip const* const ship = ObjectCast<CShip>(object->Cobject(), CObject::CLASS_SHIP);
    record.PlayerShip = ship != nullptr && ship->IsPlayer();
    if (!s_MarkObjects || (type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
        return record;

    // Marked objects.
    ClientGameobjKind const kind = MarkedObjectKind(type);
    if (kind != ClientGameobjKind::NONE)
    {
        CClientGameobj const* const gameobj = ClientObjDB_FindObject(record.ObjectID, kind);
        record.WatchListed = gameobj != nullptr && gameobj->GetWatchListed();
    }

    Vector const center = object->GetCenterOfMass();
    Vector partCenter;
    float const radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
    record.TypeFlags = type;
    record.OnScreen = ProjectContact(&center, radius, &record.Screen, &record.ScreenRadius, &record.Distance);
    return record;
}

// Makes the list of contacts and finds the one under the mouse. A bracket under the mouse comes
// before the object that the ray hits.
// Retail: 0x004ed180
void CHUDTargetableObjects::RebuildContacts()
{
    // A ship without a scanner has no contacts.
    static ScanList s_NoScans;
    m_ScanEntries = m_Scanner != nullptr ? &m_Scanner->Scans : &s_NoScans;
    m_Contacts.clear();

    IObjRW* const player = GetPlayerObjRW();
    bool const hasShip = HUDShipOfObjRw(player) != nullptr;

    UpdateNavWaypointRecord();
    UpdateBestPathRecord();

    float hotDistance = 0.0f;
    m_HotScreenRadius = NO_HOT_SCREEN_RADIUS;
    m_HotIndex = NO_HOT_CONTACT;
    m_RayObject = nullptr;

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);

    // m_Contacts and the scan list have the same indices. An entry whose object is gone gets an
    // empty record. Freelancer 1.1 leaves it out, so the indices no longer match.
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        IObjRW const* const object = WatchedObject(m_ScanEntries->GetEntries()[index]);
        HUDContactRecord& record = m_Contacts.emplace_back();
        record.Valid = object != nullptr;
        if (object == nullptr || !hasShip)
            continue;
        record = MakeContactRecord(object);
        if (!record.OnScreen || !CursorInBracket(record.Screen, record.ScreenRadius, cursorX, cursorY))
            continue;

        // The last bracket wins, and among brackets of the same size the closest object.
        if (record.ScreenRadius == m_HotScreenRadius && record.Distance > hotDistance)
            continue;
        m_HotIndex = index;
        hotDistance = record.Distance;
        m_HotScreenRadius = record.ScreenRadius;
    }

    if (m_HotIndex != NO_HOT_CONTACT)
        m_Contacts[m_HotIndex].Hot = true;
    else if (hasShip)
        PickRayContact(player);
}

// Takes the object that the ray hits when it is close enough for its size.
void CHUDTargetableObjects::PickRayContact(IObjRW const* player)
{
    CObject* const rayTarget = m_RayHit.Object;
    if (rayTarget == nullptr)
        return;
    if (!IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
        return;
    CSimple* pick = static_cast<CSimple*>(rayTarget);
    if ((pick->GetType() & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
        return;
    Vector rayCenter;
    float const rayRadius = rayTarget->GetPhysicalRadiusR(rayCenter);
    if (LengthX87(rayCenter - player->GetPosition()) / rayRadius >= RAY_PICK_MAX_RADII)
        return;

    // A part of a station counts as the station.
    if (IsObjectClass(rayTarget, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<CSolar*>(rayTarget));
        if (parent != nullptr)
        {
            CObject* const parentObject = CObjectOfObjRW(parent);
            if (parentObject == nullptr)
                return;
            if (!IsObjectClass(parentObject, CObject::CLASS_SOLAR))
                return;
            pick = static_cast<CSimple*>(parentObject);
        }
    }

    m_RayObject = pick;
    WorldObjectID const pickObjectID = pick->GetID();
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        if (watched == nullptr)
            continue;
        IObjRW const* const object = ObjRwFromWatchable(watched);
        if (object == nullptr)
            continue;
        if (object->GetID() == pickObjectID)
        {
            m_HotIndex = index;
            m_Contacts.data()[index].Hot = true;
            return;
        }
    }
}

// Helpers local to this file.
namespace
{
    // An unvisited solar only shows its type. unvisitedIDs is the key of its tool tip.
    void FeedObjectToolTip(ToolTipHoverInfo* info, CSimple const* object, int unvisitedIDs)
    {
        if (HUDIsUnvisitedSolar(object))
        {
            info->IDsAlt = (int)HUDObjectTypeIDs(object);
            if (info->IDsAlt == 0)
                return;
            info->IDs = unvisitedIDs;
            NNToolTipFeedHover(info);
            return;
        }
        HUDCaptionMode const mode = (object->GetOwnerPlayer() == NO_CLIENT_ID) ? CAPTION_NAME_AND_LOCATION : CAPTION_LOCATION;
        std::wstring caption;
        if (!HUDBuildObjectCaption(object, caption, mode, true))
            return;
        info->Caption.Assign(caption.c_str(), WIDE_LENGTH_TO_NUL);
        info->IDs = (int)object->GetID();
        info->IDsAlt = (int)GetObjectIDsName(object);
        NNToolTipFeedHover(info);
    }

    bool IsFullyCloaked(CObject const* object)
    {
        return IsObjectClass(object, CObject::CLASS_EQ_OBJ) &&
               static_cast<CEqObj const*>(object)->GetCloakPercentage() >= FULLY_CLOAKED_PERCENTAGE;
    }

    void SetAttitudeCursor(AttitudeClass attitude, char const* hostile, char const* neutral,
                           char const* friendly)
    {
        if (attitude == ATTITUDE_HOSTILE)
            MouseSetCursor(hostile, false);
        else if (attitude == ATTITUDE_NEUTRAL)
            MouseSetCursor(neutral, false);
        else if (attitude == ATTITUDE_FRIENDLY)
            MouseSetCursor(friendly, false);
    }
} // namespace

bool NotBelow(double value, float limit)
{
    return value >= limit;
}

// Finds the contacts and draws all marks. Sets the cursor and the tool tip for the object under
// the mouse.
// Retail: 0x004ec450
void CHUDTargetableObjects::Render(CSpaceCamera* /*camera*/, float /*deltaSeconds*/)
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_HUD) == 0 ||
        !GetClientMouseCursorDrawFlag() || GetPlayerObjRW() == nullptr)
    {
        HideAlerts();
        return;
    }

    // The ray leaves out the player's ship and cloaked ships.
    m_HoveredArrow = HoveredArrow::NONE;
    IObjRW* const player = GetPlayerObjRW();
    CObject const* const ignoreObject = ObjectCast<CObject>(CObjectOfObjRW(player), CObject::CLASS_OBJECT);
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    ICamera* const listener = GetClientSoundListenerObject();
    CameraRayPick(&m_RayHit, listener, (float)cursorX, (float)cursorY,
                  ignoreObject, true);

    m_LeadMarkers.clear();

    RebuildContacts();
    DrawContactMarkers();
    DrawTargetReticle();
    CollectLeadMarkers();

    // No lead marks in a trade lane or in cruise.
    CShip const* const playerShip = HUDShipOfObjRw(player);
    if (playerShip != nullptr && !playerShip->IsUsingTradelane() &&
        !playerShip->IsCruiseActive())
    {
        DrawLeadMarkers();
    }

    UpdateAimPoint();
    UpdateMissileAlert();
    UpdateTrailAlert();
    UpdateRadiationAlert();
    UpdateLagAlert();

    bool const overControl = Win3DGetHover() != nullptr;
    if (overControl)
        MouseSetCursor("Arrow", false);
    else
        UpdateCursor(player);

    // No tool tip of an object during mouse flight or when another one is shown.
    if (NNToolTipWasFedThisFrame())
        return;
    if (overControl)
        return;
    if (HUDIsMousePickBlocked())
        return;
    if (!IsMouseFlightUnlocked())
        return;
    if (IsMouseFlightHoldThresholdReached())
        return;
    FeedToolTipUnderCursor(player);
}

// Blinks while the ship is in a zone with radiation.
void CHUDTargetableObjects::UpdateRadiationAlert()
{
    double const radiationTimer = GetClientFrameTimeCapped() + m_RadiationBlinkTimer;
    m_RadiationBlinkTimer = (float)radiationTimer;
    if (NotBelow(radiationTimer, RADIATION_BLINK_SECONDS))
    {
        m_RadiationBlinkTimer = (float)(radiationTimer - RADIATION_BLINK_SECONDS);
        m_RadiationBlinkOn = !m_RadiationBlinkOn;
        m_RadiationAlert->SetVisible(IsHUDRadiationZoneWarningOn() && !m_RadiationBlinkOn);
    }
}

// The cursor shows the attitude of the object. While the player aims at something it is the
// cursor for that target.
void CHUDTargetableObjects::UpdateCursor(IObjRW* player)
{
    AttitudeClass attitude = ATTITUDE_NEUTRAL;
    IObjInspect const* const cursorObject = FindCursorObject(player, attitude);
    if (cursorObject != nullptr)
        SetAttitudeCursor(attitude, "hostile", "neutral", "friendly");
    else if (!m_FireAttitudeFlag)
        MouseSetCursor("Cross", false);

    if (m_FireAttitudeFlag)
    {
        SetAttitudeCursor(m_FireAttitude, "fire", "fire_neutral", "fire_friendly");
        ApplyPlayerCursorColour(player, ClientObjDB_FindObject(m_FireAttitudeID, ANY_GAMEOBJ_KIND));
    }
    else if (cursorObject != nullptr)
    {
        ApplyPlayerCursorColour(player, cursorObject);
    }
}

// Null for a cloaked ship. A part of a station counts as the station.
IObjInspect const* CHUDTargetableObjects::FindCursorObject(IObjRW* player, AttitudeClass& outAttitude)
{
    IObjRW const* const playerOrNull =
        (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP) ? player : nullptr;
    if (m_HotIndex < 0)
    {
        if (m_RayObject == nullptr)
            return nullptr;
        CClientGameobj const* const rayGameobj = ClientObjDB_FindObject(m_RayObject->GetID(), ANY_GAMEOBJ_KIND);
        if (rayGameobj == nullptr)
            return nullptr;
        outAttitude = GetAttitudeClass(playerOrNull, rayGameobj);
        if (IsRayObjectOutOfRange(player) || IsFullyCloaked(m_RayObject))
            return nullptr;
        return rayGameobj;
    }

    IObjRW const* contact = WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
    if (contact == nullptr)
        return nullptr;
    CObject const* const contactObject = contact->Cobject();
    if (contactObject != nullptr &&
        IsObjectClass(contactObject, CObject::CLASS_SOLAR))
    {
        CClientGameobj const* const parent = ParentSolarObject(static_cast<CSolar const*>(contactObject));
        if (parent != nullptr)
            contact = parent;
    }
    outAttitude = GetAttitudeClass(playerOrNull, contact);
    CObject const* const target = contact->Cobject();
    if (target != nullptr && IsFullyCloaked(target))
        return nullptr;
    return contact;
}

// Only a scanner with less range than g_DefaultRadarRange has a limit.
bool CHUDTargetableObjects::IsRayObjectOutOfRange(IObjRW const* player) const
{
    if (m_Scanner == nullptr)
        return false;
    float const rangeLimit = m_Scanner->GetRadarRange();
    if (rangeLimit >= g_DefaultRadarRange)
        return false;
    Vector center;
    float const radius = m_RayObject->GetPhysicalRadiusR(center);
    return std::fabs(LengthX87(center - player->GetPosition()) - radius) > rangeLimit;
}

// No tool tip for a cloaked ship.
void CHUDTargetableObjects::FeedToolTipUnderCursor(IObjRW const* player)
{
    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    if (m_HotIndex < 0)
    {
        // The key of the tool tip differs from that of the same object as a contact.
        if (m_RayObject != nullptr && !IsRayObjectOutOfRange(player) && !IsFullyCloaked(m_RayObject))
            FeedObjectToolTip(&info, m_RayObject, (int)~(unsigned)m_RayObject->GetID());
        return;
    }

    // A part of a station counts as the station.
    IObjRW const* const contact =
        WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
    CObject const* target = (contact != nullptr) ? contact->Cobject() : nullptr;
    if (target == nullptr || !IsObjectClass(target, CObject::CLASS_SIMPLE))
        return;
    if (IsObjectClass(target, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<CSolar const*>(target));
        if (parent != nullptr)
        {
            target = CObjectOfObjRW(parent);
            if (target == nullptr || !IsObjectClass(target, CObject::CLASS_SOLAR))
                return;
        }
    }
    if (!IsFullyCloaked(target))
    {
        CSimple const* const simple = static_cast<CSimple const*>(target);
        FeedObjectToolTip(&info, simple, (int)simple->GetID());
    }
}

// Helpers local to this file.
namespace
{
    Vector BracketCutPoint(Vector const& corner, Vector const& toward, float scale)
    {
        return corner + (toward - corner) * scale;
    }

    Vector MakeVector(float x, float y, float z)
    {
        Vector out = {x, y, z};
        return out;
    }

    void DrawBracketLine(Vector const& a, Vector const& b, unsigned long color,
                         unsigned long edgeColor)
    {
        Win3DImmedDrawLine(&a, &b, color, edgeColor, BRACKET_LINE_WIDTH);
    }

    // A line at the left and the right with a short slant at each end.
    void DrawBracketSideMarks(Vector const& screen, float radius, float arm, float inset,
                              unsigned long color, unsigned long edgeColor)
    {
        for (float const side : {-1.0f, 1.0f})
        {
            Vector const top = screen + Vector{side * radius, arm, 0.0f};
            Vector const bottom = screen + Vector{side * radius, -arm, 0.0f};
            float const across = -side * 2.0f * arm;
            DrawBracketLine(bottom, top, color, edgeColor);
            DrawBracketLine(bottom, bottom + Vector{across, inset, 0.0f}, color, edgeColor);
            DrawBracketLine(top, top + Vector{across, -inset, 0.0f}, color, edgeColor);
        }
    }

    // By default hostile ships, mines, and missiles that follow the player.
    bool TakesLeadMark(IObjRW const* contact, IObjRW const* player, unsigned typeFlags, bool hostile)
    {
        if ((typeFlags & OBJ_SHIP_MASK) != 0)
        {
            if (s_ContactLeadMarks == CONTACT_LEAD_MARKS_MISSILES_ONLY)
                return false;
            return hostile || s_ContactLeadMarks == CONTACT_LEAD_MARKS_ALL;
        }
        if ((typeFlags & OBJ_GUIDED) != 0)
        {
            IObjRW* contactTarget = nullptr;
            contact->GetTarget(contactTarget);
            return contactTarget != nullptr && contactTarget->GetID() == player->GetID();
        }
        if (s_ContactLeadMarks == CONTACT_LEAD_MARKS_MISSILES_ONLY)
            return false;
        return (typeFlags & OBJ_MINE) != 0 || s_ContactLeadMarks == CONTACT_LEAD_MARKS_ALL;
    }
} // namespace

// Hostile objects have cut corners. Players and marked objects have marks at the sides.
// Retail: 0x004eada0
void CHUDTargetableObjects::DrawContactBracket(HUDContactRecord const* record,
                                              ColorRGBA8 const& colour, bool hostile,
                                              bool watchListed)
{
    float const radius = record->ScreenRadius;
    if (radius == 0.0f)
        return;

    Vector const& screen = record->Screen;
    Vector const cornerNP = screen + Vector{-radius, radius, 0.0f};
    Vector const cornerPP = screen + Vector{radius, radius, 0.0f};
    Vector const cornerPN = screen + Vector{radius, -radius, 0.0f};
    Vector const cornerNN = screen + Vector{-radius, -radius, 0.0f};

    float const scale = BRACKET_ARM_FRACTION - (radius - s_BracketRadiusMin) * BRACKET_ARM_FRACTION_DROP /
                                                   (PROJECT_RADIUS_MAX - s_BracketRadiusMin);

    // 0xAARRGGBB, and the same without alpha for the edges of the lines.
    unsigned long edgeColor = ((unsigned long)colour.r << 16) |
                              ((unsigned long)colour.g << 8) |
                              (unsigned long)colour.b;
    unsigned long lineColor = ((unsigned long)colour.a << 24) | edgeColor;

    if (hostile)
    {
        Vector const cutA = BracketCutPoint(cornerNN, cornerPN, scale);
        Vector const cutB = BracketCutPoint(cornerNN, cornerNP, scale);
        DrawBracketLine(cutA, cutB, lineColor, edgeColor);
        Vector const leftLow = cutB;

        Vector const cutC = BracketCutPoint(cornerPP, cornerNP, scale);
        Vector const cutD = BracketCutPoint(cornerPP, cornerPN, scale);
        DrawBracketLine(cutC, cutD, lineColor, edgeColor);
        Vector const rightHigh = MakeVector(cutD.x, cutD.y + 1.0f, cutD.z);

        Vector const cutE = BracketCutPoint(cornerPN, cornerNN, scale);
        Vector const cutF = BracketCutPoint(cornerPN, cornerPP, scale);
        DrawBracketLine(cutE, cutF, lineColor, edgeColor);
        Vector const rightLow = cutF;

        Vector const cutG = BracketCutPoint(cornerNP, cornerNN, scale);
        Vector const cutH = BracketCutPoint(cornerNP, cornerPP, scale);
        Vector const leftHigh = MakeVector(cutG.x, cutG.y + 1.0f, cutG.z);
        DrawBracketLine(cutG, cutH, lineColor, edgeColor);

        if (watchListed)
        {
            DrawBracketLine(leftLow, leftHigh, lineColor, edgeColor);
            DrawBracketLine(rightLow, rightHigh, lineColor, edgeColor);
        }
    }
    else
    {
        DrawBracketLine(BracketCutPoint(cornerNN, cornerPN, scale), cornerNN, lineColor, edgeColor);
        DrawBracketLine(cornerNN, BracketCutPoint(cornerNN, cornerNP, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerPP, cornerNP, scale), cornerPP, lineColor, edgeColor);
        DrawBracketLine(cornerPP, BracketCutPoint(cornerPP, cornerPN, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerPN, cornerNN, scale), cornerPN, lineColor, edgeColor);
        DrawBracketLine(cornerPN, BracketCutPoint(cornerPN, cornerPP, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerNP, cornerNN, scale), cornerNP, lineColor, edgeColor);
        DrawBracketLine(cornerNP, BracketCutPoint(cornerNP, cornerPP, scale), lineColor, edgeColor);
    }

    if (record->PlayerShip)
    {
        if (watchListed)
        {
            lineColor = ((unsigned long)colour.a << 24) | WATCH_LISTED_BLUE;
            edgeColor = WATCH_LISTED_BLUE;
        }

        float const arm = scale * radius;
        DrawBracketSideMarks(screen, radius, arm, arm * 0.5f, lineColor, edgeColor);
    }
    else if (watchListed)
    {
        float const arm = scale * radius;
        DrawBracketSideMarks(screen, radius, arm, arm, lineColor, edgeColor);
    }
}

// Helpers local to this file.
namespace
{
    // The object under the mouse pulses, the others fade with the distance. An object that speaks in
    // the comm window is amber.
    ColorRGBA8 ContactBracketColor(IObjRW const* contact, HUDContactRecord const& record, ColorRGBA8 color)
    {
        if (record.Hot && HUDIsMousePickBlocked())
            return color;
        if (record.Hot)
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, color);
            return pulsed;
        }

        if (HUDCommIsWatchedObjectID(contact->GetID()))
            color = g_NNPaletteAmber;
        float fade = s_MarkerFadeIntercept - record.Distance * s_MarkerFadeSlope;
        if ((record.TypeFlags & OBJ_LOOT) != 0)
            fade *= 0.5f;
        if (!s_ShowUnhoveredMarkers)
            fade = 0.0f;
        color.a = (unsigned char)(color.a * std::clamp(fade, 0.0f, 1.0f));
        return color;
    }
} // namespace

// The target and the object of the route are drawn by DrawTargetReticle.
// Retail: 0x004ebf70
void CHUDTargetableObjects::DrawContactMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    if (m_Scanner == nullptr || player == nullptr)
        return;
    CShip const* const playerShip = HUDShipOfObjRw(player);
    if (playerShip == nullptr)
        return;

    WorldObjectID targetID = NO_OBJECT_ID;
    IObjRW const* const shipTarget = playerShip->GetTarget();
    if (shipTarget != nullptr)
        targetID = shipTarget->GetID();

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    CEngineLight::ClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);

    for (int index = 0; s_DrawContactMarkers && index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        if (watched == nullptr)
            continue;
        IObjRW const* const contact = ObjRwFromWatchable(watched);
        if (contact == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.TypeFlags == 0)
            continue;
        if (contact->GetID() == targetID)
            continue;
        if (record.OnBestPath)
            continue;

        bool const inShip = static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP;
        bool const hostile = inShip && GetAttitudeClass(player, contact) == ATTITUDE_HOSTILE;
        unsigned const typeFlags = record.TypeFlags;
        if ((typeFlags & (OBJ_SHIP_MASK | OBJ_LOOT)) != 0 || record.WatchListed)
        {
            // Cyan while the player has no ship.
            ColorRGBA8 color = inShip ? HUDReputationColor(player, contact) : g_NNPaletteCyan;
            if ((typeFlags & OBJ_LOOT) != 0)
                color = {0xff, 0xff, 0xff, 0xff};
            DrawContactBracket(&record, ContactBracketColor(contact, record, color), hostile, record.WatchListed);
        }

        if (record.OnScreen && TakesLeadMark(contact, player, typeFlags, hostile))
            AddLeadMarker(contact, playerShip);
    }
}

// Retail: 0x004ebde0
void CHUDTargetableObjects::DrawWaypointMarker(HUDContactRecord const* record,
                                              ColorRGBA8 const& colour)
{
    float const radius = record->ScreenRadius;
    Vector const& screen = record->Screen;
    float const negRadius = -radius;
    Vector const top = MakeVector(screen.x, screen.y + radius, screen.z);
    Vector const right = MakeVector(screen.x + radius, screen.y, screen.z);
    Vector const bottom = MakeVector(screen.x, negRadius + screen.y, screen.z);
    Vector const left = MakeVector(negRadius + screen.x, screen.y, screen.z);

    unsigned long const edgeColor = ((unsigned long)colour.r << 16) |
                                    ((unsigned long)colour.g << 8) |
                                    (unsigned long)colour.b;
    unsigned long const lineColor = ((unsigned long)colour.a << 24) | edgeColor;
    DrawBracketLine(top, right, lineColor, edgeColor);
    DrawBracketLine(right, bottom, lineColor, edgeColor);
    DrawBracketLine(bottom, left, lineColor, edgeColor);
    DrawBracketLine(left, top, lineColor, edgeColor);
}

// Retail: 0x004eeea0
ColorRGBA8 HUDTargetMarkerColor(IObjRW const* object)
{
    unsigned type = 0;
    if (object->GetType(type) != 0)
        return g_NNPaletteCyan;
    if ((type & OBJ_WAYPOINT) != 0)
        return NN_PALETTE_VIOLET;
    if ((type & OBJ_LOOT) != 0)
        return {0xff, 0xff, 0xff, 0xff};
    if ((type & (OBJ_GUIDED | OBJ_MINE)) != 0)
        return NN_PALETTE_RED;

    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP)
        return HUDReputationColor(player, object);
    return g_NNPaletteCyan;
}

// Also true when the waypoint lies at the same position as the object.
// Retail: 0x004d4220
bool HUDIsWaypointObjectID(WorldObjectID objectID)
{
    if (GetPlayerWaypointCount() > 0)
    {
        PlayerWaypointRecord const* const waypoint = GetPlayerWaypoint(0);
        if (CHUD_Waypoint::GetInstance()->IsWaypointAt(&waypoint->Pos))
            return true;
        if (waypoint->ObjectID != NO_OBJECT_ID && waypoint->ObjectID == objectID)
            return true;
    }

    if (BestPathGetWaypointCount() <= 0)
        return false;
    BestPathWaypoint const* const point = BestPathGetWaypoint(0);
    Vector position;
    StarSystemID system = NO_SYSTEM_ID;
    if (point->ResolvePosition(&position, &system) &&
        CHUD_Waypoint::GetInstance()->IsWaypointAt(&position))
    {
        return true;
    }
    IObjRW const* const resolved = point->ResolveObject();
    if (resolved == nullptr)
        return false;
    return resolved->GetID() == objectID;
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUDTargetableObjects> s_TargetableFactory("Targetable_Objects");
} // namespace

void QueueHazardVoiceLine(VoiceLineID lineID)
{
    NNVoiceEnqueue(lineID, false);
}
