// The marks on objects in space: brackets, waypoints, lead marks, the reticle of the target, the
// alert icons, and the pick with the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "HUDTargetableObjects.h"
#include "HUDTargetBase.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Decomp/BitCast.h"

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
    constexpr int LABEL_CAPACITY = 0x80;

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

    constexpr float LABEL_WIDTH = 0.171f;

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

    constexpr int NAME_CACHE_NONE = -1;

    constexpr int TOUGHNESS_NONE = -1;
    constexpr int TOUGHNESS_DISPLAY_LIMIT = 10000;
} // namespace

// Helpers local to this file.
namespace
{
    // The size of a bracket comes from the distance in radii of the object.
    constexpr float PROJECT_SCALE_MUL = 10.0f;
    constexpr float PROJECT_SCALE_GATE = 100.0f;
    constexpr double PROJECT_NUMER_NEAR_MUL = 10.0;
    constexpr double PROJECT_NUMER_NEAR_ADD = 2000.0;
    constexpr float PROJECT_RADIUS_MAX = 100.0f;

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
        DecompExtended::Enum("LeadMarks", "selected_target", &s_TargetLeadMark,
                           TARGET_LEAD_MARK_NOT_SOLARS, TARGET_LEAD_MARK_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Lead mark of the selected target: always (solars too), not_solars "
                           "(ships, loot, missiles, mines and other objects that are no solar), "
                           "never."),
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

    DecompExtended::Registration s_TargetableObjectsKeysRegistration(TARGETABLE_OBJECTS_KEYS);

    // The cursor is purple over a player who asks for a trade and pink over a member of the
    // group.
    void ApplyPlayerCursorColour(IObjRW* player, IObjInspect const* object)
    {
        if (object == nullptr)
            return;
        CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ClientGameobjKind::SHIP);
        if (gameobj == nullptr || !gameobj->IsPlayer())
            return;
        if ((static_cast<CClientShipGameobj*>(gameobj)->GetShipFlags() & SHIP_FLAG_TRADE_REQUEST) != 0)
        {
            MouseUseTargetCursorVariant(TARGET_CURSOR_TRADE_REQUEST, g_NNPalettePurple);
            return;
        }
        if (IsPlayerGroupMember(player, gameobj))
            MouseUseTargetCursorVariant(TARGET_CURSOR_GROUP_MEMBER, g_NNPalettePink);
    }

    void LoadLabelIDs(unsigned ids, wchar_t* buffer)
    {
        if (GetIDsStringWWithRawFallback(ids, buffer, LABEL_CAPACITY) == 0)
            buffer[0] = L'\0';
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
        alert->SetMeshColours(g_NNPaletteRed, g_NNPaletteRed);
        if (ids != 0)
            alert->SetToolTipIDs(ids);
        alert->Hide();
        return alert;
    }
} // namespace

CObject* CObjectOfObjRW(IObjRW* objRW)
{
    CBase const* const base = static_cast<IObjInspectImpl*>(objRW);
    return base != nullptr ? base->Cobject() : nullptr;
}

CClientGameobj* ParentSolarObject(CSolar const* solar)
{
    IDString const& parent = solar->GetParentNickname();
    return parent.IsEmpty() ? nullptr : ClientObjDB_FindObject(parent.ID, ClientGameobjKind::SOLAR);
}

bool IsShipWithAffiliation(IObjRW* object)
{
    CObject const* const shipObject = object->Cobject();
    if (shipObject == nullptr || !IsObjectClass(shipObject, CObject::CLASS_SHIP))
        return false;
    int const vibe = (int)(static_cast<CEqObj const*>(shipObject)->GetVibe());
    unsigned affiliation = 0;
    return Reputation::Vibe::GetAffiliation(vibe, affiliation, false) == VIBE_RESULT_OK;
}

CHUDTargetableObjects* g_HUDTargetableObjects = nullptr;

