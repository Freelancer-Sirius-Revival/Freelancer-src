// The mission board of a bar: the list of offered missions, the text of the selected one and the
// button to accept it.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#pragma once

#include "BarBoard.h"

#include "Common/FmtStr.h"
#include "Server/Pub.h"

#include <vector>

class MissionVendorAcceptanceInfo;
class MissionVendorProperties;

struct MissionVendorRow : ListRow
{
    CWinControl* Icon = nullptr;
    CWinControl* Title = nullptr;
    CWinControl* Description = nullptr;
    CWinControl* Reward = nullptr;
};

class CNNMissionVendor : public CBarBoard
{
public:
    CNNMissionVendor();
    ~CNNMissionVendor() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;

    // An accepted offer closes the board; otherwise the selection is cleared and the reason shown.
    static void OnAcceptResult(MissionVendorAcceptanceInfo const& result);
    // The server says why the board is empty. The board need not be open.
    static void OnNoMissions(MVEmptyReason reason);

private:
    bool m_CloseRequested = false;
    FmtStr m_StatusText;                // why the server refused the offer
    std::vector<MissionVendorProperties> m_Offers;
    CWinControl* m_AcceptButton = nullptr;
    MissionVendorRow m_Rows[ROWS];
    CWinControl* m_MissionDest = nullptr;
    CWinControl* m_MissionTitle = nullptr;
    CWinControl* m_MissionReward = nullptr;
    CWinControl* m_MissionReject = nullptr;
    bool m_NoMissions = false;

private:
    ListRow& GetRow(int row) override { return m_Rows[row]; }
    void RefreshRows() override;
    // Without a selection it shows m_StatusText.
    void ShowSelected() override;
    void RevealSelected() override;
    void OnClick(CWinControl const* sender) override;

    void CreateAcceptButton();
    void CreateRow(int row);
    void CreateOfferDetails();
    void LoadOffers();
    static RowIcon GetOfferIcon(MissionVendorProperties const& offer);
    static void ShowOffer(MissionVendorRow& row, MissionVendorProperties const& offer);
    static void ClearRow(MissionVendorRow& row);

    CNNMissionVendor(CNNMissionVendor const&) = delete;
    CNNMissionVendor& operator=(CNNMissionVendor const&) = delete;
};
