// CIntroFocus, the client state of the main menu, with the states between which it changes.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#pragma once

#include "Core/ClientState.h"
#include "Server/IServerTypes.h"
#include "Image.h"

#include <windows.h>

class CWinControl;
struct CWin3D;
struct IEnvironment;

// States of the menu. The pages' Result and the commands of the main menu are values of it too.
enum MenuState : int
{
    MENU_STATE_NONE = 0,                  // as a Result: no next state yet
    MENU_STATE_MAIN_MENU = 1,
    // Single player goes to MENU_STATE_SINGLE_CHARACTER_SELECT; multiplayer logs in to the server.
    MENU_STATE_LOGIN = 2,
    MENU_STATE_LOAD_GAME = 3,              // goes to MENU_STATE_LOGIN
    // Goes to MENU_STATE_SERVER_SELECT, or to MENU_STATE_ACCOUNT_SELECT without an account.
    MENU_STATE_MULTIPLAYER = 4,
    MENU_STATE_SERVER_SELECT = 5,
    MENU_STATE_ACCOUNT_SELECT = 6,
    // Goes to MENU_STATE_CHARACTER_SELECT.
    MENU_STATE_BACK_TO_CHARACTER_SELECT = 8,
    MENU_STATE_CHARACTER_SELECT = 9,
    MENU_STATE_OPTIONS = 10,
    MENU_STATE_EXIT = 11,
    MENU_STATE_ENTER_GAME = 12,            // selects the character, goes to MENU_STATE_IN_GAME
    MENU_STATE_QUIT = 13,                 // the single player session failed
    MENU_STATE_CHARACTER_CREATE = 14,
    MENU_STATE_NEW_GAME = 16,              // character of Restart.fl, goes to MENU_STATE_ENTER_GAME
    MENU_STATE_FLASHER = 17,              // runs Flasher.exe
    MENU_STATE_SINGLE_CHARACTER_SELECT = 18, // the saved games
    // Back from the game, with INTRO_MODE_CHARACTER_SELECT or INTRO_MODE_RELOAD_CHARACTER.
    MENU_STATE_RETURN_FROM_GAME = 19,
    // Leaves the menu.
    MENU_STATE_IN_GAME = 20,
};

// How the menu starts the next time. Set as a request before the menu is entered.
enum IntroMode : int
{
    INTRO_MODE_NONE = 0,                  // the main menu
    INTRO_MODE_CHARACTER_SELECT = 2,      // back to the list of characters
    INTRO_MODE_SERVER_SELECT = 3,         // the connection was lost
    INTRO_MODE_RELOAD_CHARACTER = 4,      // the same character enters the game again
};

struct MenuNavState
{
    MenuState CurrentState = MENU_STATE_NONE;
    MenuState PrevState = MENU_STATE_NONE;
    // Character for MENU_STATE_ENTER_GAME, when PickedCharacterValid is set. Otherwise the autosave
    // is used.
    CharacterID PickedCharacter;
    bool PickedCharacterValid = false;
    CUIImage LogoImage;
    CWin3D* ActivePage = nullptr;
    bool LoadingScreenSettled = false; // the loading screen was reset after the first frame
    // The next MENU_STATE_MAIN_MENU starts the single player session again.
    bool FromMultiplayer = false;
    // Part of a millisecond that the scripts have not received yet.
    float ScriptTimeRemainder = 0.0f;

    // Connects to the local server and requests the saved games. False when a step fails.
    bool StartSinglePlayer();

    // Can change CurrentState, which enters a further state in the same Update.
    void EnterState(MenuState state);

    // Returns the next client state, CLIENT_STATE_STAY to stay in the menu.
    ClientState Update(float deltaSeconds);

    void ReleaseActivePage();

    // The scene behind the menu.
    void EnterIntroBase(UniverseBaseID baseID);

private:
    void EnterMainMenu();
    void EnterLogin();
    void EnterMultiplayer();
    void EnterServerSelect();
    void EnterAccountSelect();
    void EnterCharacterSelect();
    void EnterCharacterCreate();
    void StartNewGame();
    void EnterGame();
    void EnterSingleCharacterSelect();
    void ReturnFromGame();
    void RestoreIntroBase();

    // Takes the result of the active page. Returns as Update does.
    ClientState PollState();
    void PollCharacterSelect();
    void PollSingleCharacterSelect();
    void PollOptions();
    void UpdateIntroScene(float deltaSeconds);
    // After BeginClientRenderFrame.
    void DrawIntroFrame();
};

// The latch is the mode of the current menu.
IntroMode MenuNavGetIntroModeLatch();
void MenuNavSetIntroModeRequest(IntroMode mode);
IntroMode MenuNavGetIntroModeRequest();
bool MenuNavIsServerSelectActive();
void MenuNavConsumeIntroModeRequest(); // moves the request into the latch

// The version line of the options menu and the server list: the version of the game, then the one
// of the decomp. The caller deletes it. nullptr if the control cannot be created.
CWin3D* CreateMenuVersionText(CWin3D* parent);

// [MainMenu] show_single_player_buttons and show_multiplayer_button.
bool MainMenuEntryShown(MenuState command);

IEnvironment* GetIntroFocusState();
