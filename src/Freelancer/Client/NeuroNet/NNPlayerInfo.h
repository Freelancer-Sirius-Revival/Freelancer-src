// The player information window ("PLAYER STATUS"): the statistics of the player, and the factions
// that the player has met with their reputation. A click on a faction shows its info card in place
// of the statistics.
//
// Retail: freelancer.exe, class NN_PlayerInfo.

#pragma once

#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>
#include <vector>

class CRichTextWin;
class CUIScroll;

struct PlayerStatsHeader;                   // Server/IServerTypes.h
struct PlayerStatsShipKills;                // Server/IServerTypes.h
namespace Reputation { struct Relation; }   // Common/Reputation.h

struct NNPlayerInfoFaction
{
    unsigned GroupID;
    float Attitude;
};

// The controls of a faction. One of the bars shows the attitude.
struct FactionRow
{
    CWinControl* Frame = nullptr;
    CWinControl* Name = nullptr;
    CWinControl* UnfriendlyBar = nullptr;
    CWinControl* FriendlyBar = nullptr;
};

enum PlayerStatSlot
{
    PLAYER_STAT_LEVEL,
    PLAYER_STAT_WORTH,
    PLAYER_STAT_NEXT_LEVEL,
    PLAYER_STAT_MISSIONS,
    PLAYER_STAT_TOTAL_KILLS,
    PLAYER_STAT_PLAY_TIME,
    PLAYER_STAT_SYSTEMS_VISITED,
    PLAYER_STAT_BASES_VISITED,
    PLAYER_STAT_JUMP_HOLES,
    PLAYER_STAT_FIGHTERS_KILLED,
    PLAYER_STAT_FREIGHTERS_KILLED,
    PLAYER_STAT_TRANSPORTS_KILLED,
    PLAYER_STAT_BATTLESHIPS_KILLED,
    PLAYER_STAT_COUNT
};

class CNNPlayerInfo : public CWinControl
{
public:
    // Also marks the factions of always_listed_factions as visited.
    CNNPlayerInfo();
    ~CNNPlayerInfo() override;

    // Multiplayer hides the requirement of the next level.
    bool Create(CWin3D* newParent, void* data) override;
    // Requests fresh statistics once a second. Does nothing while the HUD is hidden.
    void Draw() override;
    // WIN_MSG_HIDE deletes this object.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    // Lists the factions that the player has met, without those of the story.
    void OnPlayerStats(PlayerStatsHeader const* stats, PlayerStatsShipKills const* shipKills,
                       Reputation::Relation const* reputations);
    // By rising attitude, the player's own faction last.
    void SortFactions();
    // Does nothing when the row is gone or the faction has no info card.
    void ShowFactionInfocard(int row);

private:
    static constexpr int FACTION_ROWS = 6;

    CWinControl* m_CloseButton;
    CWinControl* m_PlayerStatsTitle;
    FactionRow m_Rows[FACTION_ROWS];
    CUIScroll* m_Scroll;
    CWinControl* m_StatValues[PLAYER_STAT_COUNT];
    CWinControl* m_StatHeadings[PLAYER_STAT_COUNT];
    CRichTextWin* m_FactionInfoCard;
    CWinControl* m_CloseInfocardButton;
    CWinControl* m_CloseInfocardText;
    std::vector<NNPlayerInfoFaction> m_Factions;
    int m_FirstRow;                            // the value of m_Scroll
    float m_StatsRequestTimer;

private:
    void CreateFactionRow(int index);
    void CreateStatRows();
    void OnClick(CWinControl const* sender);
    // Shows the statistics again.
    void CloseFactionInfocard();
    // affiliation is the player's own faction, whose name pulses.
    static void ShowFaction(FactionRow& row, NNPlayerInfoFaction const& faction,
                            unsigned affiliation);
    static void HideRow(FactionRow& row);

    CNNPlayerInfo(CNNPlayerInfo const&) = delete;
    CNNPlayerInfo& operator=(CNNPlayerInfo const&) = delete;
};


// The open window, or null.
extern CNNPlayerInfo* g_NNPlayerInfo;

// The reply to REQUEST_PLAYER_STATS. Without an open window the dealer gets the reputations.
void NNPlayerInfoOnPlayerStats(PlayerStatsHeader const* stats, PlayerStatsShipKills const* shipKills,
                               Reputation::Relation const* reputations);
