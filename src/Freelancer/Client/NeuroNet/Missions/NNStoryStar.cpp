// The mission log, the banner of new objectives and the messages that feed them.
//
// Retail: freelancer.exe, Client\nn\NN_StoryStar.cpp.

#include "NNStoryStar.h"

#include "Server/Pub.h"

#include "BestPath.h"
#include "FmtStrText.h"
#include "Core/ClientState.h"
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"
#include "Common/Mouse.h"
#include "KnowledgeMap.h"
#include "Network/LoginMgr.h"
#include "Core/MainCommandHandler.h"
#include "Interface/Pages/MenuNavState.h"
#include "Interface/UISounds.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNArrivalText.h"
#include "NeuroNet/NNLoadSave.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Network/ServerConnect.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/TextStyles.h"
#include "Interface/Controls/NNButtonControl.h"

#include "Common/GoodList.h"
#include "Common/Reputation.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <stdint.h>
#include <string.h>
#include <wchar.h>

namespace
{
    CWinfactory<CNNStoryStar> s_NNStoryStarFactory("NeuroNetStoryStar");
    CWinfactory<CMissionObjectiveWindow> s_MissionObjectiveWindowFactory("MissionObjectiveWindow");
    CWinfactory<CMissionLogMoveToNNWindow> s_MissionLogMoveToNNWindowFactory(
        "MissionLogMoveToNNWindow");
    CWinfactory<CMissionLogMoveFromNNWindow> s_MissionLogMoveFromNNWindowFactory(
        "MissionLogMoveFromNNWindow");

    struct StoryStarState
    {
        // The content of the log, newest first.
        std::list<FmtStr> History;
        // The objectives that wait for the banner, the next one first.
        std::list<FmtStr> Pending;
        // For StoryStarRequeueLastObjective.
        FmtStr LastObjective;
        bool HasLastObjective = false;
        // From the respawn button until StoryStarForgetRespawn: a reset and a loaded log keep the
        // waiting objectives.
        bool KeepPending = false;
        // Seconds without a banner.
        float IdleTime = 0.0f;
        // A new rank that was not announced yet, 0 for none.
        int RankUp = 0;
    };

    StoryStarState s_StoryStar;
    // Null while the windows are closed.
    CNNStoryStar* s_StoryStarWindow = nullptr;
    CMissionObjectiveWindow* s_MissionObjectiveWindow = nullptr;

    char const STORY_STAR_FRAME_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const STORY_STAR_CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    char const STORY_STAR_ICON_MESH[] = "interface\\NeuroNet\\icons\\NN_storystar.3db";
    char const SELECT_SOUND[] = "ui_select_item";
    char const BUTTON_TEXT_STYLE[] = "ButtonText";

    // Kept for a repeat, but not shown (StoryStarPushPending).
    unsigned const IDS_DEFERRED_OBJECTIVE = IDS_AWAITING_MISSION_OBJECTIVE;
    unsigned const IDS_RANK_UP = IDS_ADVANCED_TO_LEVEL;
    // Not kept for a repeat.
    unsigned const IDS_NO_LAST_OBJECTIVE = IDS_GAME_SAVED;
    // Highlighted in the log and without a prefix.
    unsigned const IDS_LOG_HEADING = IDS_YOU_ARE_DEAD;

    // The first character of a log line; other entries are objectives.
    constexpr wchar_t LOG_LINE_MARKER = L'*';
    // Replaces TAG_NAV_MARKER once the marker is only a text.
    constexpr unsigned short TAG_RESOLVED_NAV_MARKER = L'M';

    // After ICON_RETURN_IDLE_SECONDS without a banner the icon flies back out of its button before
    // the next one.
    constexpr float BANNER_HOLD_SECONDS = 2.5f;
    constexpr float BANNER_FADE_SECONDS = 1.0f;
    constexpr float ICON_RETURN_IDLE_SECONDS = 0.5f;

    // The icon flies between the middle of the screen and the mission log button.
    constexpr float ICON_CENTRE_Y = 0.29f;
    constexpr float ICON_BUTTON_X = 0.40800002f;
    constexpr float ICON_BUTTON_Y = 0.459f;
    constexpr float ICON_DEPTH = -1.25f;
    constexpr float ICON_TO_BUTTON_SECONDS = 0.3f;
    constexpr float ICON_FROM_BUTTON_SECONDS = 0.2f;

    // The banner makes room for this window.
    bool StoryStarMissionMessageUp()
    {
        return Win3DFindByName("NeuroNetMissionMessage") != nullptr;
    }

    void ClearPendingObjectives()
    {
        s_StoryStar.Pending.clear();
        if (s_MissionObjectiveWindow != nullptr)
            s_MissionObjectiveWindow->ForgetObjective();
    }

    // The local server keeps the log for the saved game.
    void StoryStarSendMissionLog(int type, FmtStr const* text)
    {
        int const size = PackMissionLogData(type, text,
                                            reinterpret_cast<unsigned char*>(g_NNTextScratchB),
                                            g_NNTextScratchCapacity * (int)sizeof(wchar_t));
        g_Server->SetMissionLog(GetPlayerConnectionID(),
                                reinterpret_cast<unsigned char*>(g_NNTextScratchB), size);
    }
} // namespace

// Retail: 0x004b9b20
void StoryStarSetRankUp(int rank)
{
    s_StoryStar.RankUp = rank;
}

// Retail: 0x004b9b30
void StoryStarForgetLastObjective()
{
    s_StoryStar.HasLastObjective = false;
}

