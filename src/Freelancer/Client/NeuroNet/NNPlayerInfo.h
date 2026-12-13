// The player information sheet ("PLAYER STATUS"): the player's statistics on the right (level,
// worth, missions, kills by ship class, play time, visits) and six rows of the factions the player
// has met on the left, each with its reputation bar; a click on a row replaces the statistics
// with that faction's infocard.
//
// Opened by the NeuroNet main button (panel USER_PLAYER_STATS, NNMainButton.cpp) through the
// "NN_PlayerInfo" factory. It shares CNNHelp's CHAR_infowindow.cmp mesh.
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

// The REQUEST_PLAYER_STATS block's header and its two tables.
struct PlayerStatsHeader;                   // Server/IServerTypes.h
struct PlayerStatsShipKills;                // Server/IServerTypes.h
namespace Reputation { struct Relation; }   // Common/Reputation.h

// One faction row (an element of CNNPlayerInfo::m_Factions).
struct NNPlayerInfoFaction
{
    unsigned GroupID;
    float Attitude;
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
    // Also gives the "li_p_grp" group the visit flags 0x41 (told to the server) and sets
    // g_NNPlayerInfo. payloadByte is the factory payload's low byte.
    explicit CNNPlayerInfo(unsigned char payloadByte);
    // Clears g_NNPlayerInfo (no test that it is this one).
    ~CNNPlayerInfo() override;

    // Multiplayer hides the next-level requirement and can also hide the player's worth.
    bool Create(CWin3D* newParent, void* data) override;
    // With the HUD option on: fill the six rows from m_FirstRow, join the
    // frame column, CWinControl's Draw, a darkening quad over each visible row's reputation bar,
    // then once a second (m_StatsRequestTimer) ask the server for fresh stats.
    void Draw() override;
    // WIN_MSG_HIDE removes the window from its parent and deletes it
    // (every child first); anything else is CWinControl's ProcessMessage.
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_NOTIFY_SCROLL_VALUE from the scroll: m_FirstRow = b. WIN_NOTIFY_CLICK: the close
    // button closes the main button's panel; the infocard's close button restores the
    // statistics; a faction frame opens that faction's infocard. Everything else returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The statistics texts from stats and shipKills, then the faction list rebuilt from
    // reputations: every group the player has visit bit 0 for (the visit map) that is not a
    // story faction; sorted, and the scroll's range set.
    void OnPlayerStats(PlayerStatsHeader const* stats, PlayerStatsShipKills const* shipKills,
                       Reputation::Relation const* reputations);
    // Bubble passes over the faction rows until one swaps nothing,
    // ascending by attitude, the player's own affiliation (multiplayer) counted 10 higher.
    void SortFactions();
    // The infocard of the faction in row (not tested against
    // the count): the title becomes its name, the statistics are hidden, the card and its close
    // button shown. Nothing without rows or without an infocard.
    void ShowFactionInfocard(int row);

private:
    static constexpr int FACTION_ROWS = 6;

    CWinControl* m_CloseButton;                 // "PlayerInfoCloseButton"
    CWinControl* m_PlayerStatsTitle;            // "PlayerStatsTitle"
    CWinControl* m_FactionFrames[FACTION_ROWS];
    CWinControl* m_FactionNames[FACTION_ROWS];
    CWinControl* m_UnfriendlyBars[FACTION_ROWS];
    CWinControl* m_FriendlyBars[FACTION_ROWS];
    CUIScroll* m_Scroll;                        // "PlayerInfoScroll"
    CWinControl* m_StatValues[PLAYER_STAT_COUNT];
    CWinControl* m_StatHeadings[PLAYER_STAT_COUNT];
    CRichTextWin* m_FactionInfoCard;            // "FactionInfoCard"
    CWinControl* m_CloseInfocardButton;         // "NavMapCloseInfocardButton"
    CWinControl* m_CloseInfocardText;           // "NavMapCloseInfocardText"
    // The factory payload's low byte, kept in the original's std::vector allocator byte; never
    // read.
    unsigned char m_FactionsAllocator;
    std::vector<NNPlayerInfoFaction> m_Factions;
    int m_FactionCount;                        // kept next to the vector, as in the original
    int m_FirstRow;                            // the scroll's value
    float m_StatsRequestTimer;

private:
    CNNPlayerInfo(CNNPlayerInfo const&) = delete;
    CNNPlayerInfo& operator=(CNNPlayerInfo const&) = delete;
};

// The "NN_PlayerInfo" window factory. Its Create is not the generic CWinfactory<T>::Create: the
// constructor takes the payload's low byte.
class CNNPlayerInfoFactory : public CWinFactory
{
public:
    explicit CNNPlayerInfoFactory(char const* name)
        : CWinFactory(name)
    {
    }

    CWin3D* Create(CWin3D* parent, void* payload) override;
};

// The open CNNPlayerInfo, or null. Written by its constructor and destructor; read only by
// NNPlayerInfoOnPlayerStats.
extern CNNPlayerInfo* g_NNPlayerInfo;

// REQUEST_PLAYER_STATS arrived (with the block, its ship-kill table and its reputation table):
// an open CNNPlayerInfo takes all three (OnPlayerStats); otherwise
// CNNDealer::ApplyPlayerStatsFeeling gets the reputation count and table.
void NNPlayerInfoOnPlayerStats(PlayerStatsHeader const* stats, PlayerStatsShipKills const* shipKills,
                               Reputation::Relation const* reputations);
