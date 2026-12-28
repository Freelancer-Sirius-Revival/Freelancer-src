// One window with two uses. The cargo scan notice says that a ship demands cargo, with Drop Cargo
// and Cancel. The mission pop-up shows a title and a text from the server, and the answer goes back
// through IServer::PopUpDialog.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp, class NeuroNetMissionMessage.

#pragma once

// The scan notice closes after [CargoScan] drop_cargo_notice_time seconds, or when the scanner is
// gone or hostile.

#include "Interface/WinControl.h"

#include "Common/FmtStr.h"

#include <stddef.h>
#include <stdint.h>

class CRichTextWin;

enum MissionMessageKind : int
{
    MISSION_MESSAGE_NONE = 0,
    MISSION_MESSAGE_SCAN_NOTICE = 4,
    MISSION_MESSAGE_POP_UP = 6,
};

class CNNMissionMessage : public CWinControl  // retail: NeuroNetMissionMessage
{
public:
    CNNMissionMessage();
    ~CNNMissionMessage() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

private:
    bool m_SavedCursorDrawFlag = false;
    CWinControl* m_CloseButton = nullptr;
    CWinControl* m_Title = nullptr;
    CRichTextWin* m_Text = nullptr;
    CWinControl* m_DropCargoButton = nullptr;   // scan notice only
    CWinControl* m_CancelButton = nullptr;      // scan notice only
    CWinControl* m_YesButton = nullptr;         // the answer buttons of a pop-up
    CWinControl* m_NoButton = nullptr;
    CWinControl* m_LaterButton = nullptr;
    CWinControl* m_OkButton = nullptr;
    MissionMessageKind m_Kind = MISSION_MESSAGE_NONE;
    float m_Elapsed = 0.0f;                     // seconds since the scan notice opened
    bool m_PausedGame = false;

private:
    void CreateCloseButton();
    void CreateAnswerButtons();
    void CreateScanNoticeButtons();
    void ShowScannerName();

    CNNMissionMessage(CNNMissionMessage const&) = delete;
    CNNMissionMessage& operator=(CNNMissionMessage const&) = delete;
};

// goodID is the good that the scanner demands. Replaces an open message.
void NNMissionMessageShowScanNotice(WorldObjectID scannerID, TradeGoodID goodID);

// buttons: POP_UP_BUTTON_* bits. Replaces an open message and closes the open panel.
void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons);

// Closes the open message and clears g_NNScreenUp.
void NNMissionMessageDestroy();
