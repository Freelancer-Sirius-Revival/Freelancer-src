// CIntroFocus: the states of the main menu and their pages.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, class IntroFocus.

#include "MenuNavState.h"

#include "Core/Player.h"
#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"
#include "Core/ClientState.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "NeuroNet/Chat/MsgWin.h"
#include "Network/ConnectFlow.h"
#include "DACOM/DACOM.h"
#include "Decomp/DecompStrings.h"
#include "Decomp/DecompVersion.h"
#include "Core/DataConfigProgress.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Common/Fonts/FontImp.h"
#include "GameFlow/Thorn/Script.h"
#include "Core/Globals.h"
#include "Core/FrameTimer.h"
#include "GameFlow/LocationController.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/LoadingScreen.h"
#include "Network/LoginMgr.h"
#include "Common/Audio/ClientSoundArch.h"
#include "NeuroNet/NNPreferences.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "PageAccountSelect.h"
#include "PageCharacterCreate.h"
#include "PageCharacterSelect.h"
#include "PageCharacterSelectSingle.h"
#include "PageServerSelect.h"
#include "PageOptions.h"
#include "Space/PlayerSpawn.h"
#include "GameFlow/RoomCamera.h"
#include "GameFlow/RoomControl.h"
#include "Network/ServerConnect.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Letterbox.h"
#include "Interface/Controls/TextWin.h"
#include "TypeSelect.h"
#include "Interface/UIPage/UIPage.h"
#include "Interface/UIPage/UIPageDesc.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"
#include "Interface/WinControl.h"

#include "GameFlow/GF.h"
#include "GameFlow/NavBar.h"

#include "Common/PlayerAccount.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"
#include "Common/FLIDMaker.h"

#include <algorithm>
#include <math.h>
#include <process.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include <list>

int g_VersionFormatIds = IDS_VERSION_FORMAT;

namespace
{
    // Place of the entries of the main menu, from top to bottom.
    float const MAIN_COLUMN_POS_X = -0.330000013f;
    float const MAIN_COLUMN_POS_Z = -1.0f;
    float const MAIN_COLUMN_POS_Y0 = 0.155000001f;
    float const MAIN_COLUMN_POS_Y_STEP = 0.081500001f;
    float const MAIN_COLUMN_BOX_WIDTH = 0.25f;
    // The part that lights up and takes the click. With the height of the font instead, the boxes
    // would overlap at a high resolution.
    float const MAIN_COLUMN_BOX_HEIGHT = 0.03f;

    // Longest step of the scene, the scripts and the room objects.
    constexpr double MAX_SCENE_FRAME_SECONDS = 0.2;
    constexpr double MILLISECONDS_PER_SECOND = 1000.0;
    constexpr double SECONDS_PER_MILLISECOND = 0.001;

    float const VERSION_POS_X = 0.319999993f;
    float const VERSION_POS_Y = -0.349999994f;
    float const VERSION_POS_Z = -1.0f;

    char const FRONT_BUTTON_MESH[] = "Interface\\NeuroNet\\Inventory\\FRONT_button.cmp";
    char const SHORT_OPTIONS_BOX[] = "Interface\\NeuroNet\\Inventory\\FRONT_shortoptions_box.cmp";
    char const INFO_WINDOW_MESH[] = "Interface\\LoadSave\\FRONT_infowindow.cmp";

    char const PAGE_SERVER_SELECT[] = "Interface\\intro\\PAGE_ServerSelect.page";
    char const PAGE_ACCOUNT_SELECT[] = "Interface\\intro\\PAGE_AccountSelect.page";
    char const PAGE_CHARACTER_SELECT[] = "Interface\\intro\\PAGE_CharacterSelect.page";
    char const PAGE_CHARACTER_CREATE[] = "Interface\\intro\\PAGE_CharacterCreate.page";
    char const PAGE_CHAR_SELECT_SINGLE[] = "Interface\\intro\\PAGE_CharSelectSingle.page";

    struct MainColumnSlot
    {
        unsigned LabelIDs;
        MenuState Command;
    };

    MainColumnSlot const MAIN_COLUMN_SLOTS[CTypeSelect::BUTTON_COUNT] = {
        {IDS_NEW_GAME, MENU_STATE_NEW_GAME},
        {IDS_LOAD_GAME, MENU_STATE_LOAD_GAME},
        {IDS_MAIN_MENU_MULTIPLAYER, MENU_STATE_MULTIPLAYER},
        {IDS_OPTIONS, MENU_STATE_OPTIONS},
        {IDS_EXIT, MENU_STATE_EXIT},
    };

