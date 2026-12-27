// The window that shows chat messages.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp.

#include "MsgWin.h"

#include "Core/GameOptions.h"
#include "Core/Player.h"
#include "Common/Fonts/IDsStrings.h"
#include "Space/PlayerSpawn.h"
#include "Interface/WinFactory.h"
#include "Interface/Win3D.h"

#include "Common/Reputation.h"

#include <ctime>
#include <map>

namespace
{
    // In fractions of the screen.
    constexpr float MSG_WIN_DEFAULT_X = -0.51f;
    constexpr float MSG_WIN_DEFAULT_Y = 0.25f;
    constexpr float MSG_WIN_DEFAULT_WIDTH = 1.0f;
    constexpr float MSG_WIN_HEIGHT = 0.39f;
} // namespace

// Retail: 0x0046a4a0
void ChatShowMsgWin(bool show)
{
    g_ChatMsgWinWanted = show;
    if (show)
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->ShowAndActivate();
    }
    else
    {
        if (g_ChatMsgWin != nullptr)
            g_ChatMsgWin->HideAndDeactivate();
    }
}

// Retail: 0x0046b650
void ChatDestroyMsgWin()
{
    if (g_ChatMsgWin == nullptr)
        return;
    CWin3D::DeleteTree(g_ChatMsgWin);
    g_ChatMsgWin = nullptr;
}

// Retail: 0x0046b450
void ChatPlaceMsgWinForTrade(bool tradeLayout)
{
    if (g_ChatMsgWin == nullptr)
        return;
    g_ChatMsgWin->SetAtScreenEdge(!tradeLayout);
    if (!tradeLayout)
    {
        Vector const position = {MSG_WIN_DEFAULT_X, MSG_WIN_DEFAULT_Y, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(MSG_WIN_DEFAULT_WIDTH, MSG_WIN_HEIGHT);
    }
    else
    {
        Vector const position = {-0.275f, 0.045f, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(0.56f, MSG_WIN_HEIGHT);
    }
}

namespace
{
    CWinfactory<CMsgWin> s_MsgWinFactory("MsgWin");
} // namespace

CMsgWin::CMsgWin()
    : m_Snapshot(nullptr)
    , m_SnapshotGeneration(0)
    , m_AtScreenEdge(true)
{
}

// Retail: 0x0046c4c0
CMsgWin::~CMsgWin()
{
}

bool CMsgWin::HitTest(Vector const* /*Ray*/)
{
    // The mouse goes through the window to space.
    return false;
}

// Retail: 0x0046c1d0
void CMsgWin::Update()
{
    std::map<unsigned int, unsigned int>* const changed =
        Reputation::GetChangedAffiliationClientMap();
    if (changed != nullptr)
    {
        for (auto& [connection, affiliation] : *changed)
        {
            if (connection != GetPlayerConnectionID())
                continue;
            // The map has the old affiliation.
            unsigned const lost = affiliation;
            unsigned current = NO_AFFILIATION;
            int const playerVibe = GetPlayerRepVibe();
            Reputation::Vibe::GetAffiliation(playerVibe, current, false);
            if (lost != NO_AFFILIATION)
            {
                wchar_t name[0x80];
                if (GetIDsStringWWithRawFallback(Reputation::GetName(lost), name, (int)_countof(name)) == 0)
                    name[0] = 0;
                ChatPostLostAffiliation(name);
            }
            if (current == NO_AFFILIATION)
                continue;

            wchar_t name[0x80];
            if (GetIDsStringWWithRawFallback(Reputation::GetName(current), name, (int)_countof(name)) == 0)
                name[0] = 0;
            ChatPostNewAffiliation(name);
        }
        changed->clear();
    }

    if (m_Snapshot != nullptr)
    {
        if (g_Chat != nullptr)
        {
            ChatMessageStore& store = g_Chat->Messages;
            int const ticks = (int)clock();
            int const nowMs = (ticks / 1000) * 1000;
            if ((unsigned)(nowMs - store.LastClockMs) > (unsigned)store.MaxAgeMs)
                store.RebuildRecent();
        }
        if (m_SnapshotGeneration != m_Snapshot->Generation)
            RefreshFromSnapshot();
    }
    CRichTextWin::Update();
}

void CMsgWin::Draw()
{
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    CRichTextWin::Draw();
}

// Retail: 0x0046c410
void CMsgWin::RefreshFromSnapshot()
{
    if (m_Snapshot == nullptr)
        return;
    ClearContent();
    CRDLRefNode ref(m_Snapshot->Display);
    AppendNode(ref);
    m_SnapshotGeneration = m_Snapshot->Generation;
}

// Retail: 0x0046b580
void ChatCreateMsgWin()
{
    if (g_ChatMsgWin != nullptr || g_Chat == nullptr)
        return;
    g_ChatMsgWin = static_cast<CMsgWin*>(WinFactoryCreate("MsgWin", "MsgWin", nullptr, nullptr));
    if (g_ChatMsgWin != nullptr)
    {
        Vector const position = {MSG_WIN_DEFAULT_X, MSG_WIN_DEFAULT_Y, -1.0f};
        g_ChatMsgWin->SetPosition(&position);
        g_ChatMsgWin->SetNormSize(MSG_WIN_DEFAULT_WIDTH, MSG_WIN_HEIGHT);
    }
    g_ChatMsgWin->SetSnapshot(&g_Chat->Messages.Recent);
    g_ChatMsgWin->ShowAndActivate();
    g_ChatMsgWin->SetDrawFrame(false);
    g_ChatMsgWin->SetAlignMode(RICH_ALIGN_BOTTOM);
    g_ChatMsgWin->SetAutoScrollbar(false);
}
