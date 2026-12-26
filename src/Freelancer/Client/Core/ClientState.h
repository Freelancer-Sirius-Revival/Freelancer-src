// The client state machine. The Update of the current state returns the id of the next one.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include "IEnvironment.h"

// SPACE is CSpaceApp, BASE is CGF, MENU is CIntroFocus and MISSION_BRIEFING is CMissionBriefing.

enum ClientState : int
{
    CLIENT_STATE_STAY = 0,             // keep the current state
    CLIENT_STATE_QUIT = 1,
    CLIENT_STATE_SPACE = 2,
    CLIENT_STATE_BASE = 3,
    // The player's ship has docked. Keeps the state.
    CLIENT_STATE_DOCKED = 4,
    // A launch script has started. Keeps the state.
    CLIENT_STATE_LAUNCHING = 5,
    CLIENT_STATE_MENU = 6,
    CLIENT_STATE_LOAD_GAME = 7,
    CLIENT_STATE_MISSION_BRIEFING = 8,
};
IEnvironment* EnterClientState(ClientState stateID, IEnvironment* previousState = nullptr);

// The character that LOAD_GAME logs in.
struct CharacterID;
extern CharacterID g_LoadGameCharacterID;
// Entered instead of the state that Update returns.
extern ClientState g_PendingClientStateID;
// Queues LOAD_GAME. Does nothing for an empty charID.
void QueueLoadGameCharacter(const CharacterID* charID, bool skipAutosave);
// The queued state, which is cleared, or else stateID.
ClientState ConsumePendingClientState(ClientState stateID);

// Updates the current state and ignores the state that it returns.
void CallClientStateUpdateSlot(float deltaSeconds);

// True in the main menu.
bool IsClientIntroEnvironment();