    // [MainMenu] show_single_player_buttons, show_multiplayer_button.
    bool s_ShowSinglePlayerButtons = true;
    bool s_ShowMultiplayerButton = true;

    // [MainMenu] intro_bases (0 = as many as universe.ini has) and new_intro_each_visit.
    constexpr int DEFAULT_INTRO_BASE_COUNT = 3;
    int s_IntroBaseCount = DEFAULT_INTRO_BASE_COUNT;
    bool s_NewIntroEachVisit = true;

    const DecompExtended::Key MAIN_MENU_KEYS[] = {
        DecompExtended::Bool("MainMenu", "show_single_player_buttons",
                           &s_ShowSinglePlayerButtons, true, DecompExtended::SIDE_CLIENT,
                           "The main menu shows NEW GAME and LOAD GAME; false leaves their "
                           "places in the column empty."),
        DecompExtended::Bool("MainMenu", "show_multiplayer_button", &s_ShowMultiplayerButton,
                           true, DecompExtended::SIDE_CLIENT,
                           "The main menu shows MULTIPLAYER; false leaves its place in the "
                           "column empty."),
        DecompExtended::Int("MainMenu", "version_format_ids", &g_VersionFormatIds, IDS_VERSION_FORMAT,
                          DecompExtended::SIDE_CLIENT, "string id",
                          "Format string for the main menu and server list version. "
                          "Include two %d placeholders for the major and minor numbers.")
            .Range(0.0, 1048575.0),
        DecompExtended::Int("MainMenu", "intro_bases", &s_IntroBaseCount, DEFAULT_INTRO_BASE_COUNT,
                          DecompExtended::SIDE_CLIENT, "bases",
                          "Number of intro bases the main menu picks its scene from at random: "
                          "Intro1_Base up to IntroN_Base of universe.ini. 0 counts them from "
                          "Intro1_Base on up to the first that is missing.")
            .Range(0.0, 99.0),
        DecompExtended::Bool("MainMenu", "new_intro_each_visit", &s_NewIntroEachVisit, true,
                           DecompExtended::SIDE_CLIENT,
                           "Each return to the main menu picks a new intro scene at random; "
                           "false keeps the one picked at startup for the whole session."),
    };

    DecompExtended::Registration s_MainMenuKeysRegistration(MAIN_MENU_KEYS);

    bool MainColumnSlotShown(MenuState command)
    {
        if (command == MENU_STATE_NEW_GAME || command == MENU_STATE_LOAD_GAME)
            return s_ShowSinglePlayerButtons;
        if (command == MENU_STATE_MULTIPLAYER)
            return s_ShowMultiplayerButton;
        return true;
    }

    // Returns N of IntroN_Base. The pick at startup counts only with three bases and
    // new_intro_each_visit off.
    int PickIntroBaseNumber()
    {
        static int s_PickedNumber = 0;

        int const startupPick = GetIntroConfigState()->IntroBasePick;
        if (s_IntroBaseCount == DEFAULT_INTRO_BASE_COUNT && !s_NewIntroEachVisit)
            return (startupPick == 1 || startupPick == 2) ? startupPick + 1 : 1;

        if (s_PickedNumber != 0 && !s_NewIntroEachVisit)
            return s_PickedNumber;

        int count = s_IntroBaseCount;
        if (count == 0)
        {
            char nickname[0x20];
            for (;;)
            {
                sprintf(nickname, "Intro%d_Base", count + 1);
                if (Universe::GetBaseID(nickname) == 0)
                    break;
                ++count;
            }
        }
        if (count <= 0)
            count = 1;

        s_PickedNumber = (rand() * count) / (RAND_MAX + 1) + 1;
        return s_PickedNumber;
    }

    IntroMode s_IntroModeRequest = INTRO_MODE_NONE;
    IntroMode s_IntroModeLatch = INTRO_MODE_NONE;

    bool s_ServerSelectActive = false;

    // LoadLocationBase reads the no-server-notify flag, so it is cleared last.
    void LeaveIntroBase()
    {
        LeaveClientLocationBase();
        g_GFScriptManager.Shutdown();
        SetPlayerBaseID(0);
        SetPlayerLocationID(0);
        SetFadeImmediate(1.0f);
        SetFadeTarget(0.0f, 1.0f / GetFadeDuration());
        SetClientLocationNoServerNotify(false);
    }