// Retail: 0x004e8fe0
CHUDTargetableObjects::CHUDTargetableObjects(INIReader& /*reader*/)
{
    std::memset(&m_WaypointRecord, 0, sizeof(m_WaypointRecord));
    m_WaypointRecord.Valid = true;
    std::memset(&m_BestPathRecord, 0, sizeof(m_BestPathRecord));
    m_BestPathRecord.Valid = true;
    m_HotIndex = 0;
    m_HotScreenRadius = 0.0f;
    m_RayHit.Object = nullptr;
    m_RayHit.Instance = INVALID_INSTANCE_INDEX;
    m_RayHit.Point = {0.0f, 0.0f, 0.0f};
    m_RayHit.Distance = 0.0f;

    CClientMeshHolder* const holders[] = {
        &m_TargetArrow, &m_TargetArrowHat, &m_TargetArrowPlayer, &m_TargetHealth, &m_TargetShields,
        &m_TargetArrowQuotes, &m_NonselectedArrow, &m_NonselectedArrowHat, &m_NonselectedArrowQuotes,
        &m_NonselectedPlayerArrow, &m_LootArrow, &m_Reticle, &m_ReticleQuotes, &m_ReticleArrows,
        &m_ReticleHealth, &m_ReticleShields, &m_WaypointReticle, &m_SelectedWaypoint,
        &m_NonselectedWaypoint,
    };
    for (int index = 0; index < (int)_countof(holders); ++index)
        holders[index]->Construct();

    g_HUDTargetableObjects = this;
    SetPosition(&Placement.translation);
    if (CWin3D::Create(nullptr, nullptr))
        RegisterEvent(USER_BUTTON0);
    CWin3D::SetName("Targetable_Objects");
    ClassName = "Targetable_Objects";

    m_WaypointRecord.IsWaypoint = true;
    m_BestPathRecord.IsBestPath = true;
    m_Scanner = nullptr;
    m_ScanEntries = nullptr;
    m_RayObject = nullptr;
    m_WaypointRecord.TypeFlags = OBJ_WAYPOINT;
    m_BestPathRecord.TypeFlags = OBJ_WAYPOINT;
    m_MissileBlinkTimer = MISSILE_BLINK_MIN_PERIOD;
    m_MissileBlinkPeriod = MISSILE_BLINK_MIN_PERIOD;
    m_MissileBlinkOn = true;
    m_TrailBlinkTimer = TRAIL_BLINK_PERIOD;
    m_TrailBlinkPeriod = TRAIL_BLINK_PERIOD;
    m_TrailBlinkOn = true;
    m_RadiationBlinkTimer = RADIATION_BLINK_SECONDS;
    m_RadiationBlinkOn = true;
    m_LagTimer = LAG_CHECK_SECONDS;
    m_LagBlinkOn = false;
    m_PickSubObjID = SUBOBJ_ID_NONE;
    m_PickID = 0;

    Vector const rangePos = {0.003f, 0.0f, 0.0f};
    m_ReticleRangeText = CreateTextControl("ReticleRangeText", "HudSmall", &rangePos, nullptr,
                                           LABEL_WIDTH, 0.03f, 1.0f, IDS_TARGET_RANGE,
                                           FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    m_ReticleRangeText->Hide();
    ColorRGBA8 const white = {0xff, 0xff, 0xff, 0xff};
    m_ReticleRangeText->SetColourOverride(white, true);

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

    m_Reticle.LoadFromPath("interface\\hud\\hud_reticle.3db", nullptr, true);
    m_ReticleQuotes.LoadFromPath("interface\\hud\\hud_reticle_quotes.3db", nullptr, true);
    m_ReticleArrows.LoadFromPath("interface\\hud\\hud_reticle_arrows.3db", nullptr, true);
    m_ReticleHealth.LoadFromPath("interface\\hud\\hud_reticle_health.3db", nullptr, true);
    m_ReticleShields.LoadFromPath("interface\\hud\\hud_reticle_shields.3db", nullptr, true);
    m_WaypointReticle.LoadFromPath("interface\\hud\\hud_waypointreticle.3db", nullptr, true);
    m_SelectedWaypoint.LoadFromPath("interface\\hud\\hud_selectedwaypoint.3db", nullptr, true);
    m_NonselectedWaypoint.LoadFromPath("interface\\hud\\hud_nonselectedwaypoint.3db", nullptr,
                                     true);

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

    m_MissileWarned = false;
    m_CurrentTargetCorner = FindButtonMontageTile(std::string("CurrentTargetCorner"));
    m_CurrentTargetHat = FindButtonMontageTile(std::string("CurrentTargetHat"));
    m_WaypointTarget = FindButtonMontageTile(std::string("WaypointTarget"));
    m_WaypointArrow = FindButtonMontageTile(std::string("WaypointArrow"));
    m_LootArrowTile = FindButtonMontageTile(std::string("LootArrow"));
    m_NSTargetArrow = FindButtonMontageTile(std::string("NSTargetArrow"));
    m_NSTargetHat = FindButtonMontageTile(std::string("NSTargetHat"));
    m_PlayerArrow = FindButtonMontageTile(std::string("PlayerArrow"));
    m_CurrentTargetArrow = FindButtonMontageTile(std::string("CurrentTargetArrow"));
    m_CurrentTargetArrowOutline = FindButtonMontageTile(std::string("CurrentTargetArrowOutline"));
    m_CurrentTargetArrowHat = FindButtonMontageTile(std::string("CurrentTargetArrowHat"));
    m_NSArrowBackground = FindButtonMontageTile(std::string("NSArrowBackground"));
    m_LootArrowBackground = FindButtonMontageTile(std::string("LootArrowBackground"));
    m_WaypointArrowBackground = FindButtonMontageTile(std::string("WaypointArrowBackground"));
    m_PlayerArrowBackground = FindButtonMontageTile(std::string("PlayerArrowBackground"));

    m_SmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");

    wchar_t caption[LABEL_CAPACITY];
    LoadLabelIDs(IDS_WAYPOINT, caption);
    m_WaypointLabel.SetFont(m_SmallFont);
    m_WaypointLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, HUD_PLANE_DEPTH);
    m_WaypointLabel.SetText(caption);
    LoadLabelIDs(IDS_MISSION_WAYPOINT, caption);
    m_BestPathLabel.SetFont(m_SmallFont);
    m_BestPathLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, HUD_PLANE_DEPTH);
    m_BestPathLabel.SetText(caption);

    m_NameCacheSimpleID = 0;
    m_NameCacheLootUnits = NAME_CACHE_NONE;
    m_NameCacheVisited = NAME_CACHE_NONE;
    m_CachedToughness = TOUGHNESS_NONE;
    m_NameCacheTimer = 0.0f;
    m_AimPoint.z = 0.0f;
    m_AimPoint.y = 0.0f;
    m_AimPoint.x = 0.0f;
    m_FireAttitudeFlag = false;
    m_FireAttitude = ATTITUDE_NEUTRAL;
    m_LastTargetID = 0;
    m_SelectPulse = 0.0f;
    m_PickPending = false;
}

