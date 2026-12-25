// The start and the end of the NeuroNet system, the pause for modal dialogs and the functions for
// the main button.
//
// Retail: freelancer.exe, the NeuroNet system functions.

#include "NNModal.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDComm.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNArrivalText.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

bool g_NNScreenUp = false;
CNNMainButton* g_NNMainButton = nullptr;

namespace
{
    unsigned const NN_VOICE_CLICK_ON_CHARACTERS_ID = CreateID("click_on_characters_and_buttons");

    constexpr float UNCLAIMED_MOUSE_HINT_SECONDS = 8.0f;
} // namespace

// Retail: 0x0045a460
void NNMainButtonOnModalOpen()
{
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->ClosePanel();
}

void NNCloseOpenPanels()
{
    NNMainButtonOnModalOpen();
    CNavBar::CloseBarService(true);
}

// Retail: 0x0045a780
void NNMainButtonSetPanelOrigin(int panelID, Vector const* origin)
{
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->SetPanelOrigin(panelID, origin);
}

// Retail: 0x0045a7a0
CWinControl* NNMainButtonGetPanelButton(int panelID)
{
    if (g_NNMainButton == nullptr)
        return nullptr;
    return g_NNMainButton->GetPanelButton(panelID);
}

// Retail: 0x0045a470
bool NNMainButtonHasActivePanel()
{
    if (g_NNMainButton == nullptr)
        return false;
    return g_NNMainButton->HasActivePanel();
}

CWinControl* g_NNMissionMessage = nullptr;

// Retail: 0x0048a130
void NNMissionMessageDestroy()
{
    // The destructor of the window clears the pointer.
    CWinControl* const window = g_NNMissionMessage;
    if (window == nullptr)
        return;
    g_NNScreenUp = false;
    CWin3D::DeleteTree(window);
}

bool g_NNStoryStarKeepPending = false;

// Retail: 0x0045a100
void NNSystemInit(bool createMainButton)
{
    if (g_NNMainButton != nullptr)
        return;
    g_NNStoryStarKeepPending = false;
    KnowledgeMapCreate(); // interface\KnowledgeMap.ini
    InfocardMapCreate();  // interface\InfocardMap.ini
    if (createMainButton)
        WinFactoryCreate("NN_MainButton", "NN_MainButton", nullptr, nullptr);
    NNVoiceInit();
}

// The bar goes before the maps, and the story star is reset before the banner is removed.
// Retail: 0x0045a140
void NNSystemShutdown()
{
    if (g_NNMainButton != nullptr)
    {
        g_NNMainButton->Destroy();
        delete g_NNMainButton;
    }
    if (g_NNTrade != nullptr)
        g_NNTrade->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    KnowledgeMapDestroy();
    InfocardMapDestroy();
    NNArrivalTextDestroy();
    StoryStarReset();
    NNMissionMessageDestroy();
}

// Retail: 0x0045a270
void NNMainButtonOnUnclaimedMouse(unsigned msg, unsigned, unsigned)
{
    if (!GetClientMouseCursorDrawFlag())
        return;
    if (g_NNScreenUp)
        return;

    if (!IsSetID(GetPlayerBaseID()))
    {
        OnMouseFlightRawMessage(msg);
        return;
    }

    if (g_NNMainButton == nullptr)
        return;
    if (CNavBar::HasServiceWindow())
        return;
    if (g_NNMainButton->HasActivePanel())
        return;

    ToolTipHoverInfo record;
    record.Reset();
    record.IDs = IDS_HINT_CLICK_CHARACTER_OR_ROOM;
    record.IDsAlt = IDS_HINT_CLICK_CHARACTER_OR_ROOM;
    CRoomRuntime const* const runtime = GetClientCurrentLocationRuntime();
    BaseData const* const base = GetClientCurrentLocationBaseData();
    if (runtime != nullptr && base != nullptr &&
        runtime->GetRoomID() == MakeLocationID(base->GetBaseID(), "Cityscape"))
    {
        record.IDs = IDS_HINT_CLICK_ROOM_ICONS;
        record.IDsAlt = IDS_HINT_CLICK_ROOM_ICONS;
    }

    NNRolloverShowHoverGlobal(&record, UNCLAIMED_MOUSE_HINT_SECONDS);
    NNVoiceEnqueue(NN_VOICE_CLICK_ON_CHARACTERS_ID, false);
}

// Retail: 0x004a7670
bool NNModalPauseGame()
{
    SetClientServerTickPause(true);
    bool const previous = GetClientMouseCursorDrawFlag();
    SetClientMouseCursorDrawFlag(true);
    return previous;
}

// Retail: 0x004a7690
void NNModalResumeGame(bool cursorDrawFlag)
{
    SetClientServerTickPause(false);
    SetClientMouseCursorDrawFlag(cursorDrawFlag);
}