    struct SingleSelectStatic
    {
        char const* Nickname;
        char const* Mesh;
        Vector Offset;
    };

    SingleSelectStatic const SINGLE_SELECT_STATICS[CPageCharacterSelectSingle::STATIC_COUNT] = {
        {"bImg", FRONT_BUTTON_MESH, {-0.34799999f, 0.19499999f, -1.0f}},
        {"bImg", FRONT_BUTTON_MESH, {-0.34900001f, 0.11050000f, -1.0f}},
        {"bImg", FRONT_BUTTON_MESH, {-0.34900001f, 0.029999999f, -1.0f}},
        {"bigBox", SHORT_OPTIONS_BOX, {0.019999999f, -0.019999999f, -0.98000002f}},
        {"smallBox", INFO_WINDOW_MESH, {-0.34999999f, -0.19699999f, -1.0f}},
    };
} // namespace

CWin3D*& CPageCharacterSelectSingle::StaticSlot(int index)
{
    if (index < BUTTON_IMAGE_COUNT)
        return m_ButtonImages[index];
    if (index == BIG_BOX_SLOT)
        return m_BigBox;
    return m_SmallBox;
}

// Call it before the page is created. The page owns the images.
void CPageCharacterSelectSingle::BuildStatics()
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    for (int index = 0; index < STATIC_COUNT; ++index)
    {
        SingleSelectStatic const& slot = SINGLE_SELECT_STATICS[index];
        CWin3D* const created = WinFactoryCreate(slot.Nickname, "StaticControl", this, nullptr);
        StaticSlot(index) = created;
        if (index < BUTTON_IMAGE_COUNT && created == nullptr)
            continue;
        static_cast<CNNStaticControl*>(created)->Init(slot.Mesh, &slot.Offset, nullptr, &zero, false,
                                                      false, false, true, true, false, true, 0, 0,
                                                      false, &zero);
    }
}

void MenuNavState::ReleaseActivePage()
{
    if (ActivePage != nullptr)
    {
        ActivePage->Destroy();
        ActivePage = nullptr;
    }
}

// Retail: 0x005739c0
bool MenuNavState::StartSinglePlayer()
{
    SetMultiPlayer(false);
    FromMultiplayer = false;
    // Decomp-only: the message window stays when chat is allowed in single player.
    if (ChatWindowAllowed())
        ChatCreateMsgWin();
    else
        ChatDestroyMsgWin();
    g_LoginMgr.SetLoginName(L"SinglePlayer");
    g_LoginMgr.SetLoginPassword(L"");
    g_LoginMgr.SetServerPassword(L"");
    if (!ConnectToServer(g_Display.INIPath.Text))
        return false;
    if (!LoginToServer())
        return false;
    g_LoginMgr.Reset();
    g_LoginMgr.ReloadFactions();
    return g_LoginMgr.RequestCharacterInfo() != SERVER_WAIT_FAILED;
}