// Retail: 0x004ea7b0
CHUDTargetableObjects::~CHUDTargetableObjects()
{
    m_WaypointLabel.ClearContents();
    m_BestPathLabel.ClearContents();
    m_TargetNameText.ClearContents();
    m_TargetInfoText.ClearContents();
    m_ToughnessText.ClearContents();

    for (std::pair<unsigned const, HUDNameLabel>& label : m_NameLabels)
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

    g_HUDTargetableObjects = nullptr;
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
    CShip* const ship =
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

    if (m_PickID == 0 && !m_PickPending)
        PickUnderCursor(false);

    m_PickPending = false;
    if (m_PickID == 0)
        return false;
    SpaceSendSetTarget(m_PickID, m_PickSubObjID);
    return true;
}

// Retail: 0x004f1da0
Vector* CHUDTargetableObjects::GetAimPoint(Vector* out) const
{
    *out = m_AimPoint;
    return out;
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
    if (g_HUDTargetableObjects == nullptr)
        return;
    if (!IsLetterboxVisible())
        return;
    g_HUDTargetableObjects->HideAlerts();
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

    IObjRW* const player = GetPlayerObjRW();
    Vector const& playerPos = player->GetPosition();
    double const dx = (double)playerPos.x - world->x;
    double const dy = (double)playerPos.y - world->y;
    double const dz = (double)playerPos.z - world->z;
    double const distance = std::sqrt(dx * dx + dz * dz + dy * dy);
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
    m_WaypointRecord.ObjectID = 0;
    if (GetPlayerWaypointCount() <= 0)
        return;
    PlayerWaypointRecord const* const waypoint = GetPlayerWaypoint(0);
    if (waypoint == nullptr || waypoint->SystemID != GetPlayerStarSystemID())
        return;

    Vector pos = waypoint->Pos;
    float radius = WAYPOINT_RADIUS;
    if (waypoint->ObjectID != 0)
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
    m_BestPathRecord.ObjectID = 0;
    if (BestPathGetWaypointCount() <= 0)
        return;
    BestPathWaypoint* const waypoint = BestPathGetWaypoint(0);
    if (waypoint == nullptr)
        return;

    Vector pos;
    unsigned system = 0;
    if (!waypoint->ResolvePosition(&pos, &system) || system != GetPlayerStarSystemID())
        return;
    m_BestPathRecord.World = pos;
    m_BestPathRecord.Valid = true;
    IObjRW* const object = waypoint->ResolveObject();
    m_BestPathRecord.ObjectID = (object != nullptr) ? object->GetID() : 0;
    m_BestPathRecord.OnScreen =
        ProjectContact(&pos, WAYPOINT_RADIUS, &m_BestPathRecord.Screen, &m_BestPathRecord.ScreenRadius,
                       &m_BestPathRecord.Distance);
    if (m_BestPathRecord.ScreenRadius < WAYPOINT_MIN_SCREEN_RADIUS)
        m_BestPathRecord.ScreenRadius = WAYPOINT_MIN_SCREEN_RADIUS;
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
    CShip* const playerShip = HUDShipOfObjRw(player);

    UpdateNavWaypointRecord();
    UpdateBestPathRecord();

    IObjRW* hotObject = nullptr;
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
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        IObjRW* const object =
            (watched != nullptr) ? ObjRwFromWatchable(watched) : nullptr;
        if (object == nullptr)
        {
            HUDContactRecord empty;
            std::memset(&empty, 0, sizeof(empty));
            m_Contacts.push_back(empty);
            continue;
        }

        HUDContactRecord blank;
        std::memset(&blank, 0, sizeof(blank));
        blank.Valid = true;
        m_Contacts.push_back(blank);
        HUDContactRecord& record = m_Contacts.back();
        record.TypeFlags = 0;
        record.Hot = false;
        record.WatchListed = false;
        if (playerShip == nullptr)
            continue;

        record.World = object->GetPosition();
        record.IsBestPath =
            m_BestPathRecord.Valid && object->GetID() == m_BestPathRecord.ObjectID;
        record.IsWaypoint =
            m_WaypointRecord.Valid && object->GetID() == m_WaypointRecord.ObjectID;
        record.ObjectID = object->GetID();

        unsigned type = 0;
        if (object->GetType(type) != 0)
            continue;
        CObject const* const target = object->Cobject();
        if (target != nullptr && IsObjectClass(target, CObject::CLASS_SHIP) &&
            static_cast<CShip const*>(target)->IsPlayer())
        {
            record.PlayerShip = true;
        }
        if (!s_MarkObjects || (type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
            continue;

        // Marked objects.
        ClientGameobjKind kind = ClientGameobjKind::NONE;
        if ((type & OBJ_SHIP_MASK) != 0)
            kind = ClientGameobjKind::SHIP;
        else if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
            kind = ClientGameobjKind::SOLAR;
        else if ((type & OBJ_LOOT) != 0)
            kind = ClientGameobjKind::LOOT;
        if (kind != ClientGameobjKind::NONE)
        {
            CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), kind);
            if (gameobj != nullptr)
                record.WatchListed = gameobj->GetWatchListed();
        }

        Vector const center = object->GetCenterOfMass();
        Vector partCenter;
        float const radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
        Vector screen;
        float screenRadius = 0.0f;
        float distance = 0.0f;
        if (!ProjectContact(&center, radius, &screen, &screenRadius, &distance))
        {
            record.TypeFlags = type;
            record.OnScreen = false;
            record.Distance = distance;
            continue;
        }

        record.TypeFlags = type;
        record.Screen = screen;
        record.ScreenRadius = screenRadius;
        record.Distance = distance;
        record.OnScreen = true;

        if (!CursorInBracket(screen, screenRadius, cursorX, cursorY))
            continue;

        // The larger bracket wins, and with the same size the closer object.
        bool take = false;
        if (hotObject != nullptr && !(screenRadius < m_HotScreenRadius) &&
            !(screenRadius == m_HotScreenRadius))
        {
            take = true;
        }
        else if (!(screenRadius == m_HotScreenRadius))
        {
            take = true;
        }
        else if (!(distance > hotDistance))
        {
            take = true;
        }
        if (!take)
            continue;

        m_HotIndex = index;
        hotObject = object;
        hotDistance = distance;
        m_HotScreenRadius = screenRadius;
    }

    if (m_HotIndex >= 0)
    {
        m_Contacts.data()[m_HotIndex].Hot = true;
        return;
    }

    if (playerShip != nullptr)
        PickRayContact(player);
}