// Retail: 0x004b9b40
void StoryStarRequeueLastObjective()
{
    // The banner would show it a second time.
    if (!s_StoryStar.HasLastObjective)
        return;
    if (s_StoryStar.Pending.size() != 0)
        return;
    if (Win3DFindByName("MissionObjectiveWindow") != nullptr)
        return;
    s_StoryStar.Pending.push_back(s_StoryStar.LastObjective);
}

void StoryStarForgetRespawn()
{
    s_StoryStar.KeepPending = false;
}

bool StoryStarIsBannerOpen()
{
    return s_MissionObjectiveWindow != nullptr;
}

// Retail: 0x004b9bb0
void StoryStarReset()
{
    if (!s_StoryStar.KeepPending)
    {
        s_StoryStar.Pending.clear();
        s_StoryStar.HasLastObjective = false;
    }
    if (s_MissionObjectiveWindow != nullptr)
    {
        CWin3D::Reparent(s_MissionObjectiveWindow, nullptr);
        CWin3D::DeleteTree(s_MissionObjectiveWindow);
    }
}

namespace
{
    void RecordMissionResult(FmtStr const* text, int type)
    {
        FmtStr heading;
        switch (type)
        {
        case MISSION_MSG_FAILURE:
            // 1 stands for a blank text.
            heading.BeginMadLib(text->GetMadLibID() == 1 ? IDS_MISSION_RESULT_FAILURE
                                                         : text->GetMadLibID());
            break;
        case MISSION_MSG_SUCCESS:
            heading.BeginMadLib(text->GetMadLibID() == 1 ? IDS_MISSION_RESULT_SUCCESS
                                                         : text->GetMadLibID());
            break;
        case MISSION_MSG_RANDOM_FAILURE:
        case MISSION_MSG_RANDOM_SUCCESS:
            StoryStarReset();
            if (type == MISSION_MSG_RANDOM_SUCCESS)
                heading.BeginMadLib(IDS_MISSION_RESULT_SUCCESS);
            break;
        }

        if (heading.GetMadLibID() != 0)
        {
            StoryStarPushPending(&heading);
            if (type == MISSION_MSG_RANDOM_FAILURE || type == MISSION_MSG_RANDOM_SUCCESS)
                StoryStarAddHistory(text);
            StoryStarAddHistory(&heading);
        }
        else
        {
            StoryStarPushPending(text);
            StoryStarAddHistory(text);
        }
    }

    // Shows the log with the buttons to load a game or to respawn.
    void ForceMissionLogOpen()
    {
        if (!SinglePlayer() && Win3DAnyCaptured())
        {
            // While a control holds the mouse, NN_MainButton opens the log later.
            g_NNMainButton->SetForceMissionLog(true);
            SetClientMouseCursorDrawFlag(true);
            return;
        }
        SetLetterboxTarget(0.0f, 3.0f);
        SetClientMouseCursorDrawFlag(true);
        MouseSetCursor("Arrow", false);
        if (s_StoryStarWindow != nullptr)
        {
            CWin3D::Reparent(s_StoryStarWindow, nullptr);
            CWin3D::DeleteTree(s_StoryStarWindow);
            g_NNMainButton->ResetPanel();
        }
        g_NNMainButton->SetForceMissionLog(true);
        g_NNScreenUp = false;
        HUDPostCommand(USER_STORY_STAR, false);
        g_NNScreenUp = true;
    }
} // namespace