// Retail: 0x005743a0
void MenuNavState::EnterState(MenuState state)
{
    RefreshLoadingProgress();

    switch (state)
    {
    case MENU_STATE_MAIN_MENU:
        EnterMainMenu();
        break;

    case MENU_STATE_LOGIN:
        EnterLogin();
        break;

    case MENU_STATE_LOAD_GAME:
        CurrentState = MENU_STATE_LOGIN;
        break;

    case MENU_STATE_MULTIPLAYER:
        ShutdownServerConnection();
        ResetMissionOfferAnswer();
        g_LoginMgr.Reset();
        SetMultiPlayer(true);
        FromMultiplayer = true;
        ChatCreateMsgWin();
        CurrentState = MENU_STATE_SERVER_SELECT;
        {
            CPlayerAccount account;
            if (!account.LoadAccount() || !account.VerifyAccount())
                CurrentState = MENU_STATE_ACCOUNT_SELECT;
        }
        LoadingScreenStart();
        break;

    case MENU_STATE_SERVER_SELECT:
    {
        GetPageCharacterSelect().SetCurrentCharacter(g_NoCharacterID);
        LoadingScreenStart();
        ShutdownServerConnection();
        ReleaseActivePage();
        SetClientMouseCursorDrawFlag(true);
        // Decomp-only: also in single player when chat is allowed.
        if (ChatWindowAllowed())
            ChatShowMsgWin(false);
        CPageServerSelect& serverPage = GetPageServerSelect();
        g_LoginMgr.ResetServerLists();
        g_LoginMgr.CreateGun();
        if (!serverPage.GetDesc().LoadFromFile(GetFullFilename(PAGE_SERVER_SELECT)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        serverPage.Create(nullptr, nullptr);
        ActivePage = &serverPage;
        s_ServerSelectActive = true;
        break;
    }

    case MENU_STATE_ACCOUNT_SELECT:
    {
        ReleaseActivePage();
        SetClientMouseCursorDrawFlag(true);
        // Decomp-only: also in single player when chat is allowed.
        if (ChatWindowAllowed())
            ChatShowMsgWin(false);
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (!accountPage.GetDesc().LoadFromFile(GetFullFilename(PAGE_ACCOUNT_SELECT)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        accountPage.Create(nullptr, nullptr);
        ActivePage = &accountPage;
        break;
    }

    case MENU_STATE_EXIT:
    case MENU_STATE_QUIT:
        break;

    case MENU_STATE_BACK_TO_CHARACTER_SELECT:
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        break;

    case MENU_STATE_CHARACTER_SELECT:
    {
        PreConnectReset();
        ReleaseActivePage();
        // Decomp-only: also in single player when chat is allowed.
        if (ChatWindowAllowed())
            ChatShowMsgWin(false);
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (!characterPage.GetDesc().LoadFromFile(GetFullFilename(PAGE_CHARACTER_SELECT)))
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            break;
        }
        characterPage.Create(nullptr, nullptr);
        ActivePage = &characterPage;
        break;
    }

    case MENU_STATE_OPTIONS:
        ReleaseActivePage();
        GetPageOptions().Create(nullptr, nullptr);
        ActivePage = &GetPageOptions();
        break;

    case MENU_STATE_ENTER_GAME:
        EnterGame();
        break;

    case MENU_STATE_CHARACTER_CREATE:
    {
        ReleaseActivePage();
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (!createPage.Load(GetFullFilename(PAGE_CHARACTER_CREATE)))
        {
            CurrentState = MENU_STATE_CHARACTER_SELECT;
            break;
        }
        ActivePage = &createPage;
        break;
    }

    case MENU_STATE_NEW_GAME:
        {
            CharacterSet::CharacterInfo const* const restart = g_LoginMgr.FindRestartCharacter();
            if (restart == nullptr)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      __FILE__, __LINE__,
                      "New game character file not found\n");
                CurrentState = MENU_STATE_MAIN_MENU;
            }
            else
            {
                PickedCharacter = restart->ID;
                PickedCharacterValid = true;
                CurrentState = MENU_STATE_ENTER_GAME;
            }
        }
        break;

    case MENU_STATE_FLASHER:
        ShowWindow(g_ClientGlobals.Window, SW_MINIMIZE);
        _spawnl(_P_WAIT, "Flasher.exe", "Flasher.exe", nullptr);
        ShowWindow(g_ClientGlobals.Window, SW_MAXIMIZE);
        break;

    case MENU_STATE_SINGLE_CHARACTER_SELECT:
        EnterSingleCharacterSelect();
        break;

    case MENU_STATE_RETURN_FROM_GAME:
        ReturnFromGame();
        break;

    default:
        break;
    }
    RefreshLoadingProgress();
}

void MenuNavState::EnterMainMenu()
{
    g_LoginMgr.DestroyGun();

    if (FromMultiplayer)
    {
        ShutdownServerConnection();
        ResetMissionOfferAnswer();
        g_LoginMgr.Reset();
        if (!StartSinglePlayer())
            CurrentState = MENU_STATE_QUIT;
    }

    SetClientMouseCursorDrawFlag(true);
    if (ActivePage != nullptr)
    {
        ActivePage->Destroy();
        ActivePage = nullptr;
    }

    CTypeSelect& column = GetTypeSelect();
    column.NextState = MENU_STATE_NONE;
    column.SetAnimating(false);
    column.SetPendingCommand(MENU_STATE_NONE);
    column.Create(nullptr, nullptr);

    float const boxHeight = MAIN_COLUMN_BOX_HEIGHT;

    for (int index = 0; index < (int)CTypeSelect::BUTTON_COUNT; ++index)
    {
        CWin3D* const created = WinFactoryCreate("bImg", "StaticControl", &column, nullptr);
        column.SetStatic(index, created);
        if (created == nullptr)
            continue;
        float const posY =
            MAIN_COLUMN_POS_Y0 - (float)index * MAIN_COLUMN_POS_Y_STEP;
        Vector const offset = {MAIN_COLUMN_POS_X, posY, MAIN_COLUMN_POS_Z};
        Vector const zeroVector = {0.0f, 0.0f, 0.0f};
        static_cast<CNNStaticControl*>(created)->Init(FRONT_BUTTON_MESH, &offset, nullptr,
                                                      &zeroVector, false, false, false, true, true,
                                                      false, true, 0, 0, false, &zeroVector);
        if (!MainColumnSlotShown(MAIN_COLUMN_SLOTS[index].Command))
            created->HideAndDeactivate();
    }

    for (int index = 0; index < (int)CTypeSelect::BUTTON_COUNT; ++index)
    {
        wchar_t caption[0x40];
        GetIDsStringWWithRawFallback(MAIN_COLUMN_SLOTS[index].LabelIDs, caption, _countof(caption));
        column.GetButtons()[index].Init(&column, caption, MAIN_COLUMN_BOX_WIDTH, boxHeight,
                                   MAIN_COLUMN_SLOTS[index].Command);
        // A hidden entry keeps its place.
        if (!MainColumnSlotShown(MAIN_COLUMN_SLOTS[index].Command))
            column.GetButtons()[index].HideAndDeactivate();
    }
    for (int index = 0; index < (int)CTypeSelect::BUTTON_COUNT; ++index)
    {
        column.GetButtons()[index].SetHorizontalAlign(FONT_ALIGN_CENTER);
    }
    column.SetAnimTime(CTypeSelect::SLIDE_IN_START);

    CWin3D* const versionWin = WinFactoryCreate("Version", "TextControl", &column, nullptr);
    column.SetVersion(versionWin);
    if (versionWin != nullptr)
    {
        CNNTextControl* const versionText = static_cast<CNNTextControl*>(versionWin);
        Vector const versionPos = {VERSION_POS_X, VERSION_POS_Y, VERSION_POS_Z};
        versionText->Init("Normal", &versionPos, nullptr, MAIN_COLUMN_BOX_WIDTH, boxHeight, 1.0f,
                          NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

        wchar_t format[0x100];
        GetIDsStringWWithRawFallback((unsigned)g_VersionFormatIds, format, _countof(format));
        // The game's version is in the high word.
        unsigned const versionWord = HIWORD((unsigned)g_ClientGlobals.PackedVersion);
        wchar_t text[0x100];
        swprintf(text, _countof(text), format, HIBYTE(versionWord), LOBYTE(versionWord));
        // The version of the decomp follows.
        size_t const gameVersionLength = wcslen(text);
        swprintf(text + gameVersionLength, _countof(text) - gameVersionLength,
                 DecompStrings::Get(DecompStrings::MENU_VERSION_SUFFIX), DecompVersion::MAJOR,
                 DecompVersion::MINOR);
        versionText->SetText(text);
    }

    column.RegisterEvent(USER_CANCEL);
    ActivePage = &column;
    GetPageCharacterSelect().SetCurrentCharacter(g_NoCharacterID);
}

void MenuNavState::EnterLogin()
{
    if (SinglePlayer())
    {
        CurrentState = MENU_STATE_SINGLE_CHARACTER_SELECT;
        return;
    }
    LoadingScreenStart();
    CPlayerAccount account;
    account.LoadAccount();
    if (!account.VerifyAccount())
    {
        CurrentState = MENU_STATE_SERVER_SELECT;
        return;
    }
    // Sent by LoginToServer.
    g_LoginMgr.SetCreateAccount(true);
    g_LoginMgr.SetLoginName(std::wstring(
        account.GetServerSignature(g_LoginMgr.GetCurrentServer().ServerSig.c_str())
            .c_str()));
    g_LoginMgr.SetLoginPassword(std::wstring(L""));
    if (LoginToServer())
    {
        g_LoginMgr.Reset();
        CurrentState = MENU_STATE_CHARACTER_SELECT;
    }
    else
    {
        CurrentState = MENU_STATE_MULTIPLAYER;
    }
}

void MenuNavState::EnterGame()
{
    CLoadingScreen::SetClear(true);
    LoadingScreenStart();
    // A character that is loaded again did not enter an intro base.
    if (GetIntroConfigState()->DrawScripts && s_IntroModeLatch != INTRO_MODE_RELOAD_CHARACTER)
        LeaveIntroBase();
    bool selected = false;
    if (PickedCharacterValid)
    {
        selected = g_LoginMgr.SelectCharacterByID(PickedCharacter);
    }
    else
    {
        CharacterSet::CharacterInfo const* const autoSave =
            g_LoginMgr.FindAutoSaveCharacter();
        if (autoSave != nullptr)
        {
            CharacterID const local = autoSave->ID;
            selected = g_LoginMgr.SelectCharacterByID(local);
        }
    }
    RefreshLoadingProgress();
    if (selected)
    {
        g_LoginMgr.DestroyGun();
        CurrentState = MENU_STATE_IN_GAME;
    }
    else
    {
        CurrentState = MENU_STATE_SERVER_SELECT;
    }
}

void MenuNavState::EnterSingleCharacterSelect()
{
    ReleaseActivePage();
    char const* const pagePath = GetFullFilename(PAGE_CHAR_SELECT_SINGLE);
    CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
    singlePage.BuildStatics();
    if (singlePage.GetDesc().LoadFromFile(pagePath))
    {
        singlePage.Create(nullptr, nullptr);
        ActivePage = &singlePage;
    }
    else
    {
        singlePage.SetSlideT(CPageCharacterSelectSingle::SLIDE_IN_START);
        CurrentState = MENU_STATE_MAIN_MENU;
    }
}

void MenuNavState::ReturnFromGame()
{
    // To the list of characters, or straight back into the game with the same character.
    if (g_LoginMgr.RequestCharacterInfo() == SERVER_WAIT_FAILED)
    {
        return;
    }
    if (s_IntroModeLatch == INTRO_MODE_CHARACTER_SELECT)
    {
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        return;
    }
    // The character no longer exists: show the list.
    CharacterSet::CharacterInfo* const character =
        g_LoginMgr.FindCharacterByName(GetPlayerCharacterName());
    if (character == nullptr)
    {
        CurrentState = MENU_STATE_CHARACTER_SELECT;
        return;
    }
    if (g_LoginMgr.SelectCharacter(character))
    {
        CurrentState = MENU_STATE_IN_GAME;
    }
}

// A frame that enters a state only updates the sound.
// Retail: 0x00573eb0
ClientState MenuNavState::Update(float deltaSeconds)
{
    bool didEnter = false;

    // EnterState can change the state again.
    while (CurrentState != PrevState)
    {
        didEnter = true;
        RefreshLoadingProgress();
        MenuState const leaving = PrevState;

        if (leaving == MENU_STATE_SERVER_SELECT)
        {
            s_ServerSelectActive = false;
        }
        else if (leaving == MENU_STATE_OPTIONS)
        {
            CurrentState = MENU_STATE_MAIN_MENU;
        }

        RefreshLoadingProgress();
        PrevState = CurrentState;
        EnterState(CurrentState);
        RefreshLoadingProgress();
    }

    ClientState const transitionCode = PollState();

    SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
    TickClientSoundMixer(nullptr, deltaSeconds);

    if (didEnter)
        return transitionCode;
    if (!GetIntroConfigState()->DrawScripts)
        return transitionCode;

    UpdateIntroScene(deltaSeconds);

    if (BeginClientRenderFrame())
        DrawIntroFrame();

    if (LoadingScreenSettled)
        return transitionCode;

    LoadingScreenCreateProgressBar();
    // The startup picture is only shown before the first menu.
    if (CLoadingScreen::HasImage())
        MouseCursorToSystemCursor();
    CLoadingScreen::ReleaseImage();
    CLoadingScreen::SetClear(false);
    LoadingScreenSettled = true;

    return transitionCode;
}

ClientState MenuNavState::PollState()
{
    switch (CurrentState)
    {
    case MENU_STATE_MAIN_MENU:
    {
        MenuState const next = GetTypeSelect().NextState;
        if (next != MENU_STATE_NONE)
        {
            CurrentState = next;
            if (next == MENU_STATE_ENTER_GAME)
                RefreshLoadingProgress();
        }
        break;
    }
    case MENU_STATE_SERVER_SELECT:
    {
        CPageServerSelect& serverPage = GetPageServerSelect();
        if (serverPage.Result != MENU_STATE_NONE)
        {
            CurrentState = serverPage.Result;
            serverPage.Result = MENU_STATE_NONE;
        }
        break;
    }
    case MENU_STATE_ACCOUNT_SELECT:
    {
        CPageAccountSelect& accountPage = GetPageAccountSelect();
        if (accountPage.Result != MENU_STATE_NONE)
        {
            CurrentState = accountPage.Result;
            accountPage.Result = MENU_STATE_NONE;
        }
        break;
    }
    case MENU_STATE_CHARACTER_SELECT:
    {
        CPageCharacterSelect& characterPage = GetPageCharacterSelect();
        if (characterPage.GetLoadRequested())
        {
            if (GetIntroConfigState()->DrawScripts)
                LeaveIntroBase();
            if (s_IntroModeLatch == INTRO_MODE_RELOAD_CHARACTER)
                SetClientLocationNoServerNotify(false);
            characterPage.SetIntroBaseLeft(true);
        }
        if (characterPage.GetResult() != MENU_STATE_NONE)
        {
            CurrentState = characterPage.GetResult();
            PickedCharacter = characterPage.GetSelectedCharacter();
            PickedCharacterValid = true;
        }
        break;
    }
    case MENU_STATE_OPTIONS:
    {
        CPageOptions& options = GetPageOptions();
        CWinControl* const preferences = options.Preferences;
        if (preferences == nullptr)
        {
            CurrentState = MENU_STATE_MAIN_MENU;
            options.Result = MENU_STATE_NONE;
            break;
        }
        bool const closed = static_cast<CNNPreferences*>(preferences)->IsClosed();
        if (closed)
        {
            CWin3D::DeleteTree(preferences);
            options.Preferences = nullptr;
            CurrentState = MENU_STATE_MAIN_MENU;
            options.Result = MENU_STATE_NONE;
            break;
        }
        if (options.Result != MENU_STATE_NONE)
        {
            CurrentState = options.Result;
            options.Result = MENU_STATE_NONE;
        }
        break;
    }
    case MENU_STATE_QUIT:
        return CLIENT_STATE_QUIT;
    case MENU_STATE_CHARACTER_CREATE:
    {
        CPageCharacterCreate& createPage = GetPageCharacterCreate();
        if (createPage.HasResult())
            CurrentState = createPage.GetResult();
        break;
    }
    case MENU_STATE_SINGLE_CHARACTER_SELECT:
    {
        CPageCharacterSelectSingle& singlePage = GetPageCharacterSelectSingle();
        if (singlePage.GetLoadRequested())
        {
            if (GetIntroConfigState()->DrawScripts)
                LeaveIntroBase();
            singlePage.SetIntroBaseLeft(true);
        }
        if (singlePage.GetResult() != MENU_STATE_NONE)
        {
            CurrentState = singlePage.GetResult();
            PickedCharacter = singlePage.GetSelectedCharacter();
            PickedCharacterValid = true;
        }
        break;
    }
    case MENU_STATE_IN_GAME:
        return IsSetID(GetPlayerBaseID()) ? CLIENT_STATE_BASE
                                                                   : CLIENT_STATE_SPACE;
    default:
        break;
    }
    return CLIENT_STATE_STAY;
}

void MenuNavState::UpdateIntroScene(float deltaSeconds)
{
    double const dt = std::min<double>(deltaSeconds, MAX_SCENE_FRAME_SECONDS);
    double const sum = ScriptTimeRemainder + dt;
    double const milliseconds = floor(sum * MILLISECONDS_PER_SECOND);
    ScriptTimeRemainder = (float)((float)sum - milliseconds * SECONDS_PER_MILLISECOND);
    g_GFScriptManager.Update((int)milliseconds);

    float const dtFloat = (float)dt;
    TickClientLocationController(dtFloat);

    std::list<CRoomObject*>& objects = GetRoomObjectList();
    for (std::list<CRoomObject*>::iterator it = objects.begin(); it != objects.end(); ++it)
    {
        CRoomObject* const object = *it;
        if (!object->NoUpdate)
            object->Update(dt);
    }

    // The step of this function has no limit.
    CRoomCamera::UpdateLetterbox(static_cast<CRoomCamera*>(GetClientRoomCamera()), dtFloat);
    UpdateFade(dtFloat);
    TickMaterialAnimationPlayback(deltaSeconds);
}

void MenuNavState::DrawIntroFrame()
{
    CLoadingScreen::Reset();
    Win3DSetViewport(nullptr, __FILE__, __LINE__);
    Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    ClearWin3DBuffers(WIN3D_CLEAR_COLOUR | WIN3D_CLEAR_DEPTH);
    DrawClientLocation();
    // Decomp-only widescreen: the logo stays with the entries at the left edge
    // (WidescreenHUDShiftScope.cpp).
    ImageSetWidescreenAlign(-1);
    LogoImage.Draw();
    ImageSetWidescreenAlign(0);
    ClearWin3DBuffers(WIN3D_CLEAR_DEPTH);
    Win3DDrawAll();
    if (!IsClientServerTickPaused())
        DrawFade(GetClientRoomCamera());
    Sleep(0);
    EndClientRenderScene();
    PresentClientRenderFrame();
}

namespace
{
    struct CIntroFocus : public IEnvironment  // retail: IntroFocus
    {
    private:
        MenuNavState m_Nav;

    public:

        // Retail: 0x00517320
        EnvironmentType GetEnvironmentType() override
        {
            return ENVIRONMENT_INTRO;
        }

        // Retail: 0x00401e90
        void PreInit() override
        {
        }

        // Retail: 0x00401e90
        void Shutdown() override
        {
        }

        // Retail: 0x00437400
        void Resize(int, int) override
        {
            ResetGameflowRoomLetterbox();
        }

        // Retail: 0x00573860
        bool Init(int) override
        {
            ShutdownServerConnection();
            ResetMissionOfferAnswer();
            g_LoginMgr.Reset();
            m_Nav.PickedCharacterValid = false;
            m_Nav.PrevState = MENU_STATE_NONE;

            MenuNavConsumeIntroModeRequest();
            IntroMode const latch = MenuNavGetIntroModeLatch();
            if (latch == INTRO_MODE_CHARACTER_SELECT || latch == INTRO_MODE_RELOAD_CHARACTER)
            {
                m_Nav.CurrentState = MENU_STATE_RETURN_FROM_GAME;
            }
            else if (latch == INTRO_MODE_SERVER_SELECT)
            {
                m_Nav.CurrentState = MENU_STATE_SERVER_SELECT;
            }
            else
            {
                if (latch == INTRO_MODE_NONE)
                    m_Nav.CurrentState = MENU_STATE_MAIN_MENU;
                if (!m_Nav.StartSinglePlayer())
                    m_Nav.CurrentState = MENU_STATE_QUIT;
            }

            m_Nav.ActivePage = nullptr;
            m_Nav.LogoImage.Load(GetIntroConfigState()->Logo);

            // The no-server-notify flag comes first: LoadLocationBase must not contact the server
            // or look up the player's system, which is not set yet.
            if (!GetIntroConfigState()->DrawScripts || latch == INTRO_MODE_RELOAD_CHARACTER)
                return true;

            int const introNumber = PickIntroBaseNumber();
            SetClientLocationNoServerNotify(true);
            char baseNickname[0x20];
            sprintf(baseNickname, "Intro%d_Base", introNumber);
            unsigned const baseID = Universe::GetBaseID(baseNickname);

            MouseSetCursor("Arrow", true);
            SetClientMouseCursorDrawFlag(true);
            m_Nav.LoadingScreenSettled = false;
            m_Nav.ScriptTimeRemainder = 0.0f;
            SetClientAudioMode(CLIENT_AUDIO_MODE_RTC);
            SetFadeImmediate(1.0f);
            SetFadeTarget(0.0f, 1.0f / GetFadeDuration());
            g_GFScriptManager.RegisterEvents();
            ResetClientLocationController();
            EnterClientLocationBase(baseID);
            CNavBar::DestroyBar();
            return true;
        }

        // Retail: 0x00573c00
        void Destroy() override
        {
            m_Nav.ReleaseActivePage();
            GetTypeSelect().Destroy();
            GetPageCharacterSelect().Destroy();
            GetPageCharacterSelectSingle().Destroy();
            GetPageCharacterCreate().Destroy();
            GetPageServerSelect().Destroy();
            GetPageAccountSelect().Destroy();
            GetPageOptions().Destroy();
            m_Nav.LogoImage.Release();
        }

        ClientState Update(float deltaSeconds) override
        {
            return m_Nav.Update(deltaSeconds);
        }
    };

    CIntroFocus s_IntroFocus;
} // namespace

// Retail: 0x00575430
IEnvironment* GetIntroFocusState()
{
    return &s_IntroFocus;
}

IntroMode MenuNavGetIntroModeLatch()
{
    return s_IntroModeLatch;
}

void MenuNavSetIntroModeRequest(IntroMode mode)
{
    // Takes effect the next time the menu starts.
    s_IntroModeRequest = mode;
}

IntroMode MenuNavGetIntroModeRequest()
{
    return s_IntroModeRequest;
}

// Retail: 0x00564b20
bool MenuNavIsServerSelectActive()
{
    return s_ServerSelectActive;
}

void MenuNavConsumeIntroModeRequest()
{
    s_IntroModeLatch = s_IntroModeRequest;
    s_IntroModeRequest = INTRO_MODE_NONE;
}