// Takes the object that the ray hits when it is close enough for its size.
void CHUDTargetableObjects::PickRayContact(IObjRW* player)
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
    Vector const& playerPos = player->GetPosition();
    double const dx = (double)rayCenter.x - playerPos.x;
    double const dy = (double)rayCenter.y - playerPos.y;
    double const dz = (double)rayCenter.z - playerPos.z;
    double const ratio = std::sqrt(dx * dx + dz * dz + dy * dy) / rayRadius;
    if (!(ratio < RAY_PICK_MAX_RADII))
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
    unsigned const pickObjectID = pick->GetID();
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        if (watched == nullptr)
            continue;
        IObjRW* const object = ObjRwFromWatchable(watched);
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

// The object of the arrow at the border of the screen that is under the mouse. PickUnderCursor
// takes it first. 0 for none.
unsigned g_HUDPickOverrideID = 0;

// The waypoint whose arrow is under the mouse. PickUnderCursor uses it. Null for none.
HUDContactRecord const* g_HUDHoverRecord = nullptr;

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
        HUDCaptionMode const mode = (object->GetOwnerPlayer() == 0) ? CAPTION_NAME_AND_LOCATION : CAPTION_LOCATION;
        if (!HUDBuildObjectCaption(object, &info->Caption, mode, true))
        {
            return;
        }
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
    return !(value < limit);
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
    g_HUDHoverRecord = nullptr;
    IObjRW* const player = GetPlayerObjRW();
    CObject* const ignoreObject = ObjectCast<CObject>(CObjectOfObjRW(player), CObject::CLASS_OBJECT);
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
    CShip* const playerShip = HUDShipOfObjRw(player);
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
    IObjRW* const playerOrNull =
        (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP) ? player : nullptr;
    if (m_HotIndex < 0)
    {
        if (m_RayObject == nullptr)
            return nullptr;
        CClientGameobj* const rayGameobj = ClientObjDB_FindObject(m_RayObject->GetID(), ANY_GAMEOBJ_KIND);
        if (rayGameobj == nullptr)
            return nullptr;
        outAttitude = GetAttitudeClass(playerOrNull, rayGameobj);
        if (IsRayObjectOutOfRange(player) || IsFullyCloaked(m_RayObject))
            return nullptr;
        return rayGameobj;
    }

    IObjRW* contact = WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
    if (contact == nullptr)
        return nullptr;
    CObject const* const contactObject = contact->Cobject();
    if (contactObject != nullptr &&
        IsObjectClass(contactObject, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<CSolar const*>(contactObject));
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
bool CHUDTargetableObjects::IsRayObjectOutOfRange(IObjRW* player)
{
    if (m_Scanner == nullptr)
        return false;
    float const rangeLimit = m_Scanner->GetRadarRange();
    if (!(rangeLimit < g_DefaultRadarRange))
        return false;
    Vector center;
    float const radius = m_RayObject->GetPhysicalRadiusR(center);
    return std::fabs(LengthX87(center - player->GetPosition()) - radius) > rangeLimit;
}

// No tool tip for a cloaked ship.
void CHUDTargetableObjects::FeedToolTipUnderCursor(IObjRW* player)
{
    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    if (m_HotIndex < 0)
    {
        // The key of the tool tip differs from that of the same object as a contact.
        if (m_RayObject != nullptr && !IsRayObjectOutOfRange(player) && !IsFullyCloaked(m_RayObject))
            FeedObjectToolTip(&info, m_RayObject, (int)(~m_RayObject->GetID()));
        return;
    }

    // A part of a station counts as the station.
    IObjRW* const contact =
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
    bool TakesLeadMark(IObjRW* contact, IObjRW* player, unsigned typeFlags, bool hostile)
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

// The target and the object of the route are drawn by DrawTargetReticle.
// Retail: 0x004ebf70
void CHUDTargetableObjects::DrawContactMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    if (m_Scanner == nullptr || player == nullptr)
        return;
    CShip* const playerShip = HUDShipOfObjRw(player);
    if (playerShip == nullptr)
        return;

    unsigned targetID = 0;
    IObjRW* const shipTarget = playerShip->GetTarget();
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
        IObjRW* const contact = ObjRwFromWatchable(watched);
        if (contact == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.TypeFlags == 0)
            continue;
        if (contact->GetID() == targetID)
            continue;
        if (record.IsBestPath)
            continue;

        // Cyan while the player has no ship.
        ColorRGBA8 color = g_NNPaletteCyan;
        bool hostile = false;
        if (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP)
        {
            ColorRGBA8 reputation = {0, 0, 0, 0};
            HUDReputationColor(&reputation, player, contact);
            color = reputation;
            if (GetAttitudeClass(player, contact) == ATTITUDE_HOSTILE)
                hostile = true;
        }

        unsigned const typeFlags = record.TypeFlags;
        unsigned const lootFlag = typeFlags & OBJ_LOOT;
        if (lootFlag != 0)
            color = {0xff, 0xff, 0xff, 0xff};

        if (record.Hot)
        {
            // The object under the mouse pulses.
            if (!HUDIsMousePickBlocked())
            {
                ColorRGBA8 pulsed = {0, 0, 0, 0};
                NNUIPulseBlendFrom(&pulsed, color);
                color = pulsed;
            }
        }
        else
        {
            // An object that speaks in the comm window is amber.
            if (HUDCommIsWatchedObjectID(contact->GetID()))
                color = g_NNPaletteAmber;

            // Loot fades to half.
            float fade = s_MarkerFadeIntercept - record.Distance * s_MarkerFadeSlope;
            if (lootFlag != 0)
                fade *= 0.5f;
            if (!s_ShowUnhoveredMarkers)
                fade = 0.0f;
            color.a = (unsigned char)(color.a * std::clamp(fade, 0.0f, 1.0f));
        }

        if ((typeFlags & (OBJ_SHIP_MASK | OBJ_LOOT)) != 0 || record.IsBestPath || record.WatchListed)
            DrawContactBracket(&record, color, hostile, record.WatchListed);

        if (!record.OnScreen || !TakesLeadMark(contact, player, typeFlags, hostile))
            continue;
        Vector lead;
        if (!playerShip->GetTgtLeadFirePos(contact, lead))
            continue;

        // A point that cannot be projected lies at 0, 0.
        Vector leadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const camera = GetClientSoundListenerObject();
        camera->ProjectVec(&leadScreen, &lead);
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.Target.Set(contact);
        marker.LeadWorld = lead;
        marker.LeadScreen = leadScreen;
    }
}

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

    // "Faction - ". Nothing for a ship without a faction or with an empty short name.
    void AppendFactionPrefix(CShip const* ship, wchar_t* text)
    {
        int const vibe = (int)static_cast<CEqObj const*>(ship)->GetVibe();
        unsigned affiliation = 0;
        if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) != VIBE_RESULT_OK)
            return;
        unsigned const shortNameIDs = Reputation::GetShortName(affiliation);
        if (shortNameIDs == 0 || shortNameIDs == 0xffffffff || shortNameIDs == IDS_SHORT_NAME_BLANK ||
            shortNameIDs == IDS_SHORT_NAME_BLANK_2)
        {
            return;
        }
        wchar_t faction[0x80];
        if (GetIDsStringWWithRawFallback(shortNameIDs, faction, _countof(faction)) == 0)
            faction[0] = 0;
        if (wcslen(faction) > 1 || faction[0] != L' ')
        {
            wcscat(text, faction);
            wcscat(text, L" - ");
        }
    }
} // namespace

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

