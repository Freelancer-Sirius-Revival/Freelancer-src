// The player information window: the statistics, the factions and their info cards.
//
// Retail: freelancer.exe, class NN_PlayerInfo.

#include "NNPlayerInfo.h"
#include "Common/EqObjArchetype.h"

#include "Core/Player.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/Economy/NNDealer.h"
#include "NNModal.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "RendComp/RendComp.h"

#include "Common/Archetype.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/FixedString.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

CWinfactory<CNNPlayerInfo> g_NNPlayerInfoFactory("NN_PlayerInfo");

CNNPlayerInfo* g_NNPlayerInfo = nullptr;

namespace
{
    char const INFO_WINDOW_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const CLOSE_BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    char const UNFRIENDLY_BAR_MESH[] = "Interface\\NeuroNet\\Inventory\\PSTAT_grandienthate.3db";
    char const FRIENDLY_BAR_MESH[] = "Interface\\NeuroNet\\Inventory\\PSTAT_grandientlove.3db";

    // [PlayerInfo] always_listed_factions: nicknames, separated by commas.
    char s_AlwaysListedFactions[0x100] = "li_p_grp";

    const DecompExtended::Key PLAYER_INFO_KEYS[] = {
        DecompExtended::Text("PlayerInfo", "always_listed_factions", s_AlwaysListedFactions,
                           "li_p_grp", DecompExtended::SIDE_CLIENT,
                           "Groups the reputation screen lists from the start, by nickname of "
                           "at most 15 characters: the client marks them visited and tells the "
                           "server, which keeps the mark in the save.")
            .List(),
    };

    DecompExtended::Registration s_PlayerInfoKeysRegistration(PLAYER_INFO_KEYS);

    bool IsMultiplayerHiddenStat(unsigned stat)
    {
        return stat == PLAYER_STAT_NEXT_LEVEL;
    }

    // Puts the player's own faction last.
    constexpr double OWN_FACTION_SORT_BONUS = 10.0;
    // The next-level requirement of a player at the highest level.
    constexpr int MAX_LEVEL_REQUIREMENT = 0x7fffffff;
    // The timer starts at this value, so the first Draw sends a request.
    constexpr double STATS_REQUEST_INTERVAL_SECONDS = 1.0;
    // In front of the bar.
    constexpr float BAR_SHADE_DEPTH = 0.001f;

    wchar_t const INT_FORMAT[] = L"%d";
    wchar_t const TIME_FORMAT[] = L"%.02d:%.02d:%.02d";

    // An entry of HEADING_IDS that adds space instead of a row.
    constexpr unsigned HEADING_GAP = 1;
    unsigned const HEADING_IDS[] = {
        IDS_PLAYER_INFO_LEVEL, IDS_PLAYER_INFO_WORTH, IDS_PLAYER_INFO_NEXT_LEVEL,
        HEADING_GAP,
        IDS_PLAYER_INFO_MISSIONS, IDS_PLAYER_INFO_TOTAL_KILLS, IDS_PLAYER_INFO_PLAY_TIME,
        IDS_PLAYER_INFO_SYSTEMS_VISITED, IDS_PLAYER_INFO_BASES_VISITED, IDS_PLAYER_INFO_JUMP_HOLES,
        HEADING_GAP,
        IDS_PLAYER_INFO_FIGHTERS_KILLED, IDS_PLAYER_INFO_FREIGHTERS_KILLED,
        IDS_PLAYER_INFO_TRANSPORTS_KILLED, IDS_PLAYER_INFO_BATTLESHIPS_KILLED,
        0
    };

    void SetScratchText(CWinControl* control)
    {
        control->SetText(g_NNTextScratchB);
    }

    void SetIntText(CWinControl* control, int value)
    {
        _swprintf(g_NNTextScratchB, INT_FORMAT, value);
        SetScratchText(control);
    }

    // NO_AFFILIATION in single player.
    unsigned PlayerAffiliation()
    {
        unsigned affiliation = NO_AFFILIATION;
        if (!SinglePlayer())
        {
            int const playerVibe = GetPlayerRepVibe();
            Reputation::Vibe::GetAffiliation(playerVibe, affiliation, false);
        }
        return affiliation;
    }