// Retail: 0x004b9c60
void StoryStarOnMissionMessage(FmtStr const* text, int type)
{
    if (type == MISSION_MSG_PRUNE_HISTORY)
    {
        StoryStarPruneHistory();
        return;
    }

    if (type != MISSION_MSG_FAILURE && type != MISSION_MSG_SUCCESS &&
        type != MISSION_MSG_RANDOM_FAILURE && type != MISSION_MSG_RANDOM_SUCCESS)
    {
        if (type == MISSION_MSG_SHIP_LOST)
        {
            StoryStarAddHistory(text);
        }
        else
        {
            if (type == MISSION_MSG_OBJECTIVE || type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarPushPending(text);
            if (type == MISSION_MSG_HISTORY || type == MISSION_MSG_OBJECTIVE_HISTORY)
                StoryStarAddHistory(text);
            return;
        }
    }
    else
    {
        RecordMissionResult(text, type);
    }

    if (type == MISSION_MSG_FAILURE || type == MISSION_MSG_SHIP_LOST)
        ForceMissionLogOpen();
}

// Retail: 0x004b9f90
void StoryStarPushPending(FmtStr const* text)
{
    if (text->GetMadLibID() == IDS_DEFERRED_OBJECTIVE)
    {
        s_StoryStar.LastObjective = *text;
        s_StoryStar.HasLastObjective = true;
        return;
    }

    // Under the letterbox only the newest objective waits.
    if (IsLetterboxVisible())
        ClearPendingObjectives();

    FmtStr const* previous = nullptr;
    if (s_StoryStar.Pending.size() != 0)
        previous = &s_StoryStar.Pending.back();

    s_StoryStar.Pending.push_back(*text);
    KnowledgeMapRevealFmtStr(text);
    FmtStr const* const added = &s_StoryStar.Pending.back();
    StoryStarResolveIDs(added);

    // The same text twice in a row is shown once.
    if (previous == nullptr)
        return;
    FormatFmtStrMadLib(added, g_NNTextScratchB, g_NNTextScratchCapacity, true);
    FormatFmtStrMadLib(previous, g_NNTextScratchA, g_NNTextScratchCapacity, true);
    if (wcscmp(g_NNTextScratchB, g_NNTextScratchA) == 0)
        s_StoryStar.Pending.pop_back();
}

// Removes the objectives. The local server gets the remaining log lines again, oldest first.
// Retail: 0x004ba0f0
void StoryStarPruneHistory()
{
    if (SinglePlayer())
        StoryStarSendMissionLog(0, nullptr);

    std::list<FmtStr>::iterator it = s_StoryStar.History.begin();
    while (it != s_StoryStar.History.end())
    {
        FormatFmtStrMadLib(&*it, g_NNTextScratchB, g_NNTextScratchCapacity, true);
        if (g_NNTextScratchB[0] != LOG_LINE_MARKER)
            it = s_StoryStar.History.erase(it);
        else
            ++it;
    }

    if (SinglePlayer() && !s_StoryStar.History.empty())
    {
        std::list<FmtStr>::reverse_iterator back = s_StoryStar.History.rbegin();
        for (; back != s_StoryStar.History.rend(); ++back)
        {
            FmtStr const* const entry = &*back;
            FormatFmtStrMadLib(entry, g_NNTextScratchB, g_NNTextScratchCapacity, true);
            StoryStarSendMissionLog(1, entry);
        }
    }

    if (s_MissionObjectiveWindow != nullptr && s_StoryStar.Pending.size() != 0 &&
        s_StoryStar.Pending.front().GetMadLibID() != IDS_RANK_UP)
    {
        CWin3D::Reparent(s_MissionObjectiveWindow, nullptr);
        CWin3D::DeleteTree(s_MissionObjectiveWindow);
    }

    // The banner of a new rank stays.
    ClearPendingObjectives();
}

// Retail: 0x004ba2a0
void StoryStarAddHistory(FmtStr const* text)
{
    if (text == nullptr)
        return;

    // The note that an objective will follow is replaced by the objective.
    if (s_StoryStar.History.size() != 0 && s_StoryStar.History.front().GetMadLibID() == IDS_DEFERRED_OBJECTIVE)
        s_StoryStar.History.erase(s_StoryStar.History.begin());

    FmtStr const* newest = nullptr;
    if (s_StoryStar.History.size() != 0)
    {
        for (FmtStr const& entry : s_StoryStar.History)
        {
            FormatFmtStrMadLib(&entry, g_NNTextScratchA, g_NNTextScratchCapacity, true);
            if (g_NNTextScratchA[0] != LOG_LINE_MARKER)
            {
                newest = &entry;
                break;
            }
        }
    }

    s_StoryStar.History.push_front(*text);
    FmtStr const* const added = &s_StoryStar.History.front();
    StoryStarResolveIDs(added);

    if (newest != nullptr)
    {
        FormatFmtStrMadLib(added, g_NNTextScratchB, g_NNTextScratchCapacity, true);
        FormatFmtStrMadLib(newest, g_NNTextScratchA, g_NNTextScratchCapacity, true);
        if (wcscmp(g_NNTextScratchB, g_NNTextScratchA) == 0)
        {
            s_StoryStar.History.pop_front();
            return;
        }
    }

    if (SinglePlayer())
        StoryStarSendMissionLog(1, added);
}

// Retail: 0x004ba430
void StoryStarLoadHistory(unsigned char* data, int size)
{
    while (s_StoryStar.History.begin() != s_StoryStar.History.end())
        s_StoryStar.History.erase(s_StoryStar.History.begin());

    if (!s_StoryStar.KeepPending)
    {
        ClearPendingObjectives();
        s_StoryStar.HasLastObjective = false;
    }

    // All entries must fit into size, otherwise nothing is loaded.
    if (size < (int)sizeof(MissionLogDataHeader))
        return;

    int remaining = size - (int)sizeof(MissionLogDataHeader);
    int count = reinterpret_cast<MissionLogDataHeader const*>(data)->Count;
    unsigned char* cursor = data + sizeof(MissionLogDataHeader);
    if (count <= 0)
        return;

    unsigned char const* walk = cursor;
    unsigned int left = (unsigned int)remaining;
    for (int entry = 0; entry < count; ++entry)
    {
        unsigned int const used = FmtStrFlatSize(walk, left);
        if (used == 0)
            return;
        walk += used;
        left -= used;
    }

    do
    {
        FmtStr record;
        ExtractMissionLogData(&record, cursor, remaining);
        s_StoryStar.History.push_back(record);
        --count;
    } while (count != 0);
}

// Retail: 0x004ba5a0
void StoryStarResolveIDs(FmtStr const* text)
{
    for (FmtStr::Val* node = text->GetHead(); node != nullptr; node = node->Next)
    {
        unsigned const id = node->Value;
        switch (node->TypeTag)
        {
        case FmtStr::TAG_FMT_STR:
            StoryStarResolveIDs(node->Subtree);
            break;
        case FmtStr::TAG_SYSTEM:
        {
            Universe::ISystem const* const system = Universe::GetSystem((StarSystemID)id);
            node->Value = system == nullptr ? 0 : (unsigned)system->GetStridName();
            break;
        }
        case FmtStr::TAG_BASE:
        {
            Universe::IBase const* const base = Universe::GetBase(id);
            node->Value = base == nullptr ? 0 : (unsigned)base->StridName;
            break;
        }
        case FmtStr::TAG_GOOD:
        {
            CGoodInfo const* const good = GoodList::FindByID(id);
            node->Value = good == nullptr ? 0 : (unsigned)good->IDsName;
            break;
        }
        case FmtStr::TAG_NAV_MARKER:
            if (node->Marker != nullptr)
            {
                unsigned const markerTextID = node->Marker->TextIDs;
                operator delete(node->Marker);
                node->Value = markerTextID;
                node->TypeTag = TAG_RESOLVED_NAV_MARKER;
            }
            break;
        case FmtStr::TAG_REP_INSTANCE:
        {
            int const vibeID = (int)id;
            FmtStr name1;
            FmtStr name2;
            wchar_t const* displayName;
            VibeResult const found = Reputation::Vibe::GetName(vibeID, name1, name2, displayName);
            node->Value = found != VIBE_RESULT_OK ? name1.GetMadLibID() : 0;
            break;
        }
        case FmtStr::TAG_REP_GROUP:
        {
            unsigned const name = Reputation::GetName((ReputationGroupID)id);
            node->Value = name == 0xffffffff ? 0 : name;
            break;
        }
        case FmtStr::TAG_ZONE_ID:
        {
            Universe::IZone const* const zone = Universe::GetZone((SpaceZoneID)id);
            if (zone != nullptr)
                node->Value = (unsigned)zone->GetName();
            break;
        }
        default:
            break;
        }
    }
}

// Retail: 0x004bc990
void StoryStarTick()
{
    if (NNArrivalTextIsCaptionVisible() || StoryStarIsBannerOpen())
    {
        s_StoryStar.IdleTime = 0.0f;
        return;
    }

    if (s_StoryStar.Pending.size() == 0 && s_StoryStar.RankUp == 0)
    {
        s_StoryStar.IdleTime = (float)(GetClientFrameTimeCapped() + s_StoryStar.IdleTime);
        return;
    }

    // The banner waits until nothing else needs the attention of the player.
    bool canShow = true;
    if (g_NNScreenUp || ShouldSkipLocalServerTick())
        canShow = false;
    if (NNMainButtonHasActivePanel())
        return;
    if (CNavBar::HasServiceWindow())
        return;
    if (!GetClientMouseCursorDrawFlag())
        return;
    if (!canShow)
        return;
    if (StoryStarMissionMessageUp())
        return;
    if (Win3DFindByName("NN_Trade") != nullptr)
        return;
    if (Win3DFindByName("NN_Scanner") != nullptr)
        return;
    if (Win3DFindByName("NN_CommodityByBase") != nullptr)
        return;

    // A new rank comes before the objectives.
    if (s_StoryStar.RankUp != 0)
    {
        FmtStr rankUp;
        rankUp.BeginMadLib(IDS_RANK_UP);
        rankUp.AppendInt((unsigned)s_StoryStar.RankUp);
        s_StoryStar.RankUp = 0;
        s_StoryStar.Pending.push_front(rankUp);
        StoryStarResolveIDs(&s_StoryStar.Pending.front());
        PlayOrRewindUISoundSlot(UI_SOUND_GAIN_LEVEL);
    }

    CWin3D* const window = WinFactoryCreate("MissionObjectiveWindow", "MissionObjectiveWindow",
                                           nullptr, nullptr);
    s_StoryStar.IdleTime = 0.0f;
    if (window == nullptr)
        return;
    static_cast<CMissionObjectiveWindow*>(window)->ShowFrontObjective();
}

CMissionObjectiveWindow::CMissionObjectiveWindow()
    : m_Elapsed(0.0f)
    , m_Holding(false)
    , m_FadingIn(true)
    , m_HoldTime(BANNER_HOLD_SECONDS)
    , m_KeepQueue(false)
    , m_Text(nullptr)
{
    s_MissionObjectiveWindow = this;
}

// Retail: 0x004bb1e0
CMissionObjectiveWindow::~CMissionObjectiveWindow()
{
    // After the last banner the icon flies to the mission log button.
    s_MissionObjectiveWindow = nullptr;
    if (s_StoryStar.Pending.size() == 0 && Win3DFindByName("MissionLogMoveToNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveToNNWindow", "MissionLogMoveToNNWindow", nullptr, nullptr);
    }
}

// A new rank has a sound of its own.
// Retail: 0x004bb270
bool CMissionObjectiveWindow::Create(CWin3D* newParent, void* data)
{
    Vector const position = {-0.516f, 0.256f, 0.0f};
    m_Text = CreateTextControl("MissionObjectiveText", "MissionObjective", &position, nullptr,
                               1.023f, 0.03f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                               TEXT_ANCHOR_TOP_LEFT);

    FontString* const font = m_Text->GetFontString();
    font->EnableMultiLine();

    if (s_StoryStar.Pending.front().GetMadLibID() != IDS_RANK_UP)
        PlayOrRewindUISoundSlot(UI_SOUND_NEW_STORY_STAR);

    if (s_StoryStar.IdleTime > ICON_RETURN_IDLE_SECONDS &&
        Win3DFindByName("MissionLogMoveFromNNWindow") == nullptr)
    {
        WinFactoryCreate("MissionLogMoveFromNNWindow", "MissionLogMoveFromNNWindow", nullptr,
                         nullptr);
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    return CWin3D::Create(newParent, data);
}

// An interrupted objective stays in the queue and is shown again.
// Retail: 0x004bb390
void CMissionObjectiveWindow::Update()
{
    if ((HUDIsMousePickBlocked() || ShouldSkipLocalServerTick()) && !StoryStarMissionMessageUp())
    {
        if (m_FadingIn)
            return;
        if (!m_KeepQueue)
            s_StoryStar.Pending.pop_front();
        CWin3D::DeleteTree(this);
        return;
    }

    // Another window ends a banner that has been shown for less than half of its time.
    if (NNMainButtonHasActivePanel() || CNavBar::HasServiceWindow() ||
        StoryStarMissionMessageUp() || Win3DFindByName("NN_Trade") != nullptr ||
        Win3DFindByName("NN_Scanner") != nullptr ||
        Win3DFindByName("NN_CommodityByBase") != nullptr)
    {
        if ((m_Holding || m_FadingIn) && m_HoldTime * 0.5f > m_Elapsed)
        {
            m_FadingIn = false;
            m_Holding = false;
            m_Elapsed = 0.0f;
            m_KeepQueue = true;
        }
    }

    // The banner fades in twice as fast as it fades out.
    float step = (float)GetClientFrameTimeCapped();
    if (step > 0.05f)
        step = 0.05f;
    if (m_FadingIn)
        step *= 2.0f;
    m_Elapsed += step;

    if (m_Holding)
    {
        if (m_Elapsed < m_HoldTime)
            return;
        m_Holding = false;
        m_Elapsed = m_Elapsed - m_HoldTime;
    }

    ColorRGBA8 colour = g_NNPaletteCyan;
    unsigned char const baseAlpha = colour.a;
    unsigned char newAlpha;
    if (m_FadingIn)
    {
        float scale = m_Elapsed;
        if (m_Elapsed > BANNER_FADE_SECONDS)
        {
            m_Elapsed = m_Elapsed - BANNER_FADE_SECONDS;
            m_FadingIn = false;
            m_Holding = true;
            scale = 1.0f;
        }
        newAlpha = (unsigned char)(baseAlpha * scale);
    }
    else
    {
        if (m_Elapsed > BANNER_FADE_SECONDS)
        {
            if (!m_KeepQueue)
                s_StoryStar.Pending.pop_front();
            CWin3D::DeleteTree(this);
            return;
        }
        newAlpha = (unsigned char)(baseAlpha * (1.0f - m_Elapsed));
    }

    colour.a = newAlpha;
    m_Text->SetColourOverride(colour, true);
}

// Retail: 0x004bb680
void CMissionObjectiveWindow::Draw()
{
    if ((HUDIsMousePickBlocked() || ShouldSkipLocalServerTick()) && !StoryStarMissionMessageUp())
        return;
    CWinControl::Draw();
}

// The text is shown in upper case and on one line.
// Retail: 0x004bb6b0
void CMissionObjectiveWindow::ShowFrontObjective()
{
    if (s_StoryStar.Pending.size() == 0)
        return;

    FmtStr const* const front = &s_StoryStar.Pending.front();
    if (front->GetMadLibID() != IDS_NO_LAST_OBJECTIVE)
    {
        s_StoryStar.LastObjective = *front;
        s_StoryStar.HasLastObjective = true;
    }

    FormatFmtStrMadLib(front, g_NNTextScratchA, g_NNTextScratchCapacity, false);
    CharUpperW(g_NNTextScratchA);
    int const length = (int)wcslen(g_NNTextScratchA);
    wchar_t* out = g_NNTextScratchB;
    for (int index = 0; index < length; ++index)
    {
        wchar_t const ch = g_NNTextScratchA[index];
        if (ch != L'\n')
        {
            *out = ch;
            ++out;
        }
    }
    *out = L'\0';

    m_Text->SetText(g_NNTextScratchB);
}

CNNStoryStar::CNNStoryStar()
    : m_CloseButton(nullptr)
    , m_HistoryText(nullptr)
    , m_HistoryShownCount(0)
    , m_LoadAutosaveButton(nullptr)
    , m_LoadSavegameButton(nullptr)
    , m_MainMenuButton(nullptr)
    , m_RespawnButton(nullptr)
    , m_NewPlayerButton(nullptr)
    , m_NewServerButton(nullptr)
    , m_MissionButton(nullptr)
    , m_MissionText(nullptr)
    , m_LogButton(nullptr)
    , m_LogText(nullptr)
    , m_MissionMode(true)
    , m_SavedCursorDrawFlag(false)
    , m_MissionScrollY(0)
    , m_LogScrollY(0)
    , m_PendingScrollY(-1)
    , m_PausedGame(false)
{
    s_StoryStarWindow = this;
}

// Retail: 0x004bb780
CNNStoryStar::~CNNStoryStar()
{
    s_StoryStarWindow = nullptr;
    g_NNKeepPanelOpen = false;
    if (m_PausedGame)
    {
        NNModalResumeGame(m_SavedCursorDrawFlag);
        m_PausedGame = false;
        g_NNScreenUp = false;
    }
}

// A forced log pauses the game and replaces the close button by the choices after a death.
// Retail: 0x004bb810
bool CNNStoryStar::Create(CWin3D* newParent, void* data)
{
    CNavBar::CloseBarService(true);
    SetMesh(STORY_STAR_FRAME_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    if (!g_NNMainButton->GetForceMissionLog())
    {
        Vector const closePosition = {0.405f, 0.239f, 0.0f};
        Vector const closeExtents = {0.018f, 0.018f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "StoryStarCloseButton",
                                            STORY_STAR_CLOSE_MESH, nullptr, SELECT_SOUND, nullptr,
                                            &closePosition, nullptr, &closeExtents, IDS_TIP_CLOSE,
                                            NO_TOOL_TIP, NO_COMMAND);
    }
    else
    {
        g_NNScreenUp = true;
        m_SavedCursorDrawFlag = NNModalPauseGame();
        m_PausedGame = true;
    }

    bool const singlePlayer = SinglePlayer();
    Vector const titlePosition = {-0.42f, 0.251f, 0.0f};
    CreateTextControl("StoryStarTitle", "PageHeader", &titlePosition, nullptr, 0.851f, 0.03f,
                      singlePlayer ? IDS_NEURAL_NET_LOG_TRENT : IDS_NEURAL_NET_LOG,
                      FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

    float historyHeight = 0.368f;
    if (g_NNMainButton->GetForceMissionLog() && !SinglePlayer())
        historyHeight = 0.309f;
    Vector const historyOffset = {-0.39f, 0.2f, 0.0f};
    m_HistoryText = CreateRichTextWin("StoryStarHistoryText", 0.77f, historyHeight, &historyOffset,
                                      RICH_TEXT_AUTO_SCROLLBAR);
    m_MissionScrollY = 0;
    m_LogScrollY = 0;
    m_PendingScrollY = -1;

    if (g_NNMainButton->GetForceMissionLog())
    {
        g_NNKeepPanelOpen = true;
        Vector const extents = {0.133f, 0.026f, 0.0f};
        if (SinglePlayer())
        {
            Vector const autosavePosition = {-0.278f, -0.21f, 0.0f};
            m_LoadAutosaveButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "LoadAutosaveButton", SELECT_SOUND, &autosavePosition, &extents,
                IDS_TIP_LOAD_THE_AUTOSAVE_GAME, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const savegamePosition = {0.274f, -0.21f, 0.0f};
            m_LoadSavegameButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "LoadSavegameButton", SELECT_SOUND, &savegamePosition, &extents,
                IDS_TIP_LOAD_PREVIOUSLY_SAVED_GAME, NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        Vector const mainMenuPosition = {-0.001f, -0.21f, 0.0f};
        m_MainMenuButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "MainMenuButton", SELECT_SOUND, &mainMenuPosition, &extents,
            IDS_TIP_GO_MAIN_MENU, NO_COMMAND, WIRE_EDGE_DEFAULT);
        if (!SinglePlayer())
        {
            Vector const respawnPosition = {-0.278f, -0.148f, 0.0f};
            m_RespawnButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "RespawnButtonButton", SELECT_SOUND, &respawnPosition, &extents,
                IDS_TIP_RESPAWN_AT_PREVIOUS_BASE, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const newPlayerPosition = {-0.001f, -0.148f, 0.0f};
            m_NewPlayerButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "NewPlayerButtonButton", SELECT_SOUND, &newPlayerPosition,
                &extents, IDS_TIP_SELECT_A_NEW_PLAYER, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const newServerPosition = {0.274f, -0.148f, 0.0f};
            m_NewServerButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "NewServerButtonButton", SELECT_SOUND, &newServerPosition,
                &extents, IDS_TIP_SELECT_A_NEW_SERVER, NO_COMMAND, WIRE_EDGE_DEFAULT);
        }

        float const textWidth = 0.262f;
        float const textHeight = 0.03f;
        if (SinglePlayer())
        {
            Vector const autosaveTextPosition = {-0.409f, -0.19f, 0.0f};
            CreateTextControl(
                "LoadAutosaveText", BUTTON_TEXT_STYLE, &autosaveTextPosition, nullptr, textWidth,
                textHeight, IDS_LOAD_AUTOSAVE, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                TEXT_ANCHOR_TOP_LEFT);
            Vector const savegameTextPosition = {0.143f, -0.19f, 0.0f};
            CreateTextControl(
                "LoadSavegameText", BUTTON_TEXT_STYLE, &savegameTextPosition, nullptr, textWidth,
                textHeight, IDS_STORY_STAR_LOAD_GAME, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                TEXT_ANCHOR_TOP_LEFT);
        }
        Vector const mainMenuTextPosition = {-0.13f, -0.19f, 0.0f};
        CreateTextControl("MainMenuText", BUTTON_TEXT_STYLE, &mainMenuTextPosition, nullptr,
                          textWidth, textHeight, IDS_MAIN_MENU, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
        if (!SinglePlayer())
        {
            Vector const respawnTextPosition = {-0.409f, -0.128f, 0.0f};
            CreateTextControl("RespawnTextText", BUTTON_TEXT_STYLE, &respawnTextPosition, nullptr,
                              textWidth, textHeight, IDS_RESPAWN, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_TOP_LEFT);
            Vector const newPlayerTextPosition = {-0.13f, -0.128f, 0.0f};
            CreateTextControl(
                "NewPlayerTextText", BUTTON_TEXT_STYLE, &newPlayerTextPosition, nullptr, textWidth,
                textHeight, IDS_NEW_PLAYER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
            Vector const newServerTextPosition = {0.143f, -0.128f, 0.0f};
            CreateTextControl(
                "NewServerTextText", BUTTON_TEXT_STYLE, &newServerTextPosition, nullptr, textWidth,
                textHeight, IDS_NEW_SERVER, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        }
    }
    else if (SinglePlayer())
    {
        Vector const extents = {0.133f, 0.026f, 0.0f};
        Vector const missionPosition = {-0.203f, -0.21f, 0.0f};
        m_MissionButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "MissionButton", SELECT_SOUND, &missionPosition, &extents,
            IDS_TIP_VIEW_MISSION_INFORMATION, NO_COMMAND, WIRE_EDGE_DEFAULT);
        Vector const missionTextPosition = {-0.334f, -0.188f, 0.0f};
        m_MissionText = CreateTextControl("MissionText", BUTTON_TEXT_STYLE, &missionTextPosition,
                                          nullptr, 0.266f, 0.03f, IDS_STORY_STAR_MISSION,
                                          FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        Vector const logPosition = {0.201f, -0.21f, 0.0f};
        m_LogButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "LogButton", SELECT_SOUND,
                                              &logPosition, &extents, IDS_TIP_VIEW_PERSONAL_LOG,
                                              NO_COMMAND, WIRE_EDGE_DEFAULT);
        Vector const logTextPosition = {0.068f, -0.188f, 0.0f};
        m_LogText = CreateTextControl("LogText", BUTTON_TEXT_STYLE, &logTextPosition, nullptr,
                                      0.268f, 0.03f, IDS_LOG, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                      TEXT_ANCHOR_TOP_LEFT);
    }

    // Without a mission the log lines are shown first.
    bool mission = true;
    if (BestPathGetFirst() == nullptr && !g_NNMainButton->GetForceMissionLog() && SinglePlayer())
    {
        m_MissionMode = false;
        mission = false;
    }
    SetMissionMode(mission);

    SetOffset(0.0f, 0.0f, 0.0f);
    HideAndDeactivate();
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004bbfb0
void CNNStoryStar::SetMissionMode(bool mission)
{
    int scrollX = 0;
    int scrollY = 0;
    m_HistoryText->GetScrollOrigin(&scrollX, &scrollY);
    if (m_MissionMode)
        m_MissionScrollY = scrollY;
    else
        m_LogScrollY = scrollY;

    // Draw sets the scroll position, because the new text is laid out by then.
    m_MissionMode = mission;
    m_PendingScrollY = mission ? m_MissionScrollY : m_LogScrollY;

    if (m_MissionButton != nullptr && m_LogButton != nullptr)
    {
        m_MissionButton->SetLit(mission);
        m_MissionText->SetLit(mission);
        m_LogButton->SetLit(!mission);
        m_LogText->SetLit(!mission);
    }

    RebuildHistoryText();
}

// Retail: 0x004bc090
bool CNNStoryStar::ProcessMessage(unsigned msg, unsigned, unsigned)
{
    if (msg == WIN_MSG_SHOW)
    {
        if (m_Parent != nullptr)
            SetPosition(&m_Parent->Placement.translation);
        ShowAndActivate();
        return true;
    }
    if (msg == WIN_MSG_HIDE)
    {
        CWin3D::Reparent(this, nullptr);
        CWin3D::DeleteTree(this);
        return true;
    }
    return false;
}

// Retail: 0x004bc110
intptr_t CNNStoryStar::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                       uintptr_t /*value*/)
{
    if (event != WIN_NOTIFY_CLICK)
        return 0;

    if (sender == m_CloseButton)
    {
        NNCloseOpenPanels();
        return 1;
    }
    if (sender == m_MissionButton)
    {
        SetMissionMode(true);
        return 1;
    }
    if (sender == m_LogButton)
    {
        SetMissionMode(false);
        return 1;
    }
    if (sender == m_LoadAutosaveButton)
    {
        NNCloseOpenPanels();
        LoadAutosave();
        return 1;
    }
    if (sender == m_LoadSavegameButton)
    {
        NNCloseOpenPanels();
        OpenNNLoadSave(NN_LOAD_SAVE_MODE_STORY_STAR);
        return 1;
    }
    if (sender == m_MainMenuButton)
    {
        NNCloseOpenPanels();
        SetClientQuitRequested(true);
        return 1;
    }
    if (sender == m_RespawnButton)
    {
        // The objectives still count after the respawn.
        NNCloseOpenPanels();
        s_StoryStar.KeepPending = true;
        MenuNavSetIntroModeRequest(INTRO_MODE_RELOAD_CHARACTER);
        HUDPostCommand(USER_EXIT_GAME, false);
        return 1;
    }
    if (sender == m_NewPlayerButton)
    {
        NNCloseOpenPanels();
        MenuNavSetIntroModeRequest(INTRO_MODE_CHARACTER_SELECT);
        HUDPostCommand(USER_EXIT_GAME, false);
        return 1;
    }
    if (sender != m_NewServerButton)
        return 0;

    NNCloseOpenPanels();
    ShutdownServerConnection();
    MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
    HUDPostCommand(USER_EXIT_GAME, false);
    return 1;
}

namespace
{
    // Whether an objective is a waypoint of the current mission.
    bool MatchesCurrentWaypoint(FmtStr const* entry)
    {
        int const waypointCount = BestPathGetWaypointCount();
        for (int index = 0; index < waypointCount; ++index)
        {
            BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
            if (waypoint == nullptr)
                continue;
            // Each text gets one half of the buffer.
            FmtStr marker(waypoint->Marker);
            StoryStarResolveIDs(&marker);
            int const half = g_NNTextScratchCapacity / 2;
            FormatFmtStrMadLib(&marker, g_NNTextScratchA, half, false);
            wchar_t* const second = g_NNTextScratchA + half;
            FormatFmtStrMadLib(entry, second, half, false);
            if (wcscmp(second, g_NNTextScratchA) == 0)
                return true;
        }
        return false;
    }
} // namespace

// Retail: 0x004bc2a0
void CNNStoryStar::RebuildHistoryText()
{
    CRichTextWin* const target = m_HistoryText;
    target->ClearContent();
    RenderDisplayList rdl;
    rdl.Append(CStyleNode(TEXT_STYLE_BODY));

    m_HistoryShownCount = (int)s_StoryStar.History.size();
    if (s_StoryStar.History.size() == 0)
    {
        LoadIDsIntoRdl(IDS_NO_MISSION_INFORMATION, rdl);
    }
    else
    {
        bool anyShown = false;
        bool currentFound = false;
        for (FmtStr const& entry : s_StoryStar.History)
        {
            FormatFmtStrMadLib(&entry, g_NNTextScratchB, g_NNTextScratchCapacity, true);
            wchar_t const* text = g_NNTextScratchB;

            if (m_MissionMode)
            {
                // The newest objective that is a waypoint of the mission is highlighted.
                if (g_NNTextScratchB[0] == LOG_LINE_MARKER)
                    continue;
                bool const match = !currentFound && MatchesCurrentWaypoint(&entry);
                if (match)
                {
                    currentFound = true;
                    rdl.Append(CStyleNode(TEXT_STYLE_BODY_HIGHLIGHT));
                }
                else
                    rdl.Append(CStyleNode(TEXT_STYLE_BODY));
            }
            else
            {
                if (g_NNTextScratchB[0] != LOG_LINE_MARKER)
                    continue;
                text = g_NNTextScratchB + 1;
            }

            if (anyShown)
            {
                wcscpy(g_NNTextScratchA, L"\n");
                AppendTextMaybeXMLRdl(g_NNTextScratchA,
                                      (unsigned)wcslen(g_NNTextScratchA), rdl, false);
            }

            bool heading = false;
            if (entry.GetMadLibID() == IDS_LOG_HEADING)
            {
                heading = true;
                rdl.Append(CStyleNode(TEXT_STYLE_BODY_HIGHLIGHT));
            }

            // A text without a colon gets a heading such as "Objective:".
            if (wcschr(g_NNTextScratchB, L':') == nullptr && !heading)
            {
                unsigned prefix = IDS_LOG_PERSONAL_ENTRY;
                if (m_MissionMode)
                {
                    if (g_NNMainButton->GetForceMissionLog() && !anyShown)
                        prefix = IDS_LOG_MISSION_FAILURE;
                    else
                        prefix = IDS_LOG_OBJECTIVE;
                }
                GetIDsStringWWithRawFallback(prefix, g_NNTextScratchA, g_NNTextScratchCapacity);
                wcsncat_s(g_NNTextScratchA, text, _TRUNCATE);
                AppendTextMaybeXMLRdl(g_NNTextScratchA,
                                      (unsigned)wcslen(g_NNTextScratchA), rdl, false);
            }
            else
            {
                AppendTextMaybeXMLRdl(text, (unsigned)wcslen(text), rdl, false);
            }
            anyShown = true;
        }
    }

    target->AppendContent(rdl);
}

// Retail: 0x004bc830
void CNNStoryStar::LoadAutosave()
{
    if (!SinglePlayer())
    {
        MenuNavSetIntroModeRequest(INTRO_MODE_RELOAD_CHARACTER);
        HUDPostCommand(USER_EXIT_GAME, false);
        return;
    }

    CharacterID charID;
    if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_ANSWERED)
    {
        int count = 0;
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        while (g_LoginMgr.Characters.Traverse(node, true))
            ++count;
        for (int index = 0; index < count; ++index)
        {
            CharacterSet::CharacterInfo const* const info = g_LoginMgr.CharacterAt(index);
            if (info->IsAutoSave)
            {
                charID = info->ID;
                break;
            }
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "Failed to retrieve available save games\n");
    }

    if (charID.Buffer[0] != 0)
    {
        QueueLoadGameCharacter(&charID, true);
        return;
    }
    // Without an autosave the player chooses a game.
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, "Failed to find character to reload\n");
    OpenNNLoadSave(NN_LOAD_SAVE_MODE_STORY_STAR);
}

// Retail: 0x004bc940
void CNNStoryStar::Draw()
{
    CWinControl::Draw();
    if (m_PendingScrollY >= 0)
    {
        m_HistoryText->SetScrollOrigin(0, m_PendingScrollY);
        m_PendingScrollY = -1;
    }
}

// Retail: 0x004bc970
void CNNStoryStar::Update()
{
    CWin3D::Update();
    if (m_HistoryShownCount != (int)s_StoryStar.History.size())
        RebuildHistoryText();
}

CMissionLogMoveToNNWindow::CMissionLogMoveToNNWindow()
    : m_Icon(nullptr)
{
}

// Retail: 0x004bd510
CMissionLogMoveToNNWindow::~CMissionLogMoveToNNWindow()
{
}

// Retail: 0x004bcd30
bool CMissionLogMoveToNNWindow::Create(CWin3D* newParent, void* data)
{
    Vector const start = {0.0f, ICON_CENTRE_Y, ICON_DEPTH};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    m_Icon = CreateButtonControl(BUTTON_FLAGS_NONE, "DummyMissionLog", STORY_STAR_ICON_MESH,
                                 nullptr, nullptr, nullptr, &start, nullptr, &zero, NO_TOOL_TIP,
                                 NO_TOOL_TIP, NO_COMMAND);

    Vector const end = {ICON_BUTTON_X, ICON_BUTTON_Y, ICON_DEPTH};
    CButtonMover::Start(ICON_TO_BUTTON_SECONDS);
    AddButton(m_Icon, &start, &end);

    SetOffset(0.0f, 0.0f, 0.0f);
    return CWin3D::Create(newParent, data);
}

// Retail: 0x004bce50
void CMissionLogMoveToNNWindow::Update()
{
    if (!CButtonMover::IsActive())
    {
        CWin3D::DeleteTree(this);
        return;
    }
    CWin3D::Update();
    CButtonMover::Update();
}

CMissionLogMoveFromNNWindow::CMissionLogMoveFromNNWindow()
{
}

// Retail: 0x004bceb0
bool CMissionLogMoveFromNNWindow::Create(CWin3D* newParent, void* data)
{
    Vector const start = {ICON_BUTTON_X, ICON_BUTTON_Y, ICON_DEPTH};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    m_Icon = CreateButtonControl(BUTTON_FLAGS_NONE, "DummyMissionLog", STORY_STAR_ICON_MESH,
                                 nullptr, nullptr, nullptr, &start, nullptr, &zero, NO_TOOL_TIP,
                                 NO_TOOL_TIP, NO_COMMAND);

    Vector const end = {0.0f, ICON_CENTRE_Y, ICON_DEPTH};
    CButtonMover::Start(ICON_FROM_BUTTON_SECONDS);
    AddButton(m_Icon, &start, &end);

    SetOffset(0.0f, 0.0f, 0.0f);
    return CWin3D::Create(newParent, data);
}