// The label of a player is made once for each ship.
void CHUDTargetableObjects::DrawPlayerNameLabel(CShip const* ship, Vector const& point)
{
    unsigned const key = ship->GetID();
    std::map<unsigned, HUDNameLabel>::iterator it = m_NameLabels.find(key);
    if (it == m_NameLabels.end())
    {
        it = m_NameLabels.emplace(std::piecewise_construct, std::forward_as_tuple(key),
                                  std::forward_as_tuple()).first;
        FontString* const label = &it->second.Text;

        wchar_t text[0x100];
        text[0] = 0;
        AppendFactionPrefix(ship, text);
        wcscat(text, ship->GetPilotName());

        label->SetFont(m_PlayerNameFont);
        label->SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
        label->SetText(text);
    }

    DrawReticleLabel(m_ReticleRangeText, &it->second.Text, point);
}

// Draws the waypoints, the contacts and the target. A target that is not on the scanner is drawn
// from its own data.
// Retail: 0x004ee260
void CHUDTargetableObjects::DrawTargetReticle()
{
    m_ReticleRangeText->Show();
    g_HUDPickOverrideID = 0;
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
    CShip* const playerShip = HUDShipOfObjRw(player);
    if (playerShip == nullptr)
        return;

    // A new target starts the closing brackets again.
    unsigned targetID = 0;
    bool waypointDone = false;
    IObjRW* const target = playerShip->GetTarget();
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
        m_LastTargetID = 0;
    }

    if (!waypointDone && m_WaypointRecord.Valid)
        DrawWaypoint(&m_WaypointRecord, &m_WaypointLabel);
    if (!targetIsBestPath && m_BestPathRecord.Valid)
        DrawWaypoint(&m_BestPathRecord, &m_BestPathLabel);

    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
        IObjRW* const contact =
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
        if (!(record.Distance < s_PlayerNameDistance))
            continue;
        Vector const point = ReticleLabelPoint(
            record.Screen.x, record.Screen.y - record.ScreenRadius - PLAYER_NAME_GAP);
        CObject const* const object = contact->Cobject();
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
            continue;
        CShip const* const ship = static_cast<CShip const*>(object);

        DrawPlayerNameLabel(ship, point);
    }

    IObjRW* const shipTarget = playerShip->GetTarget();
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
    DrawWaypointMarker(record, g_NNPaletteViolet);
    Vector const point = ReticleLabelPoint(
        record->Screen.x, record->Screen.y - record->ScreenRadius * WAYPOINT_LABEL_RADII);
    DrawReticleLabel(m_ReticleRangeText, label, point);
}