    // Begins a quad in the frame of bar; the caller adds the corners.
    void BindBarFrame(CWinControl const* bar)
    {
        Transform frame;
        frame.rotation = bar->Placement.rotation;
        frame.translation.x = bar->Offset.x + bar->Placement.translation.x;
        frame.translation.y = bar->Offset.y + bar->Placement.translation.y;
        frame.translation.z = bar->Offset.z + bar->Placement.translation.z;
        Win3DBindModelview(nullptr, &frame);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(2, 4);
        Win3DColor4Ub(0, 0, 0, 0x0a);
        Win3DBegin(WIN3D_QUADS);
    }

    // Leaves the depth test at D3DCMP_ALWAYS.
    void DrawBarShade(CWinControl const* bar, float edgeX, float endX)
    {
        float const halfY = bar->HalfExtents.y;
        IRenderPipeline* const pipe = DALib::g_Pipeline;
        pipe->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
        BindBarFrame(bar);
        Win3DVertex3f(edgeX, halfY, BAR_SHADE_DEPTH);
        Win3DVertex3f(edgeX, -halfY, BAR_SHADE_DEPTH);
        Win3DVertex3f(endX, -halfY, BAR_SHADE_DEPTH);
        Win3DVertex3f(endX, halfY, BAR_SHADE_DEPTH);
        Win3DEnd();
    }
} // namespace

CNNPlayerInfo::CNNPlayerInfo()
    : m_CloseButton(nullptr)
    , m_PlayerStatsTitle(nullptr)
    , m_Scroll(nullptr)
    , m_FactionInfoCard(nullptr)
    , m_CloseInfocardButton(nullptr)
    , m_CloseInfocardText(nullptr)
    , m_FactionCount(0)
    , m_FirstRow(0)
    , m_StatsRequestTimer(0.0f)
{
    for (int row = 0; row < FACTION_ROWS; ++row)
    {
        m_FactionFrames[row] = nullptr;
        m_FactionNames[row] = nullptr;
        m_UnfriendlyBars[row] = nullptr;
        m_FriendlyBars[row] = nullptr;
    }
    for (int stat = 0; stat < PLAYER_STAT_COUNT; ++stat)
    {
        m_StatValues[stat] = nullptr;
        m_StatHeadings[stat] = nullptr;
    }

    // These factions are listed before the player meets them.
    char name[0x40];
    char const* cursor = s_AlwaysListedFactions;
    while ((cursor = DecompExtended::NextListItem(cursor, name, sizeof(name))) != nullptr)
    {
        FixedString<16> groupName;
        groupName = name;
        SetPlayerVisitFlags(Reputation::GetID(groupName), VISIT_SHOWN | VISIT_FACTION, true);
    }

    g_NNPlayerInfo = this;
}

// Retail: 0x004a7870
CNNPlayerInfo::~CNNPlayerInfo()
{
    g_NNPlayerInfo = nullptr;
}

