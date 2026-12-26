// The state and the functions that the NeuroNet windows share.
//
// Retail: freelancer.exe, the NeuroNet system functions around NN_Pause and NN_MainButton.

#pragma once

#include "Math/Math3D.h"

// Pauses the game for a modal dialog and shows the cursor. Returns the previous cursor flag for
// NNModalResumeGame.
bool NNModalPauseGame();

void NNModalResumeGame(bool cursorDrawFlag);

// A NeuroNet window holds the screen, and other windows and input must wait. The jump of the
// player's ship sets it too.
extern bool g_NNScreenUp;

// Null without the NeuroNet bar.
class CNNMainButton;
class CWinControl;
extern CNNMainButton* g_NNMainButton;

// Does nothing when the main button exists.
void NNSystemInit(bool createMainButton);

void NNSystemShutdown();

// The mission message window (NNMissionMessage.h), or null.
extern CWinControl* g_NNMissionMessage;

// Also clears g_NNScreenUp.
void NNMissionMessageDestroy();

// While set, StoryStarReset keeps the pending list of the story star.
extern bool g_NNStoryStarKeepPending;

// Null without a main button.
CWinControl* NNMainButtonGetPanelButton(int panelID);

// The arrival caption (NNArrivalText.h), or null.
class CNNArrivalText;
extern CNNArrivalText* g_NNArrivalText;

// Calls ShowSystemArrival(false) and creates the window when needed.
void NNArrivalTextShow();

// Closes the open panel. The other NeuroNet windows call it before they build their controls.
void NNMainButtonOnModalOpen();

// Closes the open panel and the window that the bar of the base has opened.
void NNCloseOpenPanels();

void NNMainButtonSetPanelOrigin(int panelID, const Vector* origin);

bool NNMainButtonHasActivePanel();

// Takes the mouse message that no control has used. In space it goes to the mouse flight; in a base
// it shows the hint to click on a character or a room.
void NNMainButtonOnUnclaimedMouse(unsigned msg, unsigned wParam, unsigned lParam);