void CHUDTargetableObjects::DrawUnscannedTarget(IObjRW* shipTarget)
{
    HUDContactRecord targetRecord;
    std::memset(&targetRecord, 0, sizeof(targetRecord));
    targetRecord.Valid = true;
    shipTarget->GetType(targetRecord.TypeFlags);
    targetRecord.World = shipTarget->GetPosition();
    if ((targetRecord.TypeFlags & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(shipTarget->GetID(), ANY_GAMEOBJ_KIND);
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
    targetRecord.IsBestPath =
        m_BestPathRecord.Valid &&
        SameWorldPosition(shipTarget->GetPosition(), m_BestPathRecord.World);
    targetRecord.IsWaypoint =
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
    ICamera* const listener = GetClientSoundListenerObject();
    const Transform frame = listener->GetTransform();
    Vector const local = InverseTransformPoint(frame, record->World);

    Vector const arrowPos =
        EdgeArrowPoint(local, WAYPOINT_ARROW_EDGE_FRACTION, WAYPOINT_ARROW_EDGE_FRACTION);

    if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
    {
        ColorRGBA8 const background = {0x0c, 0x3e, 0x7a, 0xff};
        NNMontageDrawTileAt(m_WaypointArrowBackground, &arrowPos, background, WAYPOINT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, 0.0f);
        NNMontageDrawTileAt(m_WaypointArrow, &arrowPos, g_NNPaletteViolet, WAYPOINT_ARROW_TILE_SIZE, MONTAGE_MIRROR_NONE, 0.0f);
    }

    if (!IsCursorOverEdgeArrow(arrowPos, WAYPOINT_ARROW_PICK_SCALE))
        return;
    g_HUDHoverRecord = record;
    g_HUDPickOverrideID = 0;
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
        return MakeVector(p.x, y, p.z);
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

    char text[0x100];
    if (range <= s_RangeMetresLimit)
        sprintf(text, "%d M", range);
    else
        sprintf(text, "%d.%d K", range / METRES_PER_KILOMETRE,
                (range % METRES_PER_KILOMETRE) / METRES_PER_TENTH_KILOMETRE);

    m_ReticleRangeText->SetNumberText(text);

    m_ReticleRangeText->SetPosition(point);
    m_ReticleRangeText->Draw();
}

// Helpers local to this file.
namespace
{
    // No bar for solars that cannot be destroyed, and for moons and planets.
    bool ShowsHealthBar(CObject const* barObject)
    {
        if (barObject == nullptr || !IsObjectClass(barObject, CObject::CLASS_SIMPLE))
            return false;
        unsigned const classValue = (unsigned)barObject->ObjectClass;
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->GetArchetype() != nullptr &&
            !static_cast<Archetype::CSolarArchetype const*>(barObject->GetArchetype())->Destructible)
        {
            indestructible = true;
        }
        return !indestructible &&
               (static_cast<CSimple const*>(barObject)->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0;
    }
} // namespace

// The brackets, bars and labels of a target on the screen.
// Retail: 0x004ef030
void CHUDTargetableObjects::DrawOnScreenTarget(IObjRW* object, HUDContactRecord const* record)
{
    unsigned typeBits = record->TypeFlags;
    if ((typeBits & OBJ_SHIP_MASK) != 0 && !IsShipWithAffiliation(object))
        return;

    bool waypointObject = false;
    if (HUDIsWaypointObjectID(object->GetID()))
    {
        typeBits = OBJ_WAYPOINT;
        waypointObject = true;
    }
    IObjRW* const player = GetPlayerObjRW();
    bool const watched = HUDCommIsWatchedObjectID(object->GetID());
    bool const hat = record->WatchListed || record->IsBestPath;

    float scale = 1.0f - (1.0f - record->ScreenRadius / PROJECT_RADIUS_MAX) * RETICLE_SHRINK;
    Vector corner = {RETICLE_CORNER_X, RETICLE_CORNER_Y, 0.0f};
    Vector hatOffset = {RETICLE_HAT_X, 0.0f, 0.0f};

    // The brackets close in from the centre with a sound.
    if (m_SelectPulse < s_SelectPulseSeconds)
    {
        if (m_SelectPulse == 0.0f)
            PlayOrRewindUISoundSlot(UI_SOUND_TARGET_EXPAND_BRACKETS);
        m_SelectPulse = (float)(GetClientFrameTimeCapped() + m_SelectPulse);
        float const fraction = m_SelectPulse / s_SelectPulseSeconds;
        if (fraction < 1.0f)
        {
            if (scale > SELECT_PULSE_START_SCALE)
                scale = SELECT_PULSE_START_SCALE + (scale - SELECT_PULSE_START_SCALE) * fraction;
            corner *= fraction;
            hatOffset *= fraction;
        }
    }

    Vector const p = ReticleLabelPoint(record->Screen.x, record->Screen.y);

    Transform reticle;
    MatrixSetIdentity(reticle.rotation);
    reticle.rotation = ScaleMatrix(reticle.rotation, scale);
    reticle.translation = p;

    // An object that speaks in the comm window is amber.
    bool const waypoint = (typeBits & OBJ_WAYPOINT) != 0;
    ColorRGBA8 color;
    if (waypoint || record->IsBestPath)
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

    if (!waypoint)
    {
        if (m_CurrentTargetCorner != nullptr)
            DrawReticleCorners(p, corner, scale, color);
    }
    else if (m_WaypointTarget != nullptr)
    {
        DrawWaypointTile(p, scale, color);
    }

    if (hat && !waypoint)
    {
        Vector const hatLeft = p - hatOffset;
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatLeft, color, RETICLE_HAT_TILE_SIZE, MONTAGE_MIRROR_NONE, 0.0f);
        Vector const hatRight = p + hatOffset;
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatRight, color, RETICLE_HAT_TILE_SIZE, MONTAGE_MIRROR_HORIZONTAL, 0.0f);
    }

    bool const healthBar = ShowsHealthBar(object->Cobject());

    // The shield counts only when it has hit points at all.
    bool shieldActive = false;
    CSimple const* simple = static_cast<CSimple const*>(object->Cobject());
    if (simple != nullptr && !IsObjectClass(simple, CObject::CLASS_SIMPLE))
        simple = nullptr;
    float health = 0.0f;
    float shieldFraction = 0.0f;
    if (simple != nullptr)
    {
        health = simple->GetRelativeHealth();
        if (IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
        {
            float shieldMax = 0.0f;
            float shieldCur = 0.0f;
            HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(simple)),
                                     &shieldMax, &shieldCur, &shieldActive);
            if (shieldMax > 0.0f)
                shieldFraction = shieldCur / shieldMax;
        }
    }

    if (waypoint)
    {
        reticle.translation += Vector{WAYPOINT_BARS_OFFSET_X, -WAYPOINT_BARS_OFFSET_Y, 0.0f};
    }

    DrawReticleBars(reticle, healthBar, shieldActive, health, shieldFraction);

    // A waypoint has only the range and its name.
    unsigned const recordType = record->TypeFlags;
    float const reticleHeight = m_ReticleRect.Top;
    float const reticleWidth = m_ReticleRect.Width;
    if ((recordType & OBJ_WAYPOINT) != 0)
    {
        Vector const rangePoint = WithY(p, p.y + reticleHeight * 0.4f * scale);
        DrawRangeLabel(0.0f, (int)record->Distance, &rangePoint);
        Vector const captionPoint = WithY(p, p.y + reticleHeight * 0.8f * scale);
        DrawReticleLabel(m_ReticleRangeText,
                         record->IsWaypoint ? &m_WaypointLabel : &m_BestPathLabel, captionPoint);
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

    CObject const* const shipObject = object->Cobject();
    CShip const* const ship = ObjectCast<CShip>(shipObject, CObject::CLASS_SHIP);
    HUDWideText caption;
    caption.Text = nullptr;
    caption.Capacity = 0;
    bool const playerOwned =
        ship != nullptr && static_cast<CSimple const*>(ship)->GetOwnerPlayer() != 0;

    if (simple != nullptr)
    {
        DrawTargetCaption(record, simple, ship, playerOwned, caption, p, scale, reticleHeight, waypointObject);
    }

    if (ship != nullptr)
    {
        DrawShipToughness(object, p, scale, reticleHeight, reticleWidth);
    }

    // By default not for solars.
    bool const leadMark = s_TargetLeadMark == TARGET_LEAD_MARK_ALWAYS ||
                          (s_TargetLeadMark == TARGET_LEAD_MARK_NOT_SOLARS &&
                           (recordType & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0);
    if (leadMark)
    {
        AddLeadMarker(object, player);
    }

    if (caption.Text != nullptr)
        free(caption.Text);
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

void CHUDTargetableObjects::DrawReticleBars(Transform const& reticle, bool healthBar, bool shieldActive, float health,
                                            float shieldFraction)
{
    // The bars are drawn with the transform of the reticle: background, fill and frame.
    Transform const modelView = MultiplyTransforms(reticle, Win3DGetCamera()->WorldXform);
    Win3DBindModelview(nullptr, &modelView);
    Win3DBegin(WIN3D_QUADS);
    Win3DColor4Ub(0, 0, 0, 0xff);

    if (healthBar)
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
    if (shieldActive)
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);

    if (healthBar && health > 0.0f)
    {
        SetReticleBarColor(g_NNPaletteRed, false);
        EmitReticleBarQuad(m_ReticleHealthRect, health, true);
    }
    if (shieldActive && shieldFraction > 0.0f)
    {
        SetReticleBarColor(g_NNPaletteBlue, false);
        EmitReticleBarQuad(m_ReticleShieldsRect, shieldFraction, true);
    }
    Win3DEnd();

    if (healthBar)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(g_NNPaletteRed, true);
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
        Win3DEnd();
    }
    if (shieldActive)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(g_NNPaletteBlue, true);
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);
        Win3DEnd();
    }
}