void CNNPlayerInfo::CreateFactionRow(int row)
{
    char controlName[0x80];

    float const rowY = -0.01f - (float)row * 0.068f;

    sprintf(controlName, "PlayerInfoFactionFrame%d", row);
    {
        Vector const position = {-0.231f, rowY + 0.149f, 0.0f};
        Vector const half = {0.173f, 0.034f, 0.0f};
        m_FactionFrames[row] = CreateWireButtonControl(
            WIRE_FLAGS_NONE, controlName, "ui_item_select", &position, &half, NO_TOOL_TIP,
            NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    sprintf(controlName, "PlayerInfoFactionName%d", row);
    {
        Vector const position = {-0.22500001f, rowY + 0.16f, 0.0f};
        m_FactionNames[row] = CreateTextControl(controlName, "ItemName", &position, nullptr,
                                                0.358f, 0.04f, 1.5f, NO_TEXT, FONT_ALIGN_CENTER,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    float const barY = rowY + 0.134f;
    Vector const half = {0.061f, 0.014f, 0.0f};
    Vector const zero = {0.0f, 0.0f, 0.0f};

    sprintf(controlName, "PlayerInfoUnfriendlyBar%d", row);
    {
        Vector const position = {-0.292f, barY, 0.0f};
        m_UnfriendlyBars[row] = CreateStaticControl(
            STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, controlName,
            UNFRIENDLY_BAR_MESH, &position, nullptr, &half, &zero);
    }
    ColorRGBA8 colour = g_HUDChromeColorRGBA;
    colour.a = (unsigned char)(colour.a / 3);
    m_UnfriendlyBars[row]->SetMeshColours(colour, colour);

    sprintf(controlName, "PlayerInfofriendlyBar%d", row);
    {
        Vector const position = {-0.17040001f, barY, 0.0f};
        m_FriendlyBars[row] = CreateStaticControl(
            STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, controlName,
            FRIENDLY_BAR_MESH, &position, nullptr, &half, &zero);
    }
    m_FriendlyBars[row]->SetMeshColours(colour, colour);
}

void CNNPlayerInfo::CreateStatRows()
{
    char controlName[0x80];

    // tableIndex equals the slot only before the first gap, where the hidden row is. A hidden row
    // takes no space.
    float y = 0.0f;
    int pair = 0;
    unsigned tableIndex = 0;
    unsigned ids = HEADING_IDS[0];
    while (ids != 0)
    {
        if (ids == HEADING_GAP)
        {
            y += 0.015f;
        }
        else
        {
            float const pairY = 0.19f - y - 0.03f;

            sprintf(controlName, "PlayerInfoHeading%d", pair);
            Vector const headingPosition = {0.19f, pairY, 0.0f};
            CWinControl* const heading = CreateTextControl(
                controlName, "ItemName", &headingPosition, nullptr, 0.358f, 0.04f, 1.5f, ids,
                FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
            m_StatHeadings[pair] = heading;

            sprintf(controlName, "PlayerInfoStat%d", pair);
            Vector const statPosition = {0.38f, pairY, 0.0f};
            m_StatValues[pair] = CreateTextControl(controlName, "ItemName", &statPosition, nullptr,
                                                   0.188f, 0.04f, 1.5f, NO_TEXT, FONT_ALIGN_START,
                                                   NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

            if (!SinglePlayer() && IsMultiplayerHiddenStat(tableIndex))
            {
                heading->HideAndDeactivate();
                m_StatValues[pair]->HideAndDeactivate();
            }
            else
            {
                y += 0.03f;
            }
            ++pair;
        }
        ++tableIndex;
        ids = HEADING_IDS[tableIndex];
    }
}

// Retail: 0x004a78c0
bool CNNPlayerInfo::Create(CWin3D* newParent, void* data)
{
    SetMesh(INFO_WINDOW_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    {
        Vector const position = {0.405f, 0.239f, 0.0f};
        Vector const half = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "PlayerInfoCloseButton",
                                            CLOSE_BUTTON_MESH, nullptr, "ui_select_item", nullptr,
                                            &position, nullptr, &half, IDS_TIP_CLOSE, NO_TOOL_TIP,
                                            NO_COMMAND);
    }
    {
        Vector const position = {-0.418f, 0.257f, 0.0f};
        CreateTextControl("PlayerInfoMainTitle", "PageHeader", &position, nullptr, 0.839f, 0.03f,
                          1.65f, IDS_PLAYER_STATUS, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {-0.405f, 0.21f, 0.0f};
        CreateTextControl("PlayerInfoTitle", "SubHeader", &position, nullptr, 0.35f, 0.03f, 1.65f,
                          IDS_REPUTATION, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {0.009f, 0.21f, 0.0f};
        m_PlayerStatsTitle = CreateTextControl("PlayerStatsTitle", "SubHeader", &position, nullptr,
                                               0.355f, 0.03f, 1.65f, IDS_STATS, FONT_ALIGN_CENTER,
                                               NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {0.01f, 0.172f, 0.0f};
        m_FactionInfoCard = CreateRichTextWin("FactionInfoCard", 0.384f, 0.34f, &position,
                                              RICH_TEXT_AUTO_SCROLLBAR);
        m_FactionInfoCard->Flags &= ~WIN3D_VISIBLE;
    }
    {
        Vector const position = {0.2f, -0.21f, 0.0f};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_CloseInfocardButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "NavMapCloseInfocardButton", "ui_select_item", &position, &half,
            IDS_TIP_CLOSE_THE_INFOCARD, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }
    {
        Vector const position = {0.07f, -0.19f, 0.0f};
        m_CloseInfocardText = CreateTextControl(
            "NavMapCloseInfocardText", "ButtonText", &position, nullptr, 0.262f, 0.03f, 1.9f,
            IDS_CLOSE, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    m_CloseInfocardButton->HideAndDeactivate();
    m_CloseInfocardText->HideAndDeactivate();

    for (int row = 0; row < FACTION_ROWS; ++row)
        CreateFactionRow(row);

    {
        Vector const position = {-0.045f, 0.176f, 0.0f};
        m_Scroll = CreateUIScroll("PlayerInfoScroll", &position, 0.019f, 0.412f, 0,
                                  FACTION_ROWS - 1, FACTION_ROWS, WIN_VERTICAL);
    }

    CreateStatRows();

    m_Scroll->SetScrollRange(0, -1);
    m_FactionCount = 0;
    SetOffset(0.0f, 0.0f, 0.0f);
    SetPosition(&Placement.translation);
    m_StatsRequestTimer = (float)STATS_REQUEST_INTERVAL_SECONDS;
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004a80e0
intptr_t CNNPlayerInfo::SetProperty(int msg, uintptr_t control, uintptr_t scrollValue)
{
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (control != reinterpret_cast<uintptr_t>(m_Scroll))
            return 0;
        m_FirstRow = (int)scrollValue;
        return 1;
    }
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    if (control == reinterpret_cast<uintptr_t>(m_CloseButton))
    {
        NNMainButtonOnModalOpen();
        return 1;
    }

    if (control == reinterpret_cast<uintptr_t>(m_CloseInfocardButton))
    {
        m_FactionInfoCard->Flags &= ~WIN3D_VISIBLE;
        m_CloseInfocardButton->HideAndDeactivate();
        m_CloseInfocardText->HideAndDeactivate();
        for (int stat = 0; stat < PLAYER_STAT_COUNT; ++stat)
        {
            if (SinglePlayer() || !IsMultiplayerHiddenStat((unsigned)stat))
            {
                m_StatValues[stat]->ShowAndActivate();
                m_StatHeadings[stat]->ShowAndActivate();
            }
        }
        m_PlayerStatsTitle->SetTextIDs(IDS_STATS);
        return 1;
    }

    for (int row = 0; row < FACTION_ROWS; ++row)
    {
        if (control == reinterpret_cast<uintptr_t>(m_FactionFrames[row]))
        {
            ShowFactionInfocard(m_FirstRow + row);
            return 1;
        }
    }
    return 0;
}

// Retail: 0x00475430
bool CNNPlayerInfo::ProcessMessage(unsigned msg, unsigned value, unsigned extra)
{
    if (msg != WIN_MSG_HIDE)
        return CWinControl::ProcessMessage(msg, value, extra);

    CWin3D::Reparent(this, nullptr);
    CWin3D::DeleteTree(this);
    return true;
}

void CNNPlayerInfo::UpdateFactionRow(int row, unsigned affiliation)
{
    int const index = m_FirstRow + row;
    if (index >= m_FactionCount)
    {
        m_FactionNames[row]->HideAndDeactivate();
        m_FactionFrames[row]->HideAndDeactivate();
        m_UnfriendlyBars[row]->HideAndDeactivate();
        m_FriendlyBars[row]->HideAndDeactivate();
        return;
    }
    m_FactionNames[row]->ShowAndActivate();
    m_FactionFrames[row]->ShowAndActivate();
    m_UnfriendlyBars[row]->ShowAndActivate();
    m_FriendlyBars[row]->ShowAndActivate();

    NNPlayerInfoFaction const& faction = m_Factions.data()[index];

    m_FactionNames[row]->SetTextIDs(Reputation::GetName(faction.GroupID));

    ColorRGBA8 colour = {0, 0, 0, 0};
    NNReputationColor(&colour, faction.Attitude);
    if (affiliation == faction.GroupID)
    {
        ColorRGBA8 pulsed = {0, 0, 0, 0};
        NNUIPulseBlendFrom(&pulsed, colour);
        colour = pulsed;
    }
    m_FactionNames[row]->SetColourOverride(colour, true);

    HUDReputationBandValue const band = HUDReputationBand(faction.Attitude);
    unsigned captionIDs = IDS_PLAYER_INFO_NEUTRAL;
    if (band == REPUTATION_BAND_FRIEND)
        captionIDs = IDS_PLAYER_INFO_FRIENDLY;
    else if (band == REPUTATION_BAND_HOSTILE)
        captionIDs = IDS_PLAYER_INFO_HOSTILE;
    m_FactionFrames[row]->SetToolTipIDs(captionIDs);
}

// Retail: 0x004a8200
void CNNPlayerInfo::Draw()
{
    if (GetGameOption(GAME_OPT_HUD) == 0)
        return;

    unsigned const affiliation = PlayerAffiliation();

    for (int row = 0; row < FACTION_ROWS; ++row)
        UpdateFactionRow(row, affiliation);

    CWireStaticControl::JoinColumn(m_FactionFrames, FACTION_ROWS);
    CWinControl::Draw();

    // The part of the bar beyond the attitude is darkened.
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    for (int row = 0; row < FACTION_ROWS; ++row)
    {
        int const index = m_FirstRow + row;
        if (index >= m_FactionCount)
            continue;
        NNPlayerInfoFaction const& faction = m_Factions.data()[index];

        CWinControl* bar = nullptr;
        if (faction.Attitude < 0.0f)
        {
            bar = m_UnfriendlyBars[row];
            float const halfX = bar->HalfExtents.x;
            float const x = halfX * (1.0f + 2.0f * faction.Attitude);
            DrawBarShade(bar, x, -halfX);
        }
        else
        {
            bar = m_FriendlyBars[row];
            float const halfX = bar->HalfExtents.x;
            float const x = halfX * (1.0f - 2.0f * faction.Attitude);
            DrawBarShade(bar, -x, halfX);
        }

        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        DALib::g_Renderer->RenderInstance(Win3DGetCamera(), bar->GetMeshHolder().EngineInstance, 1.0f, 0,
                               nullptr, nullptr);
    }

    // The statistics are requested once a second.
    double const timer = GetClientFrameTimeCapped() + m_StatsRequestTimer;
    m_StatsRequestTimer = (float)timer;
    if (!(timer > STATS_REQUEST_INTERVAL_SECONDS))
        return;

    m_StatsRequestTimer = (float)(timer - STATS_REQUEST_INTERVAL_SECONDS);
    unsigned request = 0;
    g_Server->RequestPlayerStats(GetPlayerConnectionID(),
                                 reinterpret_cast<unsigned char*>(&request), (int)sizeof(request));
}

// Retail: 0x004a8750
void CNNPlayerInfo::SortFactions()
{
    unsigned const affiliation = PlayerAffiliation();

    // Equal attitudes keep their order.
    bool sorted = false;
    while (!sorted)
    {
        sorted = true;
        for (int pair = 0; pair < m_FactionCount - 1; ++pair)
        {
            NNPlayerInfoFaction* const first = &m_Factions.data()[pair];
            NNPlayerInfoFaction* const second = &m_Factions.data()[pair + 1];
            double firstKey = first->Attitude;
            double secondKey = second->Attitude;
            if (first->GroupID == affiliation)
                firstKey += OWN_FACTION_SORT_BONUS;
            if (second->GroupID == affiliation)
                secondKey += OWN_FACTION_SORT_BONUS;
            if (!(firstKey > secondKey))
                continue;

            NNPlayerInfoFaction const saved = *first;
            *first = *second;
            *second = saved;
            sorted = false;
        }
    }
}

// Retail: 0x004a8820
void CNNPlayerInfo::OnPlayerStats(PlayerStatsHeader const* stats,
                                 PlayerStatsShipKills const* shipKills,
                                 Reputation::Relation const* reputations)
{
    SetIntText(m_StatValues[PLAYER_STAT_SYSTEMS_VISITED], stats->SystemsVisited);
    SetIntText(m_StatValues[PLAYER_STAT_BASES_VISITED], stats->BasesVisited);
    SetIntText(m_StatValues[PLAYER_STAT_JUMP_HOLES], stats->HolesVisited);

    {
        int const totalSeconds = (int)stats->TotalTimePlayed;
        int const seconds = totalSeconds % 60;
        int const totalMinutes = totalSeconds / 60;
        int const minutes = totalMinutes % 60;
        int const hours = totalMinutes / 60;
        _swprintf(g_NNTextScratchB, TIME_FORMAT, hours, minutes, seconds);
        SetScratchText(m_StatValues[PLAYER_STAT_PLAY_TIME]);
    }

    // An unknown ship is not counted.
    int freighters = 0;
    int transports = 0;
    int battleships = 0;
    int fighters = 0;
    for (int entry = 0; entry < stats->ShipKillCount; ++entry)
    {
        PlayerStatsShipKills const& kills = shipKills[entry];
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(kills.ShipArchID);
        if (shipArch == nullptr)
            continue;
        unsigned const type = shipArch->ObjectType;
        if ((type & OBJ_FREIGHTER) != 0)
            freighters += kills.Count;
        else if ((type & OBJ_TRANSPORT) != 0)
            transports += kills.Count;
        else if ((type & (OBJ_CRUISER | OBJ_CAPITAL)) != 0)
            battleships += kills.Count;
        else
            fighters += kills.Count;
    }

    SetIntText(m_StatValues[PLAYER_STAT_FIGHTERS_KILLED], fighters);
    SetIntText(m_StatValues[PLAYER_STAT_FREIGHTERS_KILLED], freighters);
    SetIntText(m_StatValues[PLAYER_STAT_TRANSPORTS_KILLED], transports);
    SetIntText(m_StatValues[PLAYER_STAT_BATTLESHIPS_KILLED], battleships);
    SetIntText(m_StatValues[PLAYER_STAT_TOTAL_KILLS], battleships + transports + freighters + fighters);

    SetIntText(m_StatValues[PLAYER_STAT_MISSIONS], stats->RandomMissionsCompleted);
    SetIntText(m_StatValues[PLAYER_STAT_LEVEL], stats->Rank);
    FormatGroupedNumber(g_NNTextScratchB, stats->Worth, -1);
    SetScratchText(m_StatValues[PLAYER_STAT_WORTH]);

    int const requirement = stats->MoneyNeededToNextRank;
    if (requirement == MAX_LEVEL_REQUIREMENT)
        GetIDsStringWWithRawFallback(IDS_MAX_LEVEL, g_NNTextScratchB, g_NNTextScratchCapacity);
    else if (requirement > 0)
        FormatGroupedNumber(g_NNTextScratchB, requirement, -1);
    else
        GetIDsStringWWithRawFallback(IDS_PLAYER_INFO_MISSION, g_NNTextScratchB, g_NNTextScratchCapacity);
    SetScratchText(m_StatValues[PLAYER_STAT_NEXT_LEVEL]);

    // The factions that the player has met, without those of the story.
    m_Factions.clear();
    m_FactionCount = 0;
    for (int entry = 0; entry < stats->ReputationCount; ++entry)
    {
        Reputation::Relation const& rep = reputations[entry];
        if ((GetPlayerVisitFlags(rep.GroupID) & VISIT_SHOWN) == 0)
            continue;
        if (Reputation::IsStoryFaction(rep.GroupID))
            continue;
        NNPlayerInfoFaction faction;
        faction.GroupID = rep.GroupID;
        faction.Attitude = rep.Feeling;
        m_Factions.push_back(faction);
        ++m_FactionCount;
    }

    SortFactions();
    m_Scroll->SetScrollRange(0, m_FactionCount - 1);
}

// Retail: 0x004a8e80
void CNNPlayerInfo::ShowFactionInfocard(int row)
{
    // A new reply can have shortened the list since the last Draw.
    if (row < 0 || row >= m_FactionCount)
        return;
    unsigned const groupID = m_Factions.data()[row].GroupID;
    unsigned const infoCard = Reputation::GetInfoCard(groupID);
    if (infoCard == 0)
        return;

    m_PlayerStatsTitle->SetTextIDs(Reputation::GetName(groupID));

    for (int stat = 0; stat < PLAYER_STAT_COUNT; ++stat)
    {
        m_StatValues[stat]->HideAndDeactivate();
        m_StatHeadings[stat]->HideAndDeactivate();
    }
    m_FactionInfoCard->Flags |= WIN3D_VISIBLE;
    m_CloseInfocardButton->ShowAndActivate();
    m_CloseInfocardText->ShowAndActivate();

    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone());
    }
    LoadIDsIntoRdl(infoCard, card);
    m_FactionInfoCard->ClearContent();
    m_FactionInfoCard->AppendContent(card);
    m_FactionInfoCard->SetScrollOrigin(0, 0);
}

// Retail: 0x004a8e40
void NNPlayerInfoOnPlayerStats(PlayerStatsHeader const* stats, PlayerStatsShipKills const* shipKills,
                               Reputation::Relation const* reputations)
{
    if (g_NNPlayerInfo != nullptr)
    {
        g_NNPlayerInfo->OnPlayerStats(stats, shipKills, reputations);
        return;
    }
    // Without the window the reply is for the dealer.
    CNNDealer::ApplyPlayerStatsFeeling(stats->ReputationCount, reputations);
}
