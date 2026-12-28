// The mission board of a bar: the list of offered missions, the text of the selected one and the
// button to accept it.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#pragma once

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"
#include "NeuroNet/ListRow.h"

#include "Common/FmtStr.h"
#include "Server/Pub.h"

#include <stdint.h>
#include <string>
#include <vector>

class MissionVendorAcceptanceInfo;
class MissionVendorProperties;
class CRichTextWin;
class CUIScroll;

int const MISSION_VENDOR_ROWS = 5;
int const MISSION_VENDOR_ICON_COUNT = 7;


struct MissionVendorRow : ListRow
{
    CWinControl* Icon = nullptr;
    CWinControl* Title = nullptr;
    CWinControl* Description = nullptr;
    CWinControl* Reward = nullptr;
};

class CNNMissionVendor : public CWinControl, public CEventHandler
{
public:
    CNNMissionVendor();
    ~CNNMissionVendor() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    void CloseFromOutside() override;

    bool OnEvent(unsigned msgID) override;

    void CloseWindow();

    // An accepted offer closes the board; otherwise the selection is cleared and the reason shown.
    static void OnAcceptResult(MissionVendorAcceptanceInfo const& result);
    // The server says why the board is empty. The board need not be open.
    static void OnNoMissions(MVEmptyReason reason);

private:
    Vector m_BasePosition = {0.0f, 0.0f, 0.0f};
    bool m_CloseRequested = false;
    // The materials of the screen that shows the picture.
    int m_MaterialGroup = -1;           // -1 without the video screen
    std::string m_VideoTexture;         // the texture in m_VideoMaterial
    SwappedMaterial m_VideoMaterial;    // the screen that shows the picture of the offer
    int m_ScrollOffset = 0;             // the offer in the first row
    int m_Selected = 0;                 // an index into m_Offers, -1 for none
    FmtStr m_StatusText;                // why the server refused the offer
    std::vector<MissionVendorProperties> m_Offers;
    CWinControl* m_AcceptButton = nullptr;
    CWinControl* m_CloseButton = nullptr;
    MissionVendorRow m_Rows[MISSION_VENDOR_ROWS];
    CUIScroll* m_SummaryScroll = nullptr;
    CWinControl* m_MissionDest = nullptr;
    CWinControl* m_MissionTitle = nullptr;
    CWinControl* m_MissionReward = nullptr;
    CRichTextWin* m_FullText = nullptr;
    CWinControl* m_MissionReject = nullptr;
    int m_HoveredRow = -1;              // -1 for none
    int m_Clicked = 0;                  // a row, -1 for none
    CWinControl* m_MissionIcon = nullptr;
    CWinControl* m_Background = nullptr;
    bool m_NoMissions = false;

private:
    void CreateBoardFrames();
    void CreateRow(int row);
    void CreateOfferDetails();
    void LoadOffers();
    void RefreshRows();
    // Without a selection it shows m_StatusText.
    void ShowSelected();
    void UpdateVideo();
    void ResetVideo();
    void RevealSelectedOffer();
    static void ShowOffer(MissionVendorRow& row, MissionVendorProperties const& offer);
    static void ClearRow(MissionVendorRow& row);
    // The row of a frame, -1 for another control.
    int FindRow(CWinControl const* control) const;
    void OnClick(CWinControl const* sender);
    // Both frames of a row are highlighted together.
    void HighlightRowOf(CWinControl const* sender, bool highlighted);
    // Nothing when no row shows the selected offer.
    void SetSelectedDrawLayer(unsigned layer);

    CNNMissionVendor(CNNMissionVendor const&) = delete;
    CNNMissionVendor& operator=(CNNMissionVendor const&) = delete;
};