// The label is kept while the object, the amount of loot and the visit state are the same. The
// name of a trade lane can change its direction, so it is made again after some time.
void CHUDTargetableObjects::DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple, CShip const* ship,
                                              bool playerOwned, HUDWideText& caption, Vector const& p, float scale,
                                              float reticleHeight, bool waypointObject)
{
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
                             static_cast<CEqObj const*>(simple)->GetBase() != 0;
        HUDCaptionMode const mode =
            (ship != nullptr || docked || tradeLaneRing || jumpGate) ? CAPTION_LOCATION : CAPTION_NAME;
        if (HUDBuildObjectCaption(simple, &caption, mode, false))
        {
            // An unvisited object shows its type, a ship its faction first.
            wchar_t text[0xf8];
            text[0] = 0;
            if (ship == nullptr)
            {
                if (visited == 0)
                {
                    wchar_t typeText[0x80];
                    if (GetIDsStringWWithRawFallback(HUDObjectTypeIDs(simple), typeText,
                                                     _countof(typeText)) == 0)
                        typeText[0] = 0;
                    wcscpy(text, typeText);
                }
                else
                {
                    wcscat(text, caption.Text);
                }
            }
            else
            {
                AppendFactionPrefix(ship, text);
                wcscat(text, caption.Text);
            }

            m_NameCacheVisited = visited;
            m_NameCacheSimpleID = simple->GetID();
            m_NameCacheLootUnits = lootUnits;
            m_NameCacheTimer = 0.0f;
            captionText->SetFont(playerOwned ? m_PlayerNameFont : m_SmallFont);
            captionText->SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
            captionText->SetText(text);
        }
        else
        {
            m_NameCacheLootUnits = NAME_CACHE_NONE;
            m_NameCacheVisited = NAME_CACHE_NONE;
            m_NameCacheSimpleID = 0;
            m_NameCacheTimer = 0.0f;
            captionText->ClearContents();
        }
    }

    // The caption of a trade lane ring is built again after TRADELANE_CAPTION_SECONDS.
    if (tradeLaneRing)
    {
        m_NameCacheTimer += (float)GetClientFrameTimeCapped();
        if (m_NameCacheTimer > TRADELANE_CAPTION_SECONDS)
            m_NameCacheSimpleID = 0;
    }

    float captionY = p.y + reticleHeight * (0.05f + 0.5f) * scale;
    if (waypointObject)
        captionY += 0.03f;
    DrawReticleLabel(m_ReticleRangeText, captionText, WithY(p, captionY));

    if (record->IsBestPath)
    {
        float const heightFraction = waypointObject ? 1.0f : 0.2f + 0.5f;
        DrawReticleLabel(m_ReticleRangeText, &m_BestPathLabel,
                         WithY(p, p.y + reticleHeight * heightFraction * scale));
    }
}

// No number for a value outside of the range.
void CHUDTargetableObjects::DrawShipToughness(IObjRW* object, Vector const& p, float scale, float reticleHeight,
                                              float reticleWidth)
{
    int const toughness = object->GetToughness();
    if (toughness != m_CachedToughness)
    {
        wchar_t toughnessText[0x80];
        toughnessText[0] = 0;
        if (toughness >= 0 && toughness < TOUGHNESS_DISPLAY_LIMIT)
        {
            swprintf(toughnessText, _countof(toughnessText), L"%d", toughness);
            m_CachedToughness = toughness;
        }
        m_ToughnessText.SetFont(m_SmallFont);
        m_ToughnessText.SetScale(LABEL_WIDTH, HUD_PLANE_DEPTH);
        m_ToughnessText.SetText(toughnessText);
    }
    Vector const offset = {reticleWidth * (0.5f - 0.13f) * scale,
                           reticleHeight * (0.5f - 0.16f) * scale, 0.0f};
    DrawReticleLabel(m_ReticleRangeText, &m_ToughnessText, p + offset);
}

void CHUDTargetableObjects::AddLeadMarker(IObjRW* object, IObjRW* player)
{
    CShip* const playerShip = HUDShipOfObjRw(player);
    Vector lead;
    if (playerShip->GetTgtLeadFirePos(object, lead))
    {
        Vector leadScreen = MakeVector(0.0f, 0.0f, 0.0f);
        ICamera* const camera = GetClientSoundListenerObject();
        camera->ProjectVec(&leadScreen, &lead);
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.Target.Set(object);
        marker.LeadWorld = lead;
        marker.LeadScreen = leadScreen;
    }
}

// Retail: 0x004eeea0
ColorRGBA8* HUDTargetMarkerColor(ColorRGBA8* outColour, IObjRW* object)
{
    ColorRGBA8 color = g_NNPaletteCyan;
    unsigned type = 0;
    if (object->GetType(type) == 0)
    {
        if ((type & OBJ_WAYPOINT) != 0)
        {
            color = g_NNPaletteViolet;
        }
        else if ((type & OBJ_LOOT) != 0)
        {
            color = {0xff, 0xff, 0xff, 0xff};
        }
        else if ((type & (OBJ_GUIDED | OBJ_MINE)) != 0)
        {
            color = g_NNPaletteRed;
        }
        else
        {
            IObjRW* const player = GetPlayerObjRW();
            if (player != nullptr && static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP)
            {
                ColorRGBA8 reputation = {0, 0, 0, 0};
                HUDReputationColor(&reputation, player, object);
                color = reputation;
            }
        }
    }
    *outColour = color;
    return outColour;
}

// Also true when the waypoint lies at the same position as the object.
// Retail: 0x004d4220
bool HUDIsWaypointObjectID(unsigned objectID)
{
    if (GetPlayerWaypointCount() > 0)
    {
        PlayerWaypointRecord* const waypoint = GetPlayerWaypoint(0);
        if (CHUD_Waypoint::GetInstance()->IsWaypointAt(&waypoint->Pos))
            return true;
        if (waypoint->ObjectID != 0 && waypoint->ObjectID == objectID)
            return true;
    }

    if (BestPathGetWaypointCount() <= 0)
        return false;
    BestPathWaypoint* const point = BestPathGetWaypoint(0);
    Vector position;
    unsigned system = 0;
    if (point->ResolvePosition(&position, &system) &&
        CHUD_Waypoint::GetInstance()->IsWaypointAt(&position))
    {
        return true;
    }
    IObjRW* const resolved = point->ResolveObject();
    if (resolved == nullptr)
        return false;
    return resolved->GetID() == objectID;
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUDTargetableObjects> s_TargetableFactory("Targetable_Objects");
} // namespace

void QueueHazardVoiceLine(unsigned voiceID)
{
    NNVoiceEnqueue(voiceID, false);
}
